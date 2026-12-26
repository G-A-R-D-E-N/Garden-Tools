#include "fo4/checks/plugin_validation.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/xedit_conflict_priorities.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

struct DefaultWord {
  std::uint32_t offset;
  std::uint8_t width;
  std::uint32_t value;
};

struct StructDefault {
  Signature record;
  Signature subrecord;
  std::uint32_t size;
  std::span<const DefaultWord> words;
};

inline constexpr DefaultWord k_radr[] = {{8, 4, 0x3F800000}};
inline constexpr DefaultWord k_intv[] = {{0, 2, 1}};
inline constexpr DefaultWord k_cams[] = {{0, 4, 2}, {4, 4, 2}, {24, 4, 0x3F800000}};
inline constexpr DefaultWord k_cslr[] = {{0, 4, 0x3F000000}, {4, 4, 0x3F000000}, {8, 4, 0x3F000000},
                                         {12, 4, 0x3F000000}, {16, 4, 0x3F000000}};
inline constexpr DefaultWord k_csme[] = {{0, 4, 0x3F800000}, {4, 4, 0x3F800000}, {8, 4, 0x3F800000},
                                         {12, 4, 0x3F800000}, {16, 4, 0x3F800000}, {20, 4, 0x3F800000},
                                         {24, 4, 0x3F800000}, {28, 4, 0x3DCCCCCD}, {32, 4, 0x3F800000},
                                         {36, 4, 0x3F800000}};
inline constexpr DefaultWord k_crva[] = {{0, 2, 0x0101}};
inline constexpr DefaultWord k_stat_dnam[] = {{0, 4, 0x42B40000}, {8, 4, 0x3F800000}, {12, 4, 0x3F800000}};

#define FO4_STRUCT_DEFAULT(record, subrecord, size, words) \
  {Signature::from_string(record), Signature::from_string(subrecord), size, words}

// Invariant: one row per xedit_optional_structs() row; sizes and member defaults come from the pinned xEdit definitions (see the code note).
inline constexpr StructDefault k_struct_defaults[] = {
    FO4_STRUCT_DEFAULT("ACHR", "XLKR", 8, {}), FO4_STRUCT_DEFAULT("ACHR", "XPWR", 8, {}),
    FO4_STRUCT_DEFAULT("ACTI", "RADR", 14, k_radr), FO4_STRUCT_DEFAULT("AMMO", "DATA", 8, {}),
    FO4_STRUCT_DEFAULT("CAMS", "DATA", 64, k_cams), FO4_STRUCT_DEFAULT("CELL", "XCLC", 12, {}),
    FO4_STRUCT_DEFAULT("COBJ", "INTV", 4, k_intv), FO4_STRUCT_DEFAULT("CSTY", "CSLR", 20, k_cslr),
    FO4_STRUCT_DEFAULT("CSTY", "CSME", 40, k_csme), FO4_STRUCT_DEFAULT("ENCH", "ENIT", 36, {}),
    FO4_STRUCT_DEFAULT("FACT", "CRVA", 20, k_crva), FO4_STRUCT_DEFAULT("FURN", "WBDT", 2, {}),
    FO4_STRUCT_DEFAULT("NPC_", "TEND", 7, {}), FO4_STRUCT_DEFAULT("PARW", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PARW", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PBAR", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PBAR", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PBEA", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PBEA", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PCON", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PCON", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PFLA", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PFLA", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PGRE", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PGRE", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PHZD", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PHZD", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("PMIS", "XLKR", 8, {}),
    FO4_STRUCT_DEFAULT("PMIS", "XPWR", 8, {}), FO4_STRUCT_DEFAULT("RACE", "PHWT", 64, {}),
    FO4_STRUCT_DEFAULT("REFR", "XBSD", 24, {}), FO4_STRUCT_DEFAULT("REFR", "XLIG", 24, {}),
    FO4_STRUCT_DEFAULT("REFR", "XLKR", 8, {}), FO4_STRUCT_DEFAULT("REFR", "XPWR", 8, {}),
    FO4_STRUCT_DEFAULT("SOUN", "REPT", 9, {}), FO4_STRUCT_DEFAULT("STAT", "DNAM", 16, k_stat_dnam),
};

#undef FO4_STRUCT_DEFAULT

const StructDefault* reset_default(Signature record, Signature subrecord) {
  const auto optional = xedit_optional_structs();
  const bool gated = std::any_of(optional.begin(), optional.end(), [&](const auto& rule) {
    return rule.record == record && rule.subrecord == subrecord;
  });
  if (!gated) return nullptr;
  for (const auto& entry : k_struct_defaults) {
    if (entry.record == record && entry.subrecord == subrecord) return &entry;
  }
  return nullptr;
}

std::vector<std::byte> default_payload(const StructDefault& entry) {
  std::vector<std::byte> payload(entry.size, std::byte{0});
  for (const auto& word : entry.words) {
    std::memcpy(payload.data() + word.offset, &word.value, word.width);
  }
  return payload;
}

std::optional<std::size_t> subrecord_index(const Record& record, Signature subrecord, std::size_t ordinal) {
  std::size_t seen = 0;
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    if (record.subrecords[index].signature != subrecord) continue;
    if (seen++ == ordinal) return index;
  }
  return std::nullopt;
}

