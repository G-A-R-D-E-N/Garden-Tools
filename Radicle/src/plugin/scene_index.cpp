#include "scene_writer_internal.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/plugin/scene_writer.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/plugin_core/scene_layout.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/info_responses.hpp"
#include "fo4/binary/raw.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fo4::detail {
namespace {

using detail::locate_mutable_record;
using detail::mark_record_modified;

std::optional<std::uint32_t> read_u32(const Record& record, std::size_t at) {
  const auto& data = record.subrecords[at].data;
  if (data.size() != 4) return std::nullopt;
  return fo4::binary::checked::read_u32(data);
}

void write_u32(Record& record, std::size_t at, std::uint32_t value) {
  auto& data = record.subrecords[at].data;
  if (data.size() != 4) {
    throw schema::ScalarError("scene index field is not four bytes");
  }
  for (std::size_t byte = 0; byte < 4; ++byte) {
    data[byte] = std::byte{static_cast<std::uint8_t>((value >> (8 * byte)) & 0xFFu)};
  }
}

std::optional<std::size_t> header_member(const Record& record,
                                         const env::detail::SceneLayout& layout,
                                         std::size_t action,
                                         Signature tag) {
  std::optional<std::size_t> found;
  const auto& span = layout.actions[action];
  for (std::size_t at = span.open + 1; at < span.header_end; ++at) {
    if (record.subrecords[at].signature != tag) continue;
    if (found) {
      throw schema::ScalarError("scene action has a duplicate " + tag.to_string() + " header member");
    }
    found = at;
  }
  return found;
}

std::optional<std::size_t> tail_last_action_index(const Record& record,
                                                  const env::detail::SceneLayout& layout) {
  std::optional<std::size_t> found;
  for (std::size_t at = layout.tail; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature != sig("INAM")) continue;
    if (found) throw schema::ScalarError("scene has a duplicate Last Action Index subrecord");
    found = at;
  }
  return found;
}

std::uint32_t removed_phase() { return k_scene_phase_removed; }

}

std::size_t tail_anchor(const Record& record) {
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    const auto tag = record.subrecords[at].signature;
    if (tag == sig("PNAM") || tag == sig("INAM") || tag == sig("CRIS") || tag == sig("SCQS") ||
        tag == sig("TNAM")) {
      return at;
    }
  }
  return record.subrecords.size();
}

std::size_t groups_end(const env::detail::SceneLayout& layout, const Record& record) {
  if (!layout.actions.empty()) return layout.actions.back().close + 1;
  if (!layout.actors.empty()) return layout.actors.back() + 3;
  if (!layout.phases.empty()) return layout.phases.back().close + 1;
  return tail_anchor(record);
}

std::size_t phase_anchor(const env::detail::SceneLayout& layout,
                         const Record& record,
                         std::size_t index) {
  if (index < layout.phases.size()) return layout.phases[index].open;
  if (!layout.phases.empty()) return layout.phases.back().close + 1;
  if (!layout.actors.empty()) return layout.actors.front();
  if (!layout.actions.empty()) return layout.actions.front().open;
  return tail_anchor(record);
}

std::size_t actor_anchor(const env::detail::SceneLayout& layout,
                         const Record& record,
                         std::size_t index) {
  if (index < layout.actors.size()) return layout.actors[index];
  if (!layout.actors.empty()) return layout.actors.back() + 3;
  if (!layout.actions.empty()) return layout.actions.front().open;
  return groups_end(layout, record);
}

std::size_t action_anchor(const env::detail::SceneLayout& layout,
                          const Record& record,
                          std::size_t index) {
  if (index < layout.actions.size()) return layout.actions[index].open;
  if (!layout.actions.empty()) return layout.actions.back().close + 1;
  return groups_end(layout, record);
}

std::vector<PhaseReference> action_phase_references(const Record& record,
                                                    const env::detail::SceneLayout& layout,
                                                    std::size_t phase_count) {
  std::vector<PhaseReference> out;
  for (std::size_t action = 0; action < layout.actions.size(); ++action) {
    for (const auto tag : {sig("SNAM"), sig("ENAM")}) {
      const auto at = header_member(record, layout, action, tag);
      if (!at) continue;
      const auto value = read_u32(record, *at);
      if (!value) {
        throw schema::ScalarError("scene action " + std::to_string(action) + " has a " +
                                  tag.to_string() + " header member that is not four bytes");
      }
      if (*value >= phase_count) {
        throw schema::ScalarError("scene action " + std::to_string(action) + " references phase " +
                                  std::to_string(*value) + " but the scene has " +
                                  std::to_string(phase_count) + " phases");
      }
      out.push_back(PhaseReference{*at, *value, action});
    }
  }
  return out;
}

