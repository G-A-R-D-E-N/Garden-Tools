#pragma once

#include "../form_io.hpp"
#include "fo4/forms/quest.hpp"

#include <iterator>
#include <utility>

namespace fo4::forms::detail {

struct AliasRange { std::size_t begin{0}, end{0}; std::uint32_t id{0}; };
struct AliasSection { std::size_t anam_index{0}, insertion_index{0}; std::uint32_t next_alias_id{0}; std::vector<AliasRange> ranges; };

AliasSection inspect_quest_alias_section(const Record& record);

using binary::checked::read_f32;
using binary::checked::read_i16;
using binary::checked::read_i32;
using binary::checked::read_u16;
using binary::checked::read_u32;

inline std::vector<std::byte> write_u32(std::uint32_t v) {
  return fio::le_bytes(v);
}
inline std::vector<std::byte> write_i32(std::int32_t v) {
  return fio::le_bytes(v);
}
inline std::vector<std::byte> write_f32(float v) {
  return fio::le_bytes(v);
}

inline std::vector<std::byte> write_i16_u16(std::int16_t a, std::uint16_t b) {
  std::vector<std::byte> d(4);
  fio::write_le(d, 0, a);
  fio::write_le(d, 2, b);
  return d;
}

inline std::vector<std::byte> zstring(std::string_view v) {
  if (v.find('\0') != std::string_view::npos) {
    throw QuestError("QUST alias name cannot contain an embedded NUL");
  }
  return encode_zstring(v);
}

inline std::uint32_t alias_id(const Subrecord& s, std::string_view label) {
  if (s.data.size() != 4) {
    throw QuestError("QUST " + std::string(label) + " alias ID must be exactly four bytes");
  }
  return read_u32(s.data);
}

inline std::string alias_string(const Subrecord& s, std::string_view label) {
  const auto nul = std::find(s.data.begin(), s.data.end(), std::byte{0});
  if (nul == s.data.end()) {
    throw QuestError("QUST " + std::string(label) + " must be NUL-terminated");
  }
  return std::string(reinterpret_cast<const char*>(s.data.data()), static_cast<std::size_t>(nul - s.data.begin()));
}

inline bool is_alias_start(Signature s) {
  return s == sig_alst || s == sig_alls || s == sig_alcs;
}
inline QuestAliasKind alias_kind(Signature s) {
  return s == sig_alst ? QuestAliasKind::reference : (s == sig_alls ? QuestAliasKind::location : QuestAliasKind::collection);
}

inline const char* alias_label(QuestAliasKind k) {
  return k == QuestAliasKind::reference ? "reference" : (k == QuestAliasKind::location ? "location" : "collection");
}

inline const Subrecord* unique_member(const QuestAlias& alias, Signature sig, std::string_view label) {
  const Subrecord* found = nullptr;
  for (const auto& m : alias.subrecords) {
    if (m.signature != sig) {
      continue;
    }
    if (found != nullptr) {
      throw QuestError("QUST " + std::string(alias_label(alias.kind)) + " alias contains duplicate " + std::string(label));
    }
    found = &m;
  }
  return found;
}

inline thread_local std::vector<Signature>* t_unresolved = nullptr;

inline std::optional<FormKey> decode_optional_form_key_at(const std::vector<std::byte>& data, std::size_t offset,
                                                          Signature sig, const PluginFormIdContext& ctx, std::string_view label) {
  if (offset + 4 > data.size()) {
    throw QuestError("QUST " + std::string(label) + " form ID must be exactly four bytes");
  }
  const RawFormId id{fio::read_le<std::uint32_t>(data, offset)};
  if (id.is_null()) {
    return std::nullopt;
  }
  try {
    return resolve_plugin_form_id(id, ctx);
  } catch (const FormIdError& e) {
    if (t_unresolved != nullptr) {
      t_unresolved->push_back(sig);
      return std::nullopt;
    }
    throw QuestError("QUST " + std::string(label) + " cannot resolve: " + e.what());
  }
}

inline std::optional<FormKey> decode_optional_form_key(const Subrecord& m, const PluginFormIdContext& ctx, std::string_view label) {
  if (m.data.size() != 4) {
    throw QuestError("QUST " + std::string(label) + " form ID must be exactly four bytes");
  }
  return decode_optional_form_key_at(m.data, 0, m.signature, ctx, label);
}

inline FormKey decode_required_form_key(const Subrecord& m, const PluginFormIdContext& ctx, std::string_view label) {
  const auto resolved = decode_optional_form_key(m, ctx, label);
  if (!resolved) {
    throw QuestError("QUST " + std::string(label) + " cannot be null");
  }
  return *resolved;
}

inline Subrecord encoded_form_key(Signature sig, const FormKey& key, const PluginFormIdContext& ctx) {
  try {
    return make_subrecord(sig, write_u32(encode_plugin_form_id(key, ctx).value()));
  } catch (const FormIdError& e) {
    throw QuestError("QUST alias FormLink cannot be encoded: " + std::string(e.what()));
  }
}

inline Subrecord encoded_optional_form_key(Signature sig, const std::optional<FormKey>& key, const PluginFormIdContext& ctx) {
  return key ? encoded_form_key(sig, *key, ctx) : make_subrecord(sig, write_u32(0));
}

inline void insert_before_aled(QuestAlias& alias, std::vector<Subrecord> members) {
  if (alias.subrecords.empty() || alias.subrecords.back().signature != sig_aled) {
    throw QuestError("QUST alias encoder lost required ALED boundary");
  }
  alias.subrecords.insert(alias.subrecords.end() - 1, std::make_move_iterator(members.begin()),
                          std::make_move_iterator(members.end()));
}

void decode_alias_semantics(QuestAlias& alias, const PluginFormIdContext* ctx, const Plugin* plugin,
                            const RecordIndex* index, const FormLinkTypeLookup* owner_types = nullptr);
void decode_alias_extras(QuestAlias& alias, const PluginFormIdContext& ctx, const Plugin* plugin,
                         const RecordIndex* index, const FormLinkTypeLookup* owner_types = nullptr);
bool has_reference_extras(const QuestAliasCreation& creation);
void insert_alias_extras(QuestAlias& alias, const QuestAliasCreation& creation, const PluginFormIdContext& ctx);

}  // namespace fo4::forms::detail
