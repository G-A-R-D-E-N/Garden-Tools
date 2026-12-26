#include <algorithm>
#include <iterator>
#include <utility>
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include <cstdint>
#include <array>
#include <cstring>
#include <string_view>
#include "form_link_tables.hpp"
#include "generated/non_formid_slots.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/vmad.hpp"
#include "fo4/core/signature.hpp"
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::schema {
namespace {

constexpr std::pair<Signature, Signature> k_manual_non_formid_slots[] = {
    // Constraint: wbFloat at xEdit Core/wbDefinitionsFO4.pas:10424 @93cc0bc5a1251936c3c7859eee3150eda12a62d7.
    {Signature::from_string("NPC_"), Signature::from_string("NAM7")},
};

bool pack_data_input_value(const Record& record, const Subrecord& subrecord) noexcept {
  if (record.header.signature != sig_pack || subrecord.signature != sig_cnam) return false;
  const auto* first = record.subrecords.data();
  const auto index = static_cast<std::size_t>(&subrecord - first);
  return index > 0 && index < record.subrecords.size() &&
         record.subrecords[index - 1].signature == sig_anam;
}

constexpr int k_scene_action_dialogue = 0;
constexpr int k_scene_action_radio = 6;

int scene_action_type(const Record& record, const Subrecord& subrecord) noexcept {
  int action = -1;
  for (const auto& sub : record.subrecords) {
    if (&sub == &subrecord) break;
    if (sub.signature != sig_anam) continue;
    action = sub.data.size() == 2 ? static_cast<int>(sub.data[0]) | static_cast<int>(sub.data[1]) << 8 : -1;
  }
  return action;
}

bool scene_action_scalar(const Record& record, const Subrecord& subrecord) noexcept {
  if (record.header.signature != sig_scen ||
      (subrecord.signature != sig_tnam && subrecord.signature != sig_htid)) {
    return false;
  }
  const auto action = scene_action_type(record, subrecord);
  if (action < 0) return false;
  return subrecord.signature == sig_tnam || action != k_scene_action_radio;
}

}

bool corpus_non_formid_slot(const Record& record, const Subrecord& subrecord) noexcept {
  if (pack_data_input_value(record, subrecord) || scene_action_scalar(record, subrecord)) return true;
  const std::pair slot{record.header.signature, subrecord.signature};
  return std::find(k_generated_non_formid_slots.begin(), k_generated_non_formid_slots.end(), slot) !=
             k_generated_non_formid_slots.end() ||
         std::find(std::begin(k_manual_non_formid_slots), std::end(k_manual_non_formid_slots), slot) !=
             std::end(k_manual_non_formid_slots);
}

bool scene_action_topic_data(const Record& record, const Subrecord& subrecord) noexcept {
  if (record.header.signature != sig_scen || subrecord.signature != sig_data) return false;
  const auto action = scene_action_type(record, subrecord);
  return action == k_scene_action_dialogue || action == k_scene_action_radio;
}

}

namespace fo4::schema {
namespace {

bool payload_size_allowed(const FormLinkFieldDescriptor& field, std::size_t size) {
  if (field.payload_sizes[0] == 0) return true;
  return size == field.payload_sizes[0] ||
         (field.payload_sizes[1] != 0 && size == field.payload_sizes[1]);
}

bool struct_or_mixed_handler_owns(const Record& record, const Subrecord& subrecord) {
  return struct_payload_formid_offsets(record, subrecord, false).has_value() ||
         mixed_formid_offsets(record, subrecord, false).has_value();
}

}

bool qust_non_formid_signature(Signature signature) noexcept {
  return signature == sig_dnam || signature == sig_nam2 || signature == sig_cnam ||
         signature == sig_fnam || signature == sig_anam || signature == sig_nnam ||
         signature == sig_snam;
}

bool deliberate_non_formid_subrecord(const Record& record, const Subrecord& subrecord) noexcept {
  if (subrecord.signature == sig_xxxx) return true;
  if (record.header.signature == sig_race && subrecord.signature == sig_sraf) return true;
  if (record.header.signature == sig_qust && qust_non_formid_signature(subrecord.signature)) {
    return true;
  }
  return corpus_non_formid_slot(record, subrecord);
}

SubrecordFormLinkOffsets schema_formlink_offsets(const Record& record) {
  const auto fields = formlink_fields(record.header.signature);
  if (fields.empty() || record.header.signature == sig_info) return {};
  SubrecordFormLinkOffsets offsets(record.subrecords.size());
  for (const auto& field : fields) {
    const FieldShape shape{.subrecord = field.subrecord,
                           .offset = field.offset,
                           .width = sizeof(std::uint32_t),
                           .payload_size = 0,
                           .whole_payload = false,
                           .minimum_payload_size = 0,
                           .min_form_version = field.min_form_version,
                           .max_form_version = field.max_form_version};
    const auto resolved = resolve_field_slots(record, shape, field.address);
    for (const auto& slot : resolved.slots) {
      if (!slot.valid) continue;
      const auto& subrecord = record.subrecords[slot.subrecord];
      if (!payload_size_allowed(field, subrecord.data.size()) ||
          deliberate_non_formid_subrecord(record, subrecord) ||
          struct_or_mixed_handler_owns(record, subrecord)) {
        continue;
      }
      offsets[slot.subrecord].push_back(slot.offset);
    }
  }
  return offsets;
}

}

