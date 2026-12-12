#include "fo4/forms/terminal_entries.hpp"
#include "fo4/binary/raw.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

using fo4::binary::raw::write_u16;
using fo4::binary::raw::write_u32;

constexpr std::size_t k_max_entries = 65535;

bool is_condition(Signature signature) {
  return signature == sig_ctda || signature == sig_cis1 || signature == sig_cis2;
}

bool is_item_member(Signature signature) {
  return signature == sig_rnam || signature == sig_anam || signature == sig_itid || signature == sig_unam ||
         signature == sig_vnam || signature == sig_tnam;
}

bool opens_block(Signature signature) {
  return signature == sig_bsiz || signature == sig_btxt || signature == sig_isiz || signature == sig_itxt;
}

bool is_prefix(Signature signature) {
  return signature == sig_edid || signature == sig_vmad || signature == sig_obnd || signature == sig_ptrn;
}

struct Existing {
  std::size_t block_start{0};
  std::vector<Subrecord> tail;
  bool had_bsiz{false};
  bool had_isiz{false};
  std::vector<std::vector<Subrecord>> body_conditions;
  std::vector<std::vector<Subrecord>> item_conditions;
};

std::optional<Existing> read_existing(const Record& record) {
  const auto& source = record.subrecords;
  Existing out;
  const auto first = std::find_if(source.begin(), source.end(), [](const Subrecord& sub) { return opens_block(sub.signature); });
  out.block_start = static_cast<std::size_t>(first - source.begin());
  enum class Owner { none, body, item } owner = Owner::none;
  for (auto at = first; at != source.end(); ++at) {
    const auto signature = at->signature;
    if (signature == sig_bsiz || signature == sig_isiz) {
      (signature == sig_bsiz ? out.had_bsiz : out.had_isiz) = true;
      owner = Owner::none;
    } else if (signature == sig_btxt) {
      out.body_conditions.emplace_back();
      owner = Owner::body;
    } else if (signature == sig_itxt) {
      out.item_conditions.emplace_back();
      owner = Owner::item;
    } else if (is_condition(signature) && owner != Owner::none) {
      (owner == Owner::body ? out.body_conditions : out.item_conditions).back().push_back(*at);
    } else if (!(is_item_member(signature) && owner == Owner::item)) {
      for (auto rest = at; rest != source.end(); ++rest) {
        if (opens_block(rest->signature) || is_condition(rest->signature) || is_item_member(rest->signature)) {
          return std::nullopt;
        }
      }
      out.tail.assign(at, source.end());
      break;
    }
  }
  return out;
}

bool valid_text(const schema::LocalizedString& value, bool localized, bool allow_empty) {
  if (value.localized() != localized) return false;
  if (localized) return true;
  if (!value.text.has_value() || value.text->find('\0') != std::string::npos) return false;
  return allow_empty || !value.text->empty();
}

std::vector<std::byte> count_bytes(std::size_t count) {
  std::vector<std::byte> payload(4, std::byte{0});
  write_u32(payload, 0, static_cast<std::uint32_t>(count));
  return payload;
}

std::vector<std::byte> zstring_bytes(const std::string& text) {
  std::vector<std::byte> payload;
  payload.reserve(text.size() + 1);
  for (const char ch : text) payload.push_back(static_cast<std::byte>(ch));
  payload.push_back(std::byte{0});
  return payload;
}

TerminalEntriesWrite check_entries(const TerminalEntries& entries, const Existing& existing, bool localized) {
  if (entries.body.size() > k_max_entries || entries.items.size() > k_max_entries) {
    return TerminalEntriesWrite::too_many_entries;
  }
  const auto check = [&](const schema::LocalizedString& value, bool allow_empty) {
    if (value.localized() != localized) return TerminalEntriesWrite::localization_mismatch;
    return valid_text(value, localized, allow_empty) ? TerminalEntriesWrite::written : TerminalEntriesWrite::invalid_text;
  };
  std::vector<const schema::LocalizedString*> required;
  std::vector<const schema::LocalizedString*> optional;
  if (entries.header) optional.push_back(&*entries.header);
  if (entries.welcome) optional.push_back(&*entries.welcome);
  for (const auto& body : entries.body) {
    if (body.from && *body.from >= existing.body_conditions.size()) return TerminalEntriesWrite::unknown_source;
    required.push_back(&body.text);
  }
  for (const auto& item : entries.items) {
    if (item.from && *item.from >= existing.item_conditions.size()) return TerminalEntriesWrite::unknown_source;
    if (item.image.find('\0') != std::string::npos) return TerminalEntriesWrite::invalid_text;
    required.push_back(&item.text);
    if (item.response) optional.push_back(&*item.response);
    if (item.display) optional.push_back(&*item.display);
  }
  for (const auto* value : required) {
    if (const auto status = check(*value, false); status != TerminalEntriesWrite::written) return status;
  }
  for (const auto* value : optional) {
    if (const auto status = check(*value, true); status != TerminalEntriesWrite::written) return status;
  }
  return TerminalEntriesWrite::written;
}

}  // namespace