void check_phase_mapping(const std::vector<PhaseReference>& references,
                         const std::vector<std::uint32_t>& old_to_new) {
  for (const auto& reference : references) {
    if (reference.value >= old_to_new.size()) {
      throw schema::ScalarError("scene action " + std::to_string(reference.action) +
                                " references a phase the scene does not have");
    }
    if (old_to_new[reference.value] == removed_phase()) {
      throw schema::ScalarError("scene action " + std::to_string(reference.action) +
                                " references the phase this edit removes");
    }
  }
}

void remap_phase_references(Record& record,
                            const std::vector<PhaseReference>& references,
                            const std::vector<std::uint32_t>& old_to_new) {
  check_phase_mapping(references, old_to_new);
  for (const auto& reference : references) {
    const auto mapped = old_to_new[reference.value];
    if (mapped != reference.value) write_u32(record, reference.subrecord, mapped);
  }
}

void remap_scene_phase_vmad(Plugin& plugin, const Record& record,
                            const std::vector<std::uint32_t>& old_to_new) {
  static_cast<void>(remap_scene_phase_indices(plugin, record.form_key, old_to_new));
}

std::uint32_t action_index_base(const Record& record, const env::detail::SceneLayout& layout) {
  bool found = false;
  std::uint32_t base = 0;
  for (std::size_t action = 0; action < layout.actions.size(); ++action) {
    const auto at = header_member(record, layout, action, sig("INAM"));
    if (!at) continue;
    const auto value = read_u32(record, *at);
    if (!value) {
      throw schema::ScalarError("scene action " + std::to_string(action) +
                                " has an Index header member that is not four bytes");
    }
    const auto position = static_cast<std::uint32_t>(action);
    if (!found) {
      if (*value == position) {
        base = 0;
      } else if (*value == position + 1) {
        base = 1;
      } else {
        throw schema::ScalarError("scene action indices do not follow the stored action order, "
                                  "so a renumber would change their meaning");
      }
      found = true;
      continue;
    }
    if (*value != position + base) {
      throw schema::ScalarError("scene action indices do not follow the stored action order, "
                                "so a renumber would change their meaning");
    }
  }
  const auto last = tail_last_action_index(record, layout);
  if (last) {
    const auto value = read_u32(record, *last);
    if (!value) throw schema::ScalarError("scene Last Action Index is not four bytes");
    const auto expected = layout.actions.empty()
                              ? base
                              : base + static_cast<std::uint32_t>(layout.actions.size()) - 1;
    if (*value != expected) {
      throw schema::ScalarError("scene Last Action Index does not follow the stored action order, "
                                "so a renumber would change its meaning");
    }
  }
  return base;
}

void renumber_actions(Record& record, const env::detail::SceneLayout& layout, std::uint32_t base) {
  for (std::size_t action = 0; action < layout.actions.size(); ++action) {
    const auto at = header_member(record, layout, action, sig("INAM"));
    if (!at) continue;
    const auto wanted = base + static_cast<std::uint32_t>(action);
    if (read_u32(record, *at) != wanted) write_u32(record, *at, wanted);
  }
  const auto last = tail_last_action_index(record, layout);
  if (!last) return;
  const auto wanted = layout.actions.empty()
                          ? base
                          : base + static_cast<std::uint32_t>(layout.actions.size()) - 1;
  if (read_u32(record, *last) != wanted) write_u32(record, *last, wanted);
}

void move_span(Record& record, std::size_t open, std::size_t close, std::size_t anchor) {
  if (open > close || close >= record.subrecords.size()) {
    throw schema::ScalarError("scene group span is outside the record");
  }
  std::vector<Subrecord> moved(record.subrecords.begin() + static_cast<std::ptrdiff_t>(open),
                               record.subrecords.begin() + static_cast<std::ptrdiff_t>(close) + 1);
  record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(open),
                          record.subrecords.begin() + static_cast<std::ptrdiff_t>(close) + 1);
  const auto span = close - open + 1;
  if (anchor > open) anchor -= span;
  if (anchor > record.subrecords.size()) anchor = record.subrecords.size();
  record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(anchor),
                           std::make_move_iterator(moved.begin()),
                           std::make_move_iterator(moved.end()));
}

}