namespace fo4 {
namespace {

std::int32_t type(const Subrecord& sub) {
  std::int32_t value = 0;
  std::memcpy(&value, sub.data.data(), sizeof(value));
  return value;
}
bool listed(std::string_view value, std::initializer_list<std::string_view> names) {
  return std::find(names.begin(), names.end(), value) != names.end();
}

std::vector<std::size_t> before_marker(const std::vector<Subrecord>& subs, Signature marker,
                                       Signature subrecord) {
  std::size_t boundary = subs.size();
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature == marker) {
      boundary = i;
      break;
    }
  }
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < boundary; ++i) {
    if (subs[i].signature == subrecord) out.push_back(i);
  }
  return out;
}

std::vector<std::size_t> after_marker(const std::vector<Subrecord>& subs, Signature marker,
                                      Signature subrecord) {
  std::size_t start = subs.size();
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature == marker) {
      start = i + 1;
      break;
    }
  }
  std::vector<std::size_t> out;
  for (std::size_t i = start; i < subs.size(); ++i) {
    if (subs[i].signature == subrecord) out.push_back(i);
  }
  return out;
}

std::vector<std::size_t> outside_objective_array(const std::vector<Subrecord>& subs, Signature subrecord) {
  std::size_t begin = subs.size();
  std::size_t end = subs.size();
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature == sig("ANAM")) {
      end = i;
      break;
    }
    if (subs[i].signature == sig("QOBJ") && begin == subs.size()) begin = i;
  }
  std::vector<std::size_t> out;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature == subrecord && (i < begin || i >= end)) out.push_back(i);
  }
  return out;
}

std::vector<std::size_t> first_occurrence(const std::vector<Subrecord>& subs, Signature subrecord) {
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature == subrecord) return {i};
  }
  return {};
}

std::vector<std::vector<std::size_t>> entry_payload_scopes(const Record& record, Signature subrecord) {
  std::vector<std::vector<std::size_t>> scopes;
  std::vector<std::size_t> current;
  bool saw_header = false;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    const auto signature = record.subrecords[i].signature;
    if (signature == sig("RDAT")) {
      if (!current.empty()) scopes.push_back(std::move(current));
      current.clear();
      saw_header = true;
      continue;
    }
    if (saw_header && signature == subrecord) current.push_back(i);
  }
  if (!saw_header && subrecord != sig("ANAM")) {
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      if (record.subrecords[i].signature == subrecord) current.push_back(i);
    }
  }
  if (!current.empty()) scopes.push_back(std::move(current));
  return scopes;
}

std::optional<std::vector<std::size_t>> flat_field_candidates(const Record& record, Signature subrecord,
                                                             bool repeated) {
  if (record.header.signature == sig("LENS") && subrecord == sig("DNAM")) {
    if (repeated) return after_marker(record.subrecords, sig("LFSP"), subrecord);
    return before_marker(record.subrecords, sig("LFSP"), subrecord);
  }
  if (record.header.signature == sig("SCCO") && subrecord == sig("XNAM")) {
    return before_marker(record.subrecords, sig("VNAM"), subrecord);
  }
  if (record.header.signature == sig("QUST") && subrecord == sig("NNAM")) {
    return outside_objective_array(record.subrecords, subrecord);
  }
  if (record.header.signature == sig("RACE") && subrecord == sig("MPGS")) {
    return first_occurrence(record.subrecords, subrecord);
  }
  if (record.header.signature == sig("PERK") && subrecord == sig("DATA") && repeated) {
    std::vector<std::size_t> out;
    for (std::size_t i = 1; i < record.subrecords.size(); ++i) {
      if (record.subrecords[i].signature == subrecord && record.subrecords[i - 1].signature == sig("PRKE")) {
        out.push_back(i);
      }
    }
    return out;
  }
  if (record.header.signature == sig("PERK") && subrecord == sig("DATA")) {
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      if (record.subrecords[i].signature == sig("PRKE")) break;
      if (record.subrecords[i].signature == subrecord) return std::vector<std::size_t>{i};
    }
    return std::vector<std::size_t>{};
  }
  if (record.header.signature != sig("PACK")) return std::nullopt;
  const auto& subs = record.subrecords;
  std::vector<std::size_t> out;
  if (subrecord == sig("CNAM") || subrecord == sig("QNAM")) {
    std::size_t boundary = subs.size();
    bool counter_seen = false;
    for (std::size_t i = 0; i < subs.size(); ++i) {
      if (subs[i].signature == sig("ANAM")) boundary = std::min(boundary, i);
      if (subs[i].signature != sig("PKCU")) continue;
      if (counter_seen || subs[i].data.size() != 12) return out;
      counter_seen = true;
      boundary = std::min(boundary, i);
    }
    for (std::size_t i = 0; i < boundary; ++i) {
      if (subs[i].signature == subrecord) out.push_back(i);
    }
    return out;
  }
  if (subrecord != sig("INAM")) return std::nullopt;
  std::array<std::size_t, 3> markers{subs.size(), subs.size(), subs.size()};
  const std::array tags{sig("POBA"), sig("POEA"), sig("POCA")};
  for (std::size_t i = 0; i < subs.size(); ++i) {
    for (std::size_t m = 0; m < tags.size(); ++m) {
      if (subs[i].signature != tags[m]) continue;
      if (markers[m] != subs.size() || !subs[i].data.empty()) return out;
      markers[m] = i;
    }
  }
  if (!(markers[0] < markers[1] && markers[1] < markers[2] && markers[2] < subs.size())) return out;
  for (std::size_t m = 0; m < markers.size(); ++m) {
    const auto end = m + 1 < markers.size() ? markers[m + 1] : subs.size();
    std::optional<std::size_t> idle;
    for (std::size_t i = markers[m] + 1; i < end; ++i) {
      if (subs[i].signature != subrecord) continue;
      if (idle || subs[i].data.size() != 4) return std::vector<std::size_t>{};
      idle = i;
    }
    if (!idle) return std::vector<std::size_t>{};
    out.push_back(*idle);
  }
  return out;
}

}