struct UnionPart {
  Signature signature;
  std::uint32_t size;
  std::string_view carry;
};

struct UnionMember {
  std::span<const UnionPart> parts;
};

struct UnionSpec {
  Signature record;
  Signature scope;
  std::span<const UnionMember> members;
};

#define FO4_PART(sig, size) {Signature::from_string(sig), size, {}}
#define FO4_CARRY(sig, size, tag) {Signature::from_string(sig), size, tag}

inline constexpr UnionPart k_alfr[] = {FO4_PART("ALFR", 4)};
inline constexpr UnionPart k_alua[] = {FO4_PART("ALUA", 4)};
inline constexpr UnionPart k_alfa_alrt[] = {FO4_PART("ALFA", 4), FO4_PART("ALRT", 4)};
inline constexpr UnionPart k_aleq_alea[] = {FO4_PART("ALEQ", 4), FO4_PART("ALEA", 4)};
inline constexpr UnionPart k_alco[] = {FO4_PART("ALCO", 4), FO4_PART("ALCA", 4), FO4_PART("ALCL", 4)};
inline constexpr UnionPart k_alna[] = {FO4_CARRY("ALNA", 4, "alias"), FO4_PART("ALNT", 4)};
inline constexpr UnionPart k_alfe[] = {FO4_PART("ALFE", 4), FO4_PART("ALFD", 4)};
inline constexpr UnionPart k_alcc[] = {FO4_CARRY("ALCC", 4, "alias")};
inline constexpr UnionPart k_alfl[] = {FO4_PART("ALFL", 4)};
inline constexpr UnionPart k_alfa_knam[] = {FO4_PART("ALFA", 4), FO4_PART("KNAM", 4)};
inline constexpr UnionPart k_xczr[] = {FO4_PART("XCZR", 4)};
inline constexpr UnionPart k_xczc[] = {FO4_PART("XCZC", 4)};
inline constexpr UnionPart k_btxt[] = {FO4_CARRY("BTXT", 8, "layer")};
inline constexpr UnionPart k_atxt[] = {FO4_CARRY("ATXT", 8, "layer"), FO4_PART("VTXT", 0)};

inline constexpr UnionMember k_reference_fill[] = {{k_alfr},     {k_alua}, {k_alfa_alrt}, {k_aleq_alea},
                                                   {k_alco},     {k_alna}, {k_alcc},      {k_alfe}};
inline constexpr UnionMember k_location_fill[] = {{k_alfl}, {k_alfa_knam}, {k_aleq_alea}, {k_alfe}};
inline constexpr UnionMember k_current[] = {{k_xczr}, {k_xczc}};
inline constexpr UnionMember k_layer[] = {{k_btxt}, {k_atxt}};

#undef FO4_PART
#undef FO4_CARRY

inline constexpr UnionSpec k_unions[] = {
    {Signature::from_string("QUST"), Signature::from_string("ALST"), k_reference_fill},
    {Signature::from_string("QUST"), Signature::from_string("ALLS"), k_location_fill},
    {Signature::from_string("REFR"), {}, k_current},
    {Signature::from_string("LAND"), {}, k_layer},
};

struct UnionRun {
  const UnionSpec* spec{nullptr};
  std::size_t member{0};
  std::size_t first{0};
  std::size_t end{0};
};

Signature alias_scope(const Record& record, std::size_t index) {
  static constexpr auto alias_end = Signature::from_string("ALED");
  static constexpr Signature headers[] = {Signature::from_string("ALST"), Signature::from_string("ALLS"),
                                          Signature::from_string("ALCS")};
  for (std::size_t at = index + 1; at-- > 0;) {
    const auto signature = record.subrecords[at].signature;
    if (at < index && signature == alias_end) return {};
    if (std::find(std::begin(headers), std::end(headers), signature) != std::end(headers)) return signature;
  }
  return {};
}