namespace fo4 {

SubrecordGroupMutationStatus move_scene_phase(Plugin& plugin, const FormKey& scene,
                                              std::size_t from, std::size_t to) {
  auto* record = detail::locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (from >= layout.phases.size() || to >= layout.phases.size()) {
    return SubrecordGroupMutationStatus::index_out_of_range;
  }
  if (from == to) return SubrecordGroupMutationStatus::unchanged;
  const auto count = layout.phases.size();
  std::vector<std::uint32_t> mapping(count);
  for (std::size_t index = 0; index < count; ++index) mapping[index] = static_cast<std::uint32_t>(index);
  const auto removed = mapping[from];
  mapping.erase(mapping.begin() + static_cast<std::ptrdiff_t>(from));
  mapping.insert(mapping.begin() + static_cast<std::ptrdiff_t>(to), removed);

  std::vector<std::uint32_t> old_to_new(count);
  for (std::size_t index = 0; index < count; ++index) {
    old_to_new[mapping[index]] = static_cast<std::uint32_t>(index);
  }
  const auto references = detail::action_phase_references(*record, layout, count);
  const auto span = layout.phases[from];
  auto anchor_index = to;

  if (to > from) { anchor_index = to + 1; }
  const auto anchor = detail::phase_anchor(layout, *record, anchor_index);
  detail::remap_scene_phase_vmad(plugin, *record, old_to_new);
  detail::remap_phase_references(*record, references, old_to_new);
  detail::move_span(*record, span.open, span.close, anchor);
  detail::mark_record_modified(plugin, *record);
  return SubrecordGroupMutationStatus::updated;
}

SubrecordGroupMutationStatus move_scene_action(Plugin& plugin, const FormKey& scene,
                                               std::size_t from, std::size_t to) {
  auto* record = detail::locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (from >= layout.actions.size() || to >= layout.actions.size()) {
    return SubrecordGroupMutationStatus::index_out_of_range;
  }
  if (from == to) return SubrecordGroupMutationStatus::unchanged;
  const auto base = detail::action_index_base(*record, layout);
  const auto span = layout.actions[from];
  auto anchor_index = to;

  if (to > from) { anchor_index = to + 1; }
  const auto anchor = detail::action_anchor(layout, *record, anchor_index);
  detail::move_span(*record, span.open, span.close, anchor);
  const auto moved = detail::checked_scene_layout(*record);
  detail::renumber_actions(*record, moved, base);
  detail::mark_record_modified(plugin, *record);
  return SubrecordGroupMutationStatus::updated;
}

}

namespace fo4::env::detail {
namespace {

constexpr std::array k_action_header{sig("NAM0"), sig("ALID"), sig("INAM"), sig("FNAM"), sig("SNAM"), sig("ENAM")};

void empty(const Subrecord& sub) {
  if (!sub.data.empty()) throw SceneLayoutError(sub.signature, "marker must be empty");
}

std::size_t action_header_end(std::span<const Subrecord> subs, std::size_t open, std::size_t close) {
  std::size_t next = 0, at = open + 1;
  for (; at < close; ++at) {
    const auto found = std::find(k_action_header.begin() + static_cast<std::ptrdiff_t>(next),
                                 k_action_header.end(), subs[at].signature);
    if (found == k_action_header.end()) break;
    next = static_cast<std::size_t>(found - k_action_header.begin()) + 1;
  }
  return at;
}

}

SceneLayout scene_layout(std::span<const Subrecord> subs) {
  SceneLayout out;
  out.first_group = subs.size();
  for (std::size_t i = 0; i < subs.size(); ++i) {
    const auto tag = subs[i].signature;
    if (tag == sig("HNAM")) {
      out.first_group = std::min(out.first_group, i);
      empty(subs[i]);
      std::size_t close = i + 1;
      std::vector<std::size_t> next;
      for (; close < subs.size() && subs[close].signature != sig("HNAM"); ++close) {
        if (subs[close].signature == sig("ANAM") || subs[close].signature == sig("ALID")) {
          throw SceneLayoutError(tag, "phase crosses a later group");
        }
        if (subs[close].signature == sig("NEXT")) {
          empty(subs[close]);
          next.push_back(close);
        }
      }
      if (close == subs.size() || next.size() != 2) {
        throw SceneLayoutError(tag, "phase requires two NEXT separators and HNAM close");
      }
      empty(subs[close]);
      out.phases.push_back({i, next[0], next[1], close});
      out.tail = close + 1;
      i = close;
    } else if (tag == sig("ALID")) {
      out.first_group = std::min(out.first_group, i);
      if (i + 2 >= subs.size() || subs[i].data.size() != 4 || subs[i + 1].signature != sig("LNAM") ||
          subs[i + 1].data.size() != 4 || subs[i + 2].signature != sig("DNAM") || subs[i + 2].data.size() != 4) {
        throw SceneLayoutError(tag, "actor requires ALID/LNAM/DNAM four-byte triplet");
      }
      out.actors.push_back(i);
      i += 2;
      out.tail = i + 1;
    } else if (tag == sig("ANAM")) {
      out.first_group = std::min(out.first_group, i);
      if (subs[i].data.size() != 2) throw SceneLayoutError(tag, "action opener must be two bytes");
      std::size_t close = i + 1;
      while (close < subs.size() && subs[close].signature != sig("ANAM")) ++close;
      if (close == subs.size()) throw SceneLayoutError(tag, "action requires an empty ANAM close");
      empty(subs[close]);
      out.actions.push_back({i, action_header_end(subs, i, close), close});
      out.tail = close + 1;
      i = close;
    } else if (tag == sig("NEXT")) {
      throw SceneLayoutError(tag, "NEXT outside a phase");
    }
  }
  return out;
}

}