std::optional<std::vector<std::vector<std::size_t>>> behavior_field_candidate_scopes(
    const Record& record, Signature subrecord, bool repeated) {
  if (record.header.signature == sig("REGN") &&
      listed(subrecord.view(), {"RDOT", "RDGS", "RDWT", "RDSA", "ANAM"})) {
    return entry_payload_scopes(record, subrecord);
  }
  if (auto flat = flat_field_candidates(record, subrecord, repeated)) {
    return std::vector<std::vector<std::size_t>>{std::move(*flat)};
  }
  return std::nullopt;
}

std::optional<std::vector<std::size_t>> behavior_field_candidates(const Record& record, Signature subrecord,
                                                                 bool repeated) {
  const auto scopes = behavior_field_candidate_scopes(record, subrecord, repeated);
  if (!scopes) return std::nullopt;
  std::vector<std::size_t> flat;
  for (const auto& scope : *scopes) flat.insert(flat.end(), scope.begin(), scope.end());
  return flat;
}

bool behavior_field_payload_valid(const Record& record, const Subrecord& sub) {
  const auto tag = sub.signature.to_string();
  const auto size = sub.data.size();
  if (tag == "OBTS") return size >= (record.header.form_version < 91 ? 16u : 18u);
  if (record.header.signature == sig("PACK")) {
    if (tag == "PLDT") return (size == 8 || size == 12 || size == 16) && type(sub) >= 0 && type(sub) <= 14;
    if (tag == "PTDA") return size == 12 && type(sub) >= 0 && type(sub) <= 8;
    if (listed(tag, {"PKDT", "PSDT", "PKCU"})) return size == 12;
    if (listed(tag, {"CNAM", "QNAM", "INAM"})) return size == 4;
  }
  if (record.header.signature == sig("CSTY")) {
    if (tag == "CSME") return size == 36 || size == 40;
    if (tag == "CSLR") return size == 12 || size == 16 || size == 20;
  }
  if (record.header.signature == sig("IDLE") && tag == "ANAM") return size == 8;
  return true;
}

std::optional<std::vector<std::size_t>> behavior_formid_offsets(const Record& record,
                                                              const Subrecord& sub,
                                                              bool strict_remap) {
  const auto tag = sub.signature.to_string();
  const auto record_type = record.header.signature.to_string();
  const auto checked = [&](std::vector<std::size_t> offsets, bool valid) {
    if (!valid) {
      if (strict_remap) throw FormIdError("cannot safely remap malformed or unknown " + record_type + " " + tag);
      offsets.clear();
    }
    return offsets;
  };
  if (record_type == "IDLE" && tag == "ANAM") return checked({0, 4}, sub.data.size() == 8);
  if (record_type != "PACK") return std::nullopt;
  if (tag == "IDLA") {
    std::vector<std::size_t> offsets;
    for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) offsets.push_back(offset);
    return checked(offsets, sub.data.size() % 4 == 0);
  }
  if (tag == "CNAM" || tag == "QNAM" || tag == "PKCU") {
    std::size_t counters = 0;
    for (const auto& item : record.subrecords) {
      if (item.signature == sig("PKCU") && (++counters > 1 || item.data.size() != 12)) {
        return checked({}, false);
      }
    }
  }
  if (tag == "PLDT" || tag == "PTDA") {
    if (!behavior_field_payload_valid(record, sub)) return checked({}, false);
    const auto kind = type(sub);
    std::uint32_t target = 0;
    std::memcpy(&target, sub.data.data() + 4, sizeof(target));
    const bool unknown = (tag == "PLDT" ? kind == 12 || kind == 13 : kind == 6 || kind == 8) && target != 0;
    if (unknown) return checked({}, false);
    const bool link = tag == "PLDT" ? kind == 0 || kind == 1 || kind == 4 || kind == 6
                                     : kind == 0 || kind == 1 || kind == 3 || kind == 7;
    return link ? std::vector<std::size_t>{4} : std::vector<std::size_t>{};
  }
  if (tag == "PKCU") return checked({4}, sub.data.size() == 12);
  if (tag == "CNAM" || tag == "QNAM" || tag == "INAM") {
    const auto candidates = *behavior_field_candidates(record, sub.signature, false);
    const auto index = static_cast<std::size_t>(&sub - record.subrecords.data());
    const bool owned = std::find(candidates.begin(), candidates.end(), index) != candidates.end();
    if (!owned) {
      if (tag == "INAM") return checked({}, false);
      return std::vector<std::size_t>{};
    }
    return checked({0}, sub.data.size() == 4);
  }
  if (listed(tag, {"PKDT", "PSDT", "ANAM", "BNAM", "PNAM", "FNAM", "PRCB", "PKC2", "PFO2", "PFOR",
                   "UNAM", "XNAM", "POBA", "POEA", "POCA", "IDLF", "IDLC", "IDLT", "IDLB"})) {
    return std::vector<std::size_t>{};
  }
  return std::nullopt;
}

}