TerminalEntriesWrite set_terminal_entries(Plugin& plugin, const FormKey& record_key, const TerminalEntries& entries) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return TerminalEntriesWrite::record_missing;
  if (record->header.signature != sig_term) return TerminalEntriesWrite::unsupported_record;
  require_decodable(*record);

  const auto existing = read_existing(*record);
  if (!existing.has_value()) return TerminalEntriesWrite::unexpected_layout;
  const bool localized = plugin.header.tes4_flags.is_localized();
  if (const auto status = check_entries(entries, *existing, localized); status != TerminalEntriesWrite::written) {
    return status;
  }

  const auto context = plugin_form_id_context(plugin);
  std::vector<std::optional<std::uint32_t>> submenus;
  submenus.reserve(entries.items.size());
  for (const auto& item : entries.items) {
    if (!item.submenu) {
      submenus.emplace_back();
      continue;
    }
    try {
      submenus.emplace_back(encode_plugin_form_id(*item.submenu, context).value());
    } catch (const FormIdError&) {
      return TerminalEntriesWrite::unknown_submenu;
    }
  }

  std::vector<Subrecord> head;
  for (std::size_t at = 0; at < existing->block_start; ++at) {
    const auto& sub = record->subrecords[at];
    if (sub.signature != sig_nam0 && sub.signature != sig_wnam) head.push_back(sub);
  }
  std::size_t position = 0;
  for (std::size_t at = 0; at < head.size(); ++at) {
    if (is_prefix(head[at].signature)) position = at + 1;
  }
  std::vector<Subrecord> texts;
  if (entries.header) texts.push_back(Subrecord{sig_nam0, schema::write_localized_string(*entries.header), false});
  if (entries.welcome) texts.push_back(Subrecord{sig_wnam, schema::write_localized_string(*entries.welcome), false});
  head.insert(head.begin() + static_cast<std::ptrdiff_t>(position), texts.begin(), texts.end());

  auto& out = head;
  if (!entries.body.empty() || existing->had_bsiz) out.push_back(Subrecord{sig_bsiz, count_bytes(entries.body.size()), false});
  for (const auto& body : entries.body) {
    out.push_back(Subrecord{sig_btxt, schema::write_localized_string(body.text), false});
    if (body.from) {
      const auto& kept = existing->body_conditions[*body.from];
      out.insert(out.end(), kept.begin(), kept.end());
    }
  }
  if (!entries.items.empty() || existing->had_isiz) out.push_back(Subrecord{sig_isiz, count_bytes(entries.items.size()), false});
  for (std::size_t index = 0; index < entries.items.size(); ++index) {
    const auto& item = entries.items[index];
    out.push_back(Subrecord{sig_itxt, schema::write_localized_string(item.text), false});
    if (item.response) out.push_back(Subrecord{sig_rnam, schema::write_localized_string(*item.response), false});
    out.push_back(Subrecord{sig_anam, std::vector<std::byte>{static_cast<std::byte>(item.type)}, false});
    std::vector<std::byte> id(2, std::byte{0});
    write_u16(id, 0, item.id);
    out.push_back(Subrecord{sig_itid, std::move(id), false});
    if (item.display) out.push_back(Subrecord{sig_unam, schema::write_localized_string(*item.display), false});
    if (!item.image.empty()) out.push_back(Subrecord{sig_vnam, zstring_bytes(item.image), false});
    if (submenus[index]) out.push_back(Subrecord{sig_tnam, count_bytes(*submenus[index]), false});
    if (item.from) {
      const auto& kept = existing->item_conditions[*item.from];
      out.insert(out.end(), kept.begin(), kept.end());
    }
  }

  out.insert(out.end(), existing->tail.begin(), existing->tail.end());
  record->subrecords = std::move(out);
  fo4::detail::mark_record_modified(plugin, *record);
  return TerminalEntriesWrite::written;
}

}  // namespace fo4::forms