namespace fo4 {
namespace {

Signature tag(const char* name) { return Signature::from_string(name); }

struct CameraScope {
  std::size_t begin;
  std::size_t end;
  std::optional<std::size_t> camera;
};

std::optional<CameraScope> camera_scope(const Record& record, std::size_t action) {
  const auto layout = detail::checked_scene_layout(record);
  if (action >= layout.actions.size()) return std::nullopt;
  const auto& group = layout.actions[action];
  const auto& type = record.subrecords[group.open].data;
  if (type.size() != 2 || type[0] != std::byte{0} || type[1] != std::byte{0}) return std::nullopt;
  CameraScope result{group.header_end, group.close, std::nullopt};
  for (auto i = result.begin; i < result.end; ++i) {
    const auto& sub = record.subrecords[i];
    if (sub.signature != tag("CRIS")) continue;
    if (result.camera || sub.data.size() != 8) throw schema::FormLinkFieldError("dialogue camera is malformed");
    float fov, rate;
    std::memcpy(&fov, sub.data.data(), 4); std::memcpy(&rate, sub.data.data() + 4, 4);
    if (!std::isfinite(fov) || !std::isfinite(rate)) throw schema::FormLinkFieldError("dialogue camera is not finite");
    result.camera = i;
  }
  return result;
}

std::optional<std::size_t> camera_insert_anchor(const Record& record, const CameraScope& scope) {
  const std::array known{tag("DATA"), tag("DMAX"), tag("DMIN"), tag("DEMO"), tag("DEVA"),
                         tag("HTID"), tag("VENC"), tag("ONAM"), tag("PNAM")};
  std::array<bool, 9> seen{};
  auto anchor = scope.end;
  for (auto i = scope.begin; i < scope.end; ++i) {
    const auto& sub = record.subrecords[i];
    const auto found = std::find(known.begin(), known.end(), sub.signature);
    if (found == known.end()) return std::nullopt;
    const auto index = static_cast<std::size_t>(found - known.begin());
    if (seen[index] || (sub.signature == tag("HTID") ? sub.data.size() % 4 != 0 : sub.data.size() != 4)) return std::nullopt;
    if (index >= 3 && anchor == scope.end) anchor = i;
    if (index < 3 && anchor != scope.end) return std::nullopt;
    seen[index] = true;
  }
  return anchor;
}

}

std::optional<SceneActionCameraState> read_scene_action_camera(const Plugin& plugin, const FormKey& scene,
                                                               std::size_t action) {
  const auto* record = find_record(plugin, scene);
  if (!record || record->header.signature != tag("SCEN")) return std::nullopt;
  require_decodable(*record);
  const auto scope = camera_scope(*record, action);
  if (!scope) return std::nullopt;
  SceneActionCameraState result;
  if (scope->camera) {
    SceneActionCamera value;
    const auto& data = record->subrecords[*scope->camera].data;
    static_assert(sizeof(float) == 4);
    std::memcpy(&value.fov, data.data(), 4); std::memcpy(&value.rate, data.data() + 4, 4);
    result.value = value;
  }
  return result;
}

FormLinkFieldMutationStatus set_scene_action_camera(Plugin& plugin, const FormKey& scene, std::size_t action,
                                                    std::optional<SceneActionCamera> value) {
  auto* record = detail::locate_mutable_record(plugin, scene);
  if (!record) return FormLinkFieldMutationStatus::record_missing;
  if (record->header.signature != tag("SCEN")) return FormLinkFieldMutationStatus::record_mismatch;
  const auto scope = camera_scope(*record, action);
  if (!scope) return FormLinkFieldMutationStatus::subrecord_missing;
  std::vector<std::byte> bytes;
  if (value) {
    if (!std::isfinite(value->fov) || !std::isfinite(value->rate) ||
        std::abs(value->fov) > 1e9f || std::abs(value->rate) > 1e9f)
      throw schema::FormLinkFieldError("dialogue camera values are outside the supported float range");
    bytes.resize(8);
    std::memcpy(bytes.data(), &value->fov, 4); std::memcpy(bytes.data() + 4, &value->rate, 4);
  }
  if ((!value && !scope->camera) || (value && scope->camera && record->subrecords[*scope->camera].data == bytes))
    return FormLinkFieldMutationStatus::unchanged;
  std::optional<std::size_t> anchor;
  if (value && !scope->camera) {
    anchor = camera_insert_anchor(*record, *scope);
    if (!anchor) return FormLinkFieldMutationStatus::subrecord_missing;
  }
  auto updated = record->subrecords;
  if (!value) updated.erase(updated.begin() + static_cast<std::ptrdiff_t>(*scope->camera));
  else if (scope->camera) updated[*scope->camera].data = std::move(bytes);
  else updated.insert(updated.begin() + static_cast<std::ptrdiff_t>(*anchor), Subrecord{tag("CRIS"), std::move(bytes), false});
  record->subrecords = std::move(updated);
  detail::mark_record_modified(plugin, *record);
  return FormLinkFieldMutationStatus::updated;
}

}