namespace fo4 {
namespace {

using fo4::binary::raw::read_u32;
using fo4::binary::raw::write_u32;

bool info_known_non_formid_signature(Signature signature) {
  return signature == sig_edid || signature == sig_enam || signature == sig_iovr ||
         signature == sig_nam0 ||
         signature == sig_nam1 || signature == sig_nam2 || signature == sig_nam3 ||
         signature == sig_nam4 || signature == sig_nam9 || signature == sig_tnam ||
         signature == sig_inam || signature == sig_rnam ||
         signature == sig_intv || signature == sig_alfa || signature == sig_gree ||
         signature == sig_tiqs || signature == sig_incc || signature == sig_wzmd ||
         signature == sig_cis1 || signature == sig_cis2;
}

bool info_known_link_signature(Signature signature) {
  return signature == sig_tpic || signature == sig_pnam || signature == sig_dnam ||
         signature == sig_gnam || signature == sig_snam || signature == sig_lnam ||
         signature == sig_sraf || signature == sig_anam || signature == sig_tsce ||
         signature == sig_onam || signature == sig_modq;
}

void visit_info_link_offsets(const Subrecord& sub, bool strict_remap, auto&& fn) {
  if (info_known_non_formid_signature(sub.signature)) return;

  if (info_known_link_signature(sub.signature)) {
    if (sub.data.size() != 4) {
      if (strict_remap) {
        throw FormIdError(
            "cannot safely remap malformed INFO FormLink subrecord " +
            sub.signature.to_string());
      }
      return;
    }
    fn(0);
    return;
  }

  if (sub.signature == sig_trda) {
    if (sub.data.size() != 20) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed INFO TRDA payload");
      }
      return;
    }
    if (read_u32(sub.data, 0) != 0xFFFFFFFFu) fn(0);
    fn(5);
    return;
  }

  if (sub.signature == sig_vmad || sub.signature == sig_ctda) return;
  if (strict_remap) {
    throw FormIdError(
        "cannot safely remap unknown INFO subrecord " + sub.signature.to_string());
  }
}

bool same_form_id_context(const PluginFormIdContext& left,
                          const PluginFormIdContext& right) {
  if (left.current_plugin != right.current_plugin ||
      left.current_kind != right.current_kind ||
      left.masters.size() != right.masters.size()) {
    return false;
  }
  for (std::size_t index = 0; index < left.masters.size(); ++index) {
    if (left.masters[index].key != right.masters[index].key ||
        left.masters[index].kind != right.masters[index].kind) {
      return false;
    }
  }
  return true;
}

bool is_listed_formid_signature(Signature signature) {
  const auto packed = signature.packed();
  const auto rows = generated_formid_subrecords();
  const auto begin = rows.begin();
  const auto end = rows.end();
  return std::find(begin, end, packed) != end;
}

bool allowed_unclaimed_payload(Signature record, Signature subrecord) {
  const auto allowed = generated_unclaimed_link_allowlist();
  return std::any_of(allowed.begin(), allowed.end(), [&](const UnclaimedLinkPair& pair) {
    return record == Signature::from_string(pair.record) &&
           subrecord == Signature::from_string(pair.subrecord);
  });
}

bool is_unclaimed_listed_payload(const Record& record, const Subrecord& sub, bool claimed) {
  return !claimed && !sub.data.empty() && sub.data.size() != 4 &&
         is_listed_formid_signature(sub.signature) &&
         !allowed_unclaimed_payload(record.header.signature, sub.signature);
}

bool refuses_unclaimed_listed_payload(const Record& record, const Subrecord& sub, bool claimed) {
  return is_unclaimed_listed_payload(record, sub, claimed) &&
         !schema::deliberate_non_formid_subrecord(record, sub) &&
         schema::formlink_fields(record.header.signature).empty() &&
         !schema::record_authoring_constraint(record.header.signature).has_value();
}

bool is_formid_array_signature(Signature signature) {
  return signature == sig_kwda || signature == Signature::from_string("SPLO") ||
         signature == sig_xlkr || signature == Signature::from_string("APPR");
}

bool record_specific_formid_array(const Record& record, const Subrecord& sub) {
  return record.header.signature == sig_navm && sub.signature == sig_onam;
}

bool navm_vertex_index_signature(const Record& record, const Subrecord& sub) {
  return record.header.signature == sig_navm &&
         (sub.signature == sig_pnam || sub.signature == sig_nnam);
}

bool visit_tagged_formid_slot(const Subrecord& sub, auto&& fn) {
  if (sub.data.size() < 8) {
    return false;
  }

  const auto type = read_u32(sub.data, 0);
  if (sub.signature == Signature::from_string("PTDT")) {
    if (type == 0 || type == 1) {
      fn(4);
    }
    return true;
  }

  if (sub.signature == Signature::from_string("PDTO")) {
    if (type == 0) {
      fn(4);
    }
    return true;
  }

  return false;
}

bool visit_structured_slots(Signature signature, std::size_t size, auto&& fn) {
  const auto packed = signature.packed();
  bool matched = false;
  for (const auto& slot : generated_structured_formids()) {
    if (slot.signature == packed && size >= slot.min_size) {
      fn(static_cast<std::size_t>(slot.offset));
      matched = true;
    }
  }
  return matched;
}