std::optional<UnionRun> resolve_union_run(const Record& record, std::size_t index) {
  const auto signature = record.subrecords[index].signature;
  const auto scope = alias_scope(record, index);
  for (const auto& spec : k_unions) {
    if (spec.record != record.header.signature || (spec.scope != Signature{} && spec.scope != scope)) continue;
    for (std::size_t member = 0; member < spec.members.size(); ++member) {
      const auto parts = spec.members[member].parts;
      const auto hit = std::find_if(parts.begin(), parts.end(),
                                    [&](const UnionPart& part) { return part.signature == signature; });
      if (hit == parts.end()) continue;
      const auto position = static_cast<std::size_t>(hit - parts.begin());
      UnionRun run{&spec, member, index, index + 1};
      for (std::size_t before = position; before-- > 0;) {
        if (run.first > 0 && record.subrecords[run.first - 1].signature == parts[before].signature) --run.first;
      }
      for (std::size_t after = position + 1; after < parts.size(); ++after) {
        if (run.end < record.subrecords.size() && record.subrecords[run.end].signature == parts[after].signature) {
          ++run.end;
        }
      }
      return run;
    }
  }
  return std::nullopt;
}

}  // namespace

bool can_reset_record_struct(const Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal) {
  const auto* record = find_record(plugin, record_key);
  return record != nullptr && reset_default(record->header.signature, subrecord) != nullptr &&
         subrecord_index(*record, subrecord, ordinal).has_value();
}

StructEditStatus reset_record_struct(Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal) {
  auto* record = detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return StructEditStatus::record_missing;
  const auto index = subrecord_index(*record, subrecord, ordinal);
  if (!index) return StructEditStatus::subrecord_missing;
  const auto* entry = reset_default(record->header.signature, subrecord);
  if (entry == nullptr) return StructEditStatus::unsupported;
  auto payload = default_payload(*entry);
  if (subrecord == Signature::from_string("XBSD") && record->header.form_version < 131) payload.resize(32);
  auto& data = record->subrecords[*index].data;
  if (data == payload) return StructEditStatus::unchanged;
  data = std::move(payload);
  detail::mark_record_modified(plugin, *record);
  return StructEditStatus::updated;
}

bool can_change_record_union_member(const Plugin& plugin, const FormKey& record_key, Signature subrecord,
                                    std::size_t ordinal) {
  const auto* record = find_record(plugin, record_key);
  if (record == nullptr) return false;
  const auto index = subrecord_index(*record, subrecord, ordinal);
  return index && resolve_union_run(*record, *index).has_value();
}

StructEditStatus change_record_union_member(Plugin& plugin, const FormKey& record_key, Signature subrecord,
                                            std::size_t ordinal, bool previous) {
  auto* record = detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return StructEditStatus::record_missing;
  const auto index = subrecord_index(*record, subrecord, ordinal);
  if (!index) return StructEditStatus::subrecord_missing;
  const auto run = resolve_union_run(*record, *index);
  if (!run) return StructEditStatus::unsupported;

  const auto count = run->spec->members.size();
  const auto target = previous ? (run->member + count - 1) % count : (run->member + 1) % count;
  const auto old_parts = run->spec->members[run->member].parts;
  std::vector<Subrecord> fresh;
  for (const auto& part : run->spec->members[target].parts) {
    if (part.size == 0) continue;
    Subrecord created;
    created.signature = part.signature;
    created.data.assign(part.size, std::byte{0});
    for (std::size_t at = run->first; at < run->end && !part.carry.empty(); ++at) {
      const auto& old = record->subrecords[at];
      const auto match = std::find_if(old_parts.begin(), old_parts.end(), [&](const UnionPart& candidate) {
        return candidate.signature == old.signature && candidate.carry == part.carry;
      });
      if (match != old_parts.end() && old.data.size() == part.size) created.data = old.data;
    }
    fresh.push_back(std::move(created));
  }
  record->subrecords.erase(record->subrecords.begin() + static_cast<std::ptrdiff_t>(run->first),
                           record->subrecords.begin() + static_cast<std::ptrdiff_t>(run->end));
  record->subrecords.insert(record->subrecords.begin() + static_cast<std::ptrdiff_t>(run->first), fresh.begin(),
                            fresh.end());
  detail::mark_record_modified(plugin, *record);
  return StructEditStatus::updated;
}

}  // namespace fo4