namespace fo4 {
namespace {

enum class Edit { insert, set, remove };

void validate_phase_name(const Record& record, std::pair<std::size_t, std::size_t> entry) {
  for (auto i = entry.first + 1; i < entry.second; ++i) {
    const auto& sub = record.subrecords[i];
    if (sub.signature != tag("SSPN")) continue;
    if (std::find(sub.data.begin(), sub.data.end() - 1, std::byte{0}) != sub.data.end() - 1)
      throw schema::FormLinkFieldError("Start Scene phase name contains an embedded NUL");
  }
}

FormLinkFieldMutationStatus edit_phase(Plugin& plugin, const FormKey& scene, std::size_t action, std::size_t index,
                                       Signature field, const std::optional<std::vector<std::byte>>& value) {
  auto* record = detail::locate_mutable_record(plugin, scene);
  if (!record) return FormLinkFieldMutationStatus::record_missing;
  if (record->header.signature != tag("SCEN")) return FormLinkFieldMutationStatus::record_mismatch;
  const auto parsed = detail::start_scene_layout(*record, action);
  if (!parsed || index >= parsed->entries.size()) return FormLinkFieldMutationStatus::subrecord_missing;
  const auto entry = parsed->entries[index];
  validate_phase_name(*record, entry);
  auto found = entry.second, anchor = entry.second;
  for (auto i = entry.first + 1; i < entry.second; ++i) {
    const auto current = record->subrecords[i].signature;
    if (current == field) { found = i; break; }
    if (field == tag("INTT") || current != tag("INTT")) { anchor = i; break; }
  }
  if ((!value && found == entry.second) || (value && found != entry.second && record->subrecords[found].data == *value))
    return FormLinkFieldMutationStatus::unchanged;
  auto updated = record->subrecords;
  if (!value) updated.erase(updated.begin() + static_cast<std::ptrdiff_t>(found));
  else if (found != entry.second) updated[found].data = *value;
  else updated.insert(updated.begin() + static_cast<std::ptrdiff_t>(anchor), Subrecord{field, *value, false});
  record->subrecords = std::move(updated);
  detail::mark_record_modified(plugin, *record);
  return FormLinkFieldMutationStatus::updated;
}

FormLinkFieldMutationStatus edit_scene_start(Plugin& plugin, const FormKey& scene, std::size_t action,
                                              std::size_t index, const FormKey* target, Edit edit) {
  auto* record = detail::locate_mutable_record(plugin, scene);
  if (!record) return FormLinkFieldMutationStatus::record_missing;
  if (record->header.signature != tag("SCEN")) return FormLinkFieldMutationStatus::record_mismatch;
  const auto parsed = detail::start_scene_layout(*record, action);
  if (!parsed) return FormLinkFieldMutationStatus::subrecord_missing;
  const auto& entries = parsed->entries;
  const auto marker = parsed->marker;
  if ((edit == Edit::insert && index > entries.size()) || (edit != Edit::insert && index >= entries.size())) {
    return FormLinkFieldMutationStatus::subrecord_missing;
  }
  std::vector<std::byte> encoded;
  if (target) {
    if (target->owner().empty()) throw schema::FormLinkFieldError("Start Scene target requires an owner");
    if (target->owner() == plugin.key) {
      const auto* found = find_record(plugin, *target);
      if (!found || found->header.signature != tag("SCEN")) throw schema::FormLinkFieldError("Start Scene target must be SCEN");
    }
    const auto raw = encode_plugin_form_id(*target, plugin_form_id_context(plugin)).value();
    if (raw == 0) throw schema::FormLinkFieldError("Start Scene target cannot encode as null");
    for (unsigned shift = 0; shift != 32; shift += 8) encoded.push_back(std::byte{static_cast<std::uint8_t>(raw >> shift)});
  }
  if (edit == Edit::set && record->subrecords[entries[index].first].data == encoded) return FormLinkFieldMutationStatus::unchanged;
  auto updated = record->subrecords;
  if (edit == Edit::insert) {
    const auto at = index == entries.size() ? marker : entries[index].first;
    updated.insert(updated.begin() + static_cast<std::ptrdiff_t>(at), Subrecord{tag("LCEP"), std::move(encoded), false});
  } else if (edit == Edit::set) {
    updated[entries[index].first].data = std::move(encoded);
  } else {
    updated.erase(updated.begin() + static_cast<std::ptrdiff_t>(entries[index].first),
                  updated.begin() + static_cast<std::ptrdiff_t>(entries[index].second));
  }
  record->subrecords = std::move(updated);
  detail::mark_record_modified(plugin, *record);
  return FormLinkFieldMutationStatus::updated;
}

}

std::optional<SceneStartPhase> read_scene_action_start_phase(const Plugin& plugin, const FormKey& scene,
                                                            std::size_t action, std::size_t index) {
  const auto* record = find_record(plugin, scene);
  if (!record || record->header.signature != tag("SCEN")) return std::nullopt;
  require_decodable(*record);
  const auto parsed = detail::start_scene_layout(*record, action);
  if (!parsed || index >= parsed->entries.size()) return std::nullopt;
  const auto entry = parsed->entries[index];
  validate_phase_name(*record, entry);
  SceneStartPhase result;
  for (auto i = entry.first + 1; i < entry.second; ++i) {
    const auto& sub = record->subrecords[i];
    if (sub.signature == tag("INTT")) {
      result.index = static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(sub.data[0]) |
                                               (std::to_integer<std::uint16_t>(sub.data[1]) << 8));
    } else if (sub.signature == tag("SSPN")) {
      result.name = std::string(reinterpret_cast<const char*>(sub.data.data()), sub.data.size() - 1);
    }
  }
  return result;
}