bool visit_coed_formids(const Subrecord& sub,
                        bool strict_remap,
                        const FormLinkTypeLookup& type_lookup,
                        const PluginFormIdContext* context,
                        auto&& fn) {
  if (sub.data.size() != 12) {
    if (strict_remap) {
      throw FormIdError("cannot safely remap malformed COED payload");
    }
    return true;
  }
  const auto owner_raw = RawFormId{read_u32(sub.data, 0)};
  const auto union_raw = read_u32(sub.data, 4);
  bool remap_global = false;
  if (!owner_raw.is_null() && union_raw != 0) {
    if (!type_lookup || context == nullptr) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap COED union without owner type");
      }
    } else {
      FormKey owner_key;
      try {
        owner_key = resolve_plugin_link(owner_raw, *context);
      } catch (const FormIdError&) {
        if (strict_remap) {
          throw FormIdError("cannot safely remap COED union: owner FormID does not resolve");
        }
        owner_key = FormKey{};
      }
      if (!owner_key.owner().empty() || owner_key.local().value() != 0) {
        const auto owner_type = type_lookup(owner_key);
        if (!owner_type.has_value()) {
          if (strict_remap) {
            throw FormIdError("cannot safely remap COED union: owner type unknown");
          }
        } else if (*owner_type == sig_npc_) {
          remap_global = true;
        } else if (*owner_type != sig_fact) {
          if (strict_remap) {
            throw FormIdError("cannot safely remap COED union: owner is not NPC_ or FACT");
          }
        }
      }
    }
  }
  fn(0);
  if (remap_global) {
    fn(4);
  }
  return true;
}

bool visit_link_offsets(const Record& record, const Subrecord& sub,
                        bool strict_remap,
                        const FormLinkTypeLookup& type_lookup,
                        const PluginFormIdContext* context,
                        auto&& fn) {
  if (sub.signature == sig_xxxx) {
    return true;
  }
  if (record.header.signature == sig_info) {
    if (sub.signature != sig_vmad && sub.signature != sig_ctda &&
        !info_known_non_formid_signature(sub.signature) &&
        !info_known_link_signature(sub.signature) && sub.signature != sig_trda) {
      visit_info_link_offsets(sub, strict_remap, fn);
      return true;
    }
    if (sub.signature == sig_trda || info_known_link_signature(sub.signature) ||
        info_known_non_formid_signature(sub.signature)) {
      visit_info_link_offsets(sub, strict_remap, fn);
      return true;
    }
  }
  if (record.header.signature == sig_ipds && sub.signature == sig_pnam) {
    if (sub.data.size() != 8) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed IPDS PNAM payload");
      }
      return true;
    }
    fn(0);
    fn(4);
    return true;
  }
  if (record.header.signature == sig_dobj && sub.signature == sig_dnam) {
    if (sub.data.size() % 8 != 0 ||
        std::count_if(record.subrecords.begin(), record.subrecords.end(),
                      [](const Subrecord& item) { return item.signature == sig_dnam; }) != 1) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed DOBJ DNAM payload or cardinality");
      }
      return true;
    }
    for (std::size_t offset = 4; offset < sub.data.size(); offset += 8) {
      fn(offset);
    }
    return true;
  }
  if (const auto assoc = mgef_assoc_item_formid_offsets(record, sub)) {
    for (const auto offset : *assoc) fn(offset);
  }
  if (const auto mixed = mixed_formid_offsets(record, sub, strict_remap)) {
    for (const auto offset : *mixed) fn(offset);
    return true;
  }
  if (sub.data.empty()) {
    return true;
  }
  if (record.header.signature == sig_race && sub.signature == sig_sraf) {
    return true;
  }
  if (record.header.signature == sig_qust) {
    if (sub.signature == sig_alfr || sub.signature == sig_alco) {
      if (sub.data.size() == 4) fn(0);
      return true;
    }
    if (sub.signature == sig_alla) {
      if (sub.data.size() % 8 != 0) {
        if (strict_remap) {
          throw FormIdError("cannot safely remap malformed QUST ALLA payload");
        }
        return true;
      }
      for (std::size_t offset = 0; offset < sub.data.size(); offset += 8) {
        fn(offset);
      }
      return true;
    }
    if (schema::qust_non_formid_signature(sub.signature)) {
      return true;
    }
  }
  if (record.header.signature == sig_wthr) {
    const auto sig = sub.signature;
    const auto size = sub.data.size();
    auto fail_malformed = [&](const char* message) {
      if (strict_remap) {
        throw FormIdError(message);
      }
    };
    if (sig == sig_mnam || sig == sig_nnam || sig == sig_gnam || sig == sig_tnam) {
      if (size != 4) {
        fail_malformed("cannot safely remap malformed WTHR FormLink payload");
        return true;
      }
      fn(0);
      return true;
    }
    if (sig == sig_imsp) {
      if (size != 16 && size != 32) {
        fail_malformed("cannot safely remap malformed WTHR IMSP payload");
        return true;
      }
      for (std::size_t offset = 0; offset < size; offset += 4) fn(offset);
      return true;
    }
    if (sig == sig_wgdr) {
      if (size != 32) {
        fail_malformed("cannot safely remap malformed WTHR WGDR payload");
        return true;
      }
      for (std::size_t offset = 0; offset < size; offset += 4) fn(offset);
      return true;
    }
    if (sig == sig_snam) {
      if (size != 8) {
        fail_malformed("cannot safely remap malformed WTHR SNAM payload");
        return true;
      }
      fn(0);
      return true;
    }
    if (sig == sig_unam) {
      if (size != 12 && size != 24) {
        fail_malformed("cannot safely remap malformed WTHR UNAM payload");
        return true;
      }
      fn(0);
      fn(8);
      return true;
    }
    if (sig == sig_vnam || sig == sig_wnam || sig == sig_lnam || sig == sig_nam1 ||
        sig == sig_pnam || sig == sig_jnam || sig == sig_nam0 || sig == sig_nam4 ||
        sig == sig_fnam || sig == sig_rnam || sig == sig_qnam || sig == sig_dalc ||
        sig == sig_data || sig == sig_edid) {
      return true;
    }
    if (is_listed_formid_signature(sig) && size == 4) {
      fail_malformed(
          "cannot safely remap unknown WTHR FormID-listed subrecord");
      return true;
    }
    return true;
  }
  if (record.header.signature == sig_clmt && sub.signature == sig_wlst) {
    if (sub.data.size() % 12 != 0) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed CLMT WLST payload");
      }
      return true;
    }
    for (std::size_t offset = 0; offset < sub.data.size(); offset += 12) {
      fn(offset);
      fn(offset + 8);
    }
    return true;
  }
  if (const auto offsets = struct_payload_formid_offsets(record, sub, strict_remap)) {
    for (const auto offset : *offsets) fn(offset);
    return true;
  }
  if (sub.signature == sig_obts) {
    const auto offsets = obts_formid_offsets(sub, record.header.form_version);
    if (!offsets.has_value()) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed OBTS template payload");
      }
      return true;
    }
    for (const auto offset : *offsets) fn(offset);
    return true;
  }
  if (is_navmesh_mixed_payload(record, sub)) {
    const auto offsets = navmesh_mixed_formid_offsets(record, sub);
    if (!offsets.has_value()) {
      if (strict_remap) {
        throw FormIdError(
            "cannot safely remap malformed NAVM/NAVI mixed FormID payload " +
            sub.signature.to_string());
      }
      return true;
    }
    for (const auto offset : *offsets) fn(offset);
    return true;
  }
  if (record.header.signature == sig_tes4 && sub.signature == sig_onam &&
      sub.data.size() % 4 == 0) {
    for (std::size_t i = 0; i < sub.data.size(); i += 4) {
      fn(i);
    }
    return true;
  }
  if (navm_vertex_index_signature(record, sub)) {
    return true;
  }
  if (record_specific_formid_array(record, sub) && sub.data.size() % 4 == 0) {
    for (std::size_t i = 0; i < sub.data.size(); i += 4) {
      fn(i);
    }
    return true;
  }
  if (schema::scene_action_topic_data(record, sub)) {
    if (sub.data.size() != 4) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed SCEN action Topic DATA payload");
      }
      return true;
    }
    fn(0);
    return true;
  }
  if (is_formid_array_signature(sub.signature) && sub.data.size() % 4 == 0) {
    for (std::size_t i = 0; i < sub.data.size(); i += 4) {
      fn(i);
    }
    return true;
  }
  if (is_listed_formid_signature(sub.signature) && sub.data.size() == 4 &&
      !schema::corpus_non_formid_slot(record, sub)) {
    fn(0);
    return true;
  }
  if (visit_tagged_formid_slot(sub, fn)) {
    return true;
  }
  if (sub.signature == sig_coed) {
    visit_coed_formids(sub, strict_remap, type_lookup, context, fn);
    return true;
  }
  if (visit_structured_slots(sub.signature, sub.data.size(), fn)) {
    return true;
  }
  if (sub.signature == sig_vmad) {
    if (strict_remap) {
      auto offsets = vmad_formid_offsets_for_remap(sub.data, record.header.signature);
      if (!offsets.has_value()) {
        throw FormIdError(
            "cannot safely remap incomplete VMAD: unsupported property types or "
            "an unparsed remainder would leave stale FormIDs behind");
      }
      for (const auto offset : *offsets) {
        fn(offset);
      }
    } else {
      for (const auto offset : vmad_formid_offsets(sub.data, record.header.signature)) {
        fn(offset);
      }
    }
    return true;
  }
  for (const auto offset : ctda_formid_offsets(sub)) {
    fn(offset);
  }
  return sub.signature == sig_ctda;
}