FormLinkFieldMutationStatus set_scene_action_start_phase_index(Plugin& plugin, const FormKey& scene,
    std::size_t action, std::size_t index, std::optional<std::uint16_t> value) {
  std::optional<std::vector<std::byte>> data;
  if (value) data = std::vector<std::byte>{std::byte{static_cast<std::uint8_t>(*value)},
                                            std::byte{static_cast<std::uint8_t>(*value >> 8)}};
  return edit_phase(plugin, scene, action, index, tag("INTT"), data);
}

FormLinkFieldMutationStatus set_scene_action_start_phase_name(Plugin& plugin, const FormKey& scene,
    std::size_t action, std::size_t index, std::optional<std::string_view> value) {
  std::optional<std::vector<std::byte>> data;
  if (value) {
    if (value->size() >= UINT32_MAX) throw schema::FormLinkFieldError("Start Scene phase name is too large");
    if (value->find('\0') != std::string_view::npos) throw schema::FormLinkFieldError("Start Scene phase name contains NUL");
    data.emplace();
    for (const auto c : *value) data->push_back(std::byte{static_cast<std::uint8_t>(c)});
    data->push_back(std::byte{0});
  }
  return edit_phase(plugin, scene, action, index, tag("SSPN"), data);
}

FormLinkFieldMutationStatus insert_scene_action_start_scene(Plugin& plugin, const FormKey& scene, std::size_t action,
                                                             std::size_t index, const FormKey& target) {
  return edit_scene_start(plugin, scene, action, index, &target, Edit::insert);
}
FormLinkFieldMutationStatus set_scene_action_start_scene(Plugin& plugin, const FormKey& scene, std::size_t action,
                                                          std::size_t index, const FormKey& target) {
  return edit_scene_start(plugin, scene, action, index, &target, Edit::set);
}
FormLinkFieldMutationStatus remove_scene_action_start_scene(Plugin& plugin, const FormKey& scene, std::size_t action,
                                                             std::size_t index) {
  return edit_scene_start(plugin, scene, action, index, nullptr, Edit::remove);
}

}

namespace fo4 {

std::optional<std::vector<FormKey>> read_scene_action_packages(const Plugin& plugin, const FormKey& scene,
                                                               std::size_t action) {
  const auto* record = find_record(plugin, scene);
  if (!record || record->header.signature != Signature::from_string("SCEN")) return std::nullopt;
  require_decodable(*record);
  const auto layout = detail::checked_scene_layout(*record);
  if (action >= layout.actions.size()) return std::nullopt;
  const auto& group = layout.actions[action];
  const auto& type = record->subrecords[group.open].data;
  if (type.size() != 2 || type[0] != std::byte{1} || type[1] != std::byte{0}) return std::nullopt;
  std::vector<FormKey> packages;
  bool ended = false;
  for (auto i = group.header_end; i < group.close; ++i) {
    const auto& sub = record->subrecords[i];
    if (sub.signature != Signature::from_string("PNAM")) {
      if (!packages.empty()) ended = true;
      continue;
    }
    if (ended || sub.data.size() != 4) throw schema::FormLinkFieldError("SCEN action package list is malformed");
    std::uint32_t raw = 0;
    for (unsigned j = 0; j < 4; ++j) raw |= std::to_integer<std::uint32_t>(sub.data[j]) << (j * 8);
    if (raw == 0) throw schema::FormLinkFieldError("SCEN action package link is null");
    packages.push_back(resolve_plugin_form_id(RawFormId{raw}, plugin_form_id_context(plugin)));
  }
  return packages;
}

}

namespace fo4 {
namespace {

using fo4::binary::raw::read_i32;
using fo4::binary::raw::read_u16;
using fo4::binary::raw::read_u32;

bool ends_response(Signature signature) {
  return signature == sig_trda || signature == sig_ctda || signature == sig_rnam;
}

}

std::vector<InfoResponse> read_info_responses(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<InfoResponse> responses;
  for (std::size_t at = 0; at < subs.size(); ++at) {
    if (subs[at].signature != sig_trda) continue;
    InfoResponse response;
    response.trda = at;
    const auto data = std::span<const std::byte>{subs[at].data};
    response.malformed = data.size() != k_info_response_size;

    if (data.size() >= 5) response.number = std::to_integer<std::uint8_t>(data[4]);
    std::size_t end = at + 1;
    while (end < subs.size() && !ends_response(subs[end].signature)) ++end;
    response.first = at + 1;
    response.last = end;
    if (data.size() == k_info_response_size) {
      response.emotion = read_u32(data, 0);
      response.sound = read_u32(data, 5);
      response.unknown = std::to_integer<std::uint8_t>(data[9]);
      response.interrupt_percent = read_u16(data, 10);
      response.camera_target_alias = read_i32(data, 12);
      response.camera_location_alias = read_i32(data, 16);
    }
    responses.push_back(response);

    at = end - 1;
  }
  return responses;
}

const Subrecord* info_response_subrecord(const Record& record, const InfoResponse& response,
                                         Signature signature) {
  const auto& subs = record.subrecords;
  for (std::size_t at = response.first; at < response.last && at < subs.size(); ++at) {
    if (subs[at].signature == signature) return &subs[at];
  }
  return nullptr;
}

}