bool visit_formlink_offsets(const Record& record, const Subrecord& sub,
                            const schema::SubrecordFormLinkOffsets& schema_offsets,
                            bool strict_remap, const FormLinkTypeLookup& type_lookup,
                            const PluginFormIdContext* context, auto&& fn) {
  const auto index = static_cast<std::size_t>(&sub - record.subrecords.data());
  if (schema_offsets.empty() || schema_offsets[index].empty()) {
    const bool claimed = visit_link_offsets(record, sub, strict_remap, type_lookup, context, fn);
    if (strict_remap && refuses_unclaimed_listed_payload(record, sub, claimed)) {
      throw FormIdError("cannot safely remap unclaimed " +
                        record.header.signature.to_string() + " " + sub.signature.to_string() +
                        " payload of " + std::to_string(sub.data.size()) +
                        " bytes: no layout claims it, so a stale FormID would survive");
    }
    return claimed;
  }
  std::vector<std::size_t> offsets;
  visit_link_offsets(record, sub, strict_remap, type_lookup, context,
                     [&](std::size_t offset) { offsets.push_back(offset); });
  const auto& extra = schema_offsets[index];
  offsets.insert(offsets.end(), extra.begin(), extra.end());
  std::sort(offsets.begin(), offsets.end());
  offsets.erase(std::unique(offsets.begin(), offsets.end()), offsets.end());
  for (const auto offset : offsets) fn(offset);
  return true;
}

bool names_a_record(const Record& record, const Subrecord& sub, std::size_t offset) {
  return record.header.signature == sig_tes4 || (sub.signature == sig_nvnm && offset == 12) ||
         (sub.signature == sig_nvmi && offset + 4 == sub.data.size());
}

FormKey resolve_slot(bool record_id, RawFormId raw, const PluginFormIdContext& context) {
  if (record_id && raw.index_byte() <= context.masters.size()) {
    return resolve_plugin_form_id(raw, context);
  }
  return resolve_plugin_link(raw, context);
}

RawFormId encode_remapped_slot(bool record_id, const FormKey& key,
                               const PluginFormIdContext& dest) {
  if (record_id) return encode_plugin_record_id(key, dest);
  const auto raw = encode_plugin_form_id(key, dest);
  if (resolve_plugin_link(raw, dest) != key) {
    throw FormIdError(key.to_string() + " would read back as another form at this master position");
  }
  return raw;
}

bool remap_raw(bool record_id, std::span<std::byte> data, std::size_t offset,
               const PluginFormIdContext& old_context,
               const PluginFormIdContext& new_context) {
  if (offset + 4 > data.size()) {
    return false;
  }
  const auto raw = RawFormId{read_u32(data, offset)};
  if (raw.is_null() || raw.is_none()) {
    return false;
  }
  const auto encoded = encode_remapped_slot(record_id, resolve_slot(record_id, raw, old_context), new_context);
  if (encoded == raw) {
    return false;
  }
  write_u32(data, offset, encoded.value());
  return true;
}

void invalidate_record_payload(Record& record) {
  record.original_range.clear();
  record.header.data_size = 0;
  record.uncompressed_size = 0;
}
}

namespace {

void validate_raw_remap(bool record_id, std::span<const std::byte> data, std::size_t offset,
                        const PluginFormIdContext& old_context,
                        const PluginFormIdContext& new_context) {
  if (offset + 4 > data.size()) {
    return;
  }
  const auto raw = RawFormId{read_u32(data, offset)};
  if (raw.is_null() || raw.is_none()) {
    return;
  }
  (void)encode_remapped_slot(record_id, resolve_slot(record_id, raw, old_context), new_context);
}

void validate_record_form_links(const Record& record,
                                const PluginFormIdContext& old_context,
                                const PluginFormIdContext& new_context,
                                const FormLinkTypeLookup& type_lookup) {
  const auto schema_offsets = schema::schema_formlink_offsets(record);
  for (const auto& sub : record.subrecords) {
    const auto bytes = std::span<const std::byte>(sub.data);
    visit_formlink_offsets(record, sub, schema_offsets, true, type_lookup, &old_context,
                           [&](std::size_t offset) {
      validate_raw_remap(names_a_record(record, sub, offset), bytes, offset, old_context, new_context);
    });
  }
}

bool apply_record_form_links(Record& record, const PluginFormIdContext& old_context,
                             const PluginFormIdContext& new_context,
                             const FormLinkTypeLookup& type_lookup) {
  const auto schema_offsets = schema::schema_formlink_offsets(record);
  bool changed = false;
  for (auto& sub : record.subrecords) {
    auto bytes = std::span<std::byte>(sub.data);
    visit_formlink_offsets(record, sub, schema_offsets, true, type_lookup, &old_context,
                           [&](std::size_t offset) {
      if (remap_raw(names_a_record(record, sub, offset), bytes, offset, old_context, new_context)) {
        changed = true;
      }
    });
  }
  if (changed) {
    invalidate_record_payload(record);
  }
  return changed;
}

}

bool remap_record_form_links(Record& record,
                             const PluginFormIdContext& old_context,
                             const PluginFormIdContext& new_context,
                             const FormLinkTypeLookup& type_lookup) {
  require_decodable(record);
  if (record.header.signature == sig_info &&
      same_form_id_context(old_context, new_context)) {
    return false;
  }
  validate_record_form_links(record, old_context, new_context, type_lookup);
  return apply_record_form_links(record, old_context, new_context, type_lookup);
}

bool remap_record_form_links(Plugin& owner, Record& record,
                             const PluginFormIdContext& old_context,
                             const PluginFormIdContext& new_context,
                             const FormLinkTypeLookup& type_lookup) {
  if (!remap_record_form_links(record, old_context, new_context, type_lookup)) {
    return false;
  }
  owner.original_range.clear();
  return true;
}

bool remap_record_form_links_by_key(Record& record,
                                    const PluginFormIdContext& old_context,
                                    const PluginFormIdContext& new_context,
                                    const FormKeyTranslator& translate,
                                    const FormLinkTypeLookup& type_lookup) {
  require_decodable(record);
  const auto schema_offsets = schema::schema_formlink_offsets(record);
  bool changed = false;
  for (auto& sub : record.subrecords) {
    auto bytes = std::span<std::byte>(sub.data);
    visit_formlink_offsets(record, sub, schema_offsets, true, type_lookup, &old_context,
                           [&](std::size_t offset) {
      if (offset + 4 > bytes.size()) return;
      const auto raw = RawFormId{read_u32(bytes, offset)};
      if (raw.is_null() || raw.is_none()) return;
      const bool record_id = names_a_record(record, sub, offset);
      auto key = resolve_slot(record_id, raw, old_context);
      if (const auto translated = translate(key)) key = *translated;
      const auto encoded = encode_remapped_slot(record_id, key, new_context);
      if (encoded == raw) return;
      write_u32(bytes, offset, encoded.value());
      changed = true;
    });
  }
  if (changed) {
    record.original_range.clear();
    record.header.data_size = 0;
    record.uncompressed_size = 0;
  }
  return changed;
}

FormLinkTypeLookup plugin_type_lookup(const Plugin& plugin) {
  return [&plugin](const FormKey& key) -> std::optional<Signature> {
    const auto* record = find_record(plugin, key);
    if (record == nullptr) return std::nullopt;
    return record->header.signature;
  };
}

void remap_form_links(Plugin& plugin, const PluginFormIdContext& old_context,
                      const PluginFormIdContext& new_context,
                      FormLinkTypeLookup type_lookup) {
  if (!type_lookup) type_lookup = plugin_type_lookup(plugin);
  visit_records(plugin, [](const Record& record) { require_decodable(record); });
  const auto skipped = [&](const Record& record) {
    return record.header.signature == sig_info &&
           same_form_id_context(old_context, new_context);
  };
  visit_records(plugin, [&](const Record& record) {
    if (!skipped(record)) validate_record_form_links(record, old_context, new_context, type_lookup);
  });
  bool changed = false;
  visit_records(plugin, [&](Record& record) {
    if (skipped(record)) {
      return;
    }
    if (apply_record_form_links(record, old_context, new_context, type_lookup)) {
      changed = true;
    }
  });
  if (changed) {
    plugin.original_range.clear();
  }
}

namespace {

std::size_t rekey_links(Plugin& plugin,
                        const FormKey& old_key,
                        const FormKey& new_key,
                        const FormKey* only_record,
                        bool in_place) {
  std::optional<Plugin> copy;
  if (!in_place) copy = plugin;
  Plugin& next = in_place ? plugin : *copy;
  const auto context = plugin_form_id_context(next);
  const auto type_lookup = plugin_type_lookup(plugin);
  std::size_t changed_links = 0;

  visit_records(next, [&](Record& record) {
    if (only_record != nullptr && record.form_key != *only_record) return;
    require_decodable(record);
    bool changed = false;
    const auto schema_offsets = schema::schema_formlink_offsets(record);
    for (auto& sub : record.subrecords) {
      auto bytes = std::span<std::byte>(sub.data);
      visit_formlink_offsets(record, sub, schema_offsets, true, type_lookup, &context,
                             [&](std::size_t offset) {
        if (offset + 4 > bytes.size()) return;
        const auto raw = RawFormId{read_u32(bytes, offset)};
        if (raw.is_null() || raw.is_none()) return;
        const bool record_id = names_a_record(record, sub, offset);
        if (resolve_slot(record_id, raw, context) != old_key) return;
        const auto replacement = encode_remapped_slot(record_id, new_key, context);
        if (replacement == raw) return;
        write_u32(bytes, offset, replacement.value());
        changed = true;
        ++changed_links;
      });
    }
    if (changed) {
      record.original_range.clear();
      record.header.data_size = 0;
      record.uncompressed_size = 0;
    }
  });

  if (changed_links != 0) {
    next.original_range.clear();
  }
  if (!in_place) plugin = std::move(*copy);
  return changed_links;
}

}

void rekey_form_links(Plugin& plugin,
                      const FormKey& old_key,
                      const FormKey& new_key) {
  rekey_links(plugin, old_key, new_key, nullptr, false);
}

void rekey_form_links_in_place(Plugin& plugin,
                               const FormKey& old_key,
                               const FormKey& new_key) {
  rekey_links(plugin, old_key, new_key, nullptr, true);
}

std::size_t rekey_record_form_links(Plugin& plugin,
                                    const FormKey& record_key,
                                    const FormKey& old_key,
                                    const FormKey& new_key) {
  return rekey_links(plugin, old_key, new_key, &record_key, false);
}

std::vector<FormLinkHit> collect_form_links(const Plugin& plugin) {
  return collect_form_links_detailed(plugin).links;
}

namespace {

void collect_record_links(const Record& record, const PluginFormIdContext& context,
                          const FormLinkTypeLookup& type_lookup, FormLinkCollection& result) {
  auto& hits = result.links;
  bool current_record_incomplete = false;
  bool current_record_unsupported = false;
  std::map<std::uint32_t, std::size_t> ordinals;
  const auto schema_offsets = schema::schema_formlink_offsets(record);
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_vmad) {
      const auto coverage = vmad_coverage(sub.data, record.header.signature);
      if (!coverage.complete()) current_record_incomplete = true;
      if (coverage.unsupported) current_record_unsupported = true;
    }
    const auto ordinal = ordinals[sub.signature.packed()]++;
    const bool claimed = visit_formlink_offsets(
        record, sub, schema_offsets, false, type_lookup, &context, [&](std::size_t position) {
      if (position + 4 > sub.data.size()) {
        return;
      }
      FormLinkHit hit;
      hit.record = record.form_key;
      hit.subrecord = sub.signature;
      hit.subrecord_ordinal = ordinal;
      hit.offset = position;
      hit.raw = RawFormId{read_u32(sub.data, position)};
      if (!hit.raw.is_null()) {
        try {
          hit.key = resolve_slot(names_a_record(record, sub, position), hit.raw, context);
        } catch (const FormIdError&) {
        }
      }
      hits.push_back(std::move(hit));
    });
    if (is_unclaimed_listed_payload(record, sub, claimed)) {
      result.unclaimed_link_payloads.push_back(
          UnclaimedLinkPayload{record.form_key, sub.signature, ordinal, sub.data.size()});
    }
  }
  if (current_record_incomplete) {
    ++result.records_with_incomplete_vmad;
  }
  if (current_record_unsupported) {
    result.unsupported_vmad_records.push_back(record.form_key);
  }
}

}

FormLinkCollection collect_record_form_links(const Record& record,
                                             const PluginFormIdContext& context,
                                             const FormLinkTypeLookup& type_lookup) {
  FormLinkCollection result;
  collect_record_links(record, context, type_lookup, result);
  return result;
}

FormLinkCollection collect_form_links_detailed(const Plugin& plugin, const FormLinkTypeLookup& external_lookup) {
  FormLinkCollection result;
  const auto context = plugin_form_id_context(plugin);
  const auto type_lookup = external_lookup ? external_lookup : plugin_type_lookup(plugin);
  visit_records(plugin, [&](const Record& source) {
    std::optional<Record> scratch;
    const Record& record = transient_view(source, scratch);
    collect_record_links(record, context, type_lookup, result);
  });
  return result;
}

}
