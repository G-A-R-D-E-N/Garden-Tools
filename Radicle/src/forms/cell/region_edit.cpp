#include "fo4/forms/cell_edit.hpp"

#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/core/signature.hpp"
#include "../placed_reference_copy_internal.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::initializer_list<const char*> k_head_order = {"EDID", "RCLR", "WNAM"};
constexpr std::size_t k_npos = static_cast<std::size_t>(-1);

struct Refusal {
  RegionEditStatus status;
};

std::optional<std::size_t> rank_of(Signature field) {
  std::size_t rank = 0;
  for (const auto* text : k_head_order) {
    if (field == Signature::from_string(text)) return rank;
    ++rank;
  }
  return std::nullopt;
}

Subrecord* unique_subrecord(Record& record, Signature field) {
  return fo4::unique_subrecord(record, field, [&] { throw Refusal{RegionEditStatus::malformed}; });
}

Subrecord* insertion_point(Record& record, Signature field) {
  const auto target = rank_of(field);
  Subrecord* at = record.subrecords.begin();
  if (!target) return record.subrecords.end();
  for (auto* sub = record.subrecords.begin(); sub != record.subrecords.end(); ++sub) {
    const auto rank = rank_of(sub->signature);
    if (rank && *rank < *target) at = sub + 1;
  }
  return at;
}

void put(Record& record, Signature field, std::vector<std::byte> data) {
  if (auto* existing = unique_subrecord(record, field)) {
    existing->data = std::move(data);
    return;
  }
  Subrecord sub;
  sub.signature = field;
  sub.data = std::move(data);
  record.subrecords.insert(insertion_point(record, field), std::move(sub));
}

class Bytes {
public:
  void u8(std::uint8_t value) { data_.push_back(std::byte{value}); }
  void u16(std::uint16_t value) { append(&value, sizeof(value)); }
  void u32(std::uint32_t value) { append(&value, sizeof(value)); }
  void f32(float value) { append(&value, sizeof(value)); }
  void zeros(std::size_t count) { data_.insert(data_.end(), count, std::byte{0}); }
  std::vector<std::byte> take() { return std::move(data_); }

private:
  void append(const void* source, std::size_t size) {
    const auto old = data_.size();
    data_.resize(old + size);
    std::memcpy(data_.data() + old, source, size);
  }
  std::vector<std::byte> data_;
};

float require_finite(float value) {
  if (!std::isfinite(value)) throw Refusal{RegionEditStatus::invalid_value};
  return value;
}

bool is_null(const FormKey& key) {
  return key.owner().empty() && key.local().value() == 0;
}

std::uint32_t link_raw(const Plugin& plugin,
                       const fo4::env::Environment& env,
                       const FormKey& key,
                       std::initializer_list<Signature> allowed) {
  if (key.owner().empty()) throw Refusal{RegionEditStatus::target_missing};
  const auto& owner = key.owner();
  const bool known = owner == plugin.key ||
                     std::any_of(plugin.header.masters.begin(), plugin.header.masters.end(),
                                 [&](const auto& master) { return master.key == owner; });
  if (!known) throw Refusal{RegionEditStatus::target_not_master};
  const Record* target = find_record(plugin, key);
  if (target == nullptr) {
    const auto* winner = env.winner(key);
    if (winner == nullptr) throw Refusal{RegionEditStatus::target_missing};
    target = winner->record;
  }
  if (std::find(allowed.begin(), allowed.end(), target->header.signature) == allowed.end()) {
    throw Refusal{RegionEditStatus::target_type_not_allowed};
  }
  return encode_plugin_form_id(key, plugin_form_id_context(plugin)).value();
}

std::uint32_t optional_link_raw(const Plugin& plugin,
                                const fo4::env::Environment& env,
                                const std::optional<FormKey>& key,
                                std::initializer_list<Signature> allowed) {
  if (!key || is_null(*key)) return 0;
  return link_raw(plugin, env, *key, allowed);
}

Subrecord subrecord_of(const char* field, std::vector<std::byte> data) {
  return make_subrecord(Signature::from_string(field), std::move(data));
}

void store_head(Record& record, const Plugin& plugin, const fo4::env::Environment& env,
                const RegionEdit& edit) {
  if (edit.map_color) {
    auto* existing = unique_subrecord(record, sig("RCLR"));
    std::vector<std::byte> data(4, std::byte{0});
    if (existing != nullptr) {
      if (existing->data.size() != data.size()) throw Refusal{RegionEditStatus::malformed};
      data = existing->data;
    }
    data[0] = std::byte{edit.map_color->red};
    data[1] = std::byte{edit.map_color->green};
    data[2] = std::byte{edit.map_color->blue};
    put(record, sig("RCLR"), std::move(data));
  }
  if (edit.worldspace) {
    if (is_null(*edit.worldspace)) throw Refusal{RegionEditStatus::target_missing};
    Bytes link;
    link.u32(link_raw(plugin, env, *edit.worldspace, {sig("WRLD")}));
    put(record, sig("WNAM"), link.take());
  }
}

struct Blocks {
  std::size_t head_end{0};
  std::size_t area_begin{0};
  std::size_t area_end{0};
};

Blocks split_blocks(const Record& record) {
  const auto size = record.subrecords.size();
  std::size_t first_area = k_npos;
  std::size_t first_entry = k_npos;
  for (std::size_t index = 0; index < size; ++index) {
    const auto signature = record.subrecords[index].signature;
    if (signature == sig("RPLI")) {
      if (first_entry != k_npos) throw Refusal{RegionEditStatus::malformed};
      if (first_area == k_npos) first_area = index;
    } else if (signature == sig("RDAT") && first_entry == k_npos) {
      first_entry = index;
    }
  }
  const auto entry_begin = first_entry == k_npos ? size : first_entry;
  if (first_area == k_npos) return {entry_begin, entry_begin, entry_begin};
  return {first_area, first_area, entry_begin};
}

std::vector<Subrecord> encode_areas(const std::vector<fo4::env::RegionArea>& areas) {
  std::vector<Subrecord> out;
  for (const auto& area : areas) {
    if (area.points.size() < 3) throw Refusal{RegionEditStatus::invalid_value};
    Bytes edge;
    edge.u32(area.edge_falloff);
    out.push_back(subrecord_of("RPLI", edge.take()));
    Bytes points;
    for (const auto& point : area.points) {
      points.f32(require_finite(point.x));
      points.f32(require_finite(point.y));
    }
    out.push_back(subrecord_of("RPLD", points.take()));
    if (area.unknown_anam) {
      Bytes anam;
      anam.f32(*area.unknown_anam);
      out.push_back(subrecord_of("ANAM", anam.take()));
    }
  }
  return out;
}

bool modelled(Signature field) {
  for (const char* text : {"RDAT", "RDMO", "RDSA", "RDMP", "RDOT", "RDGS", "RDWT", "RLDM", "ANAM"}) {
    if (field == Signature::from_string(text)) return true;
  }
  return false;
}

std::vector<std::vector<Subrecord>> carried_by_entry(const Record& record, std::size_t entry_begin) {
  std::vector<std::vector<Subrecord>> groups;
  for (std::size_t index = entry_begin; index < record.subrecords.size(); ++index) {
    const auto& sub = record.subrecords[index];
    if (sub.signature == sig("RDAT")) {
      groups.emplace_back();
    } else if (!modelled(sub.signature) && !groups.empty()) {
      groups.back().push_back(sub);
    }
  }
  return groups;
}

bool type_allows(std::uint32_t type, const RegionEditEntry& entry) {
  if (type < 2 || type > 7) return false;
  if (!entry.objects.empty() && type != 2) return false;
  if (!entry.weathers.empty() && type != 3) return false;
  if ((entry.map_name || entry.map_name_id) && type != 4) return false;
  if (!entry.grasses.empty() && type != 6) return false;
  if ((entry.music || !entry.sounds.empty()) && type != 7) return false;
  return true;
}

std::vector<std::byte> encode_objects(const Plugin& plugin, const fo4::env::Environment& env,
                                      const std::vector<fo4::env::RegionObject>& objects) {
  Bytes out;
  for (std::size_t index = 0; index < objects.size(); ++index) {
    const auto& object = objects[index];
    const auto parent = static_cast<std::size_t>(object.parent_index);
    if (parent != 0xFFFF && (parent >= index || parent > 0x7FFF)) throw Refusal{RegionEditStatus::invalid_value};
    out.u32(link_raw(plugin, env, object.object,
                     {sig("TREE"), sig("FLOR"), sig("STAT"), sig("LTEX"), sig("MSTT"), sig("SCOL")}));
    out.u16(object.parent_index);
    out.zeros(2);
    out.f32(require_finite(object.density));
    out.u8(object.clustering);
    out.u8(object.min_slope);
    out.u8(object.max_slope);
    out.u8(object.flags);
    out.u16(object.radius_with_parent);
    out.u16(object.radius);
    out.f32(require_finite(object.min_height));
    out.f32(require_finite(object.max_height));
    out.f32(require_finite(object.sink));
    out.f32(require_finite(object.sink_variance));
    out.f32(require_finite(object.size_variance));
    for (const auto angle : object.angle_variance) out.u16(angle);
    out.zeros(6);
  }
  return out.take();
}

void append_entry(std::vector<Subrecord>& out, const Plugin& plugin, const fo4::env::Environment& env,
                  const RegionEditEntry& entry, const std::vector<Subrecord>* carried) {
  if (!type_allows(entry.type, entry)) throw Refusal{RegionEditStatus::invalid_value};
  Bytes header;
  header.u32(entry.type);
  header.u8(entry.override_value);
  header.u8(entry.priority);
  header.zeros(2);
  out.push_back(subrecord_of("RDAT", header.take()));
  if (carried != nullptr) out.insert(out.end(), carried->begin(), carried->end());

  if (entry.music) {
    Bytes music;
    music.u32(optional_link_raw(plugin, env, entry.music, {sig("MUSC")}));
    out.push_back(subrecord_of("RDMO", music.take()));
  }
  if (!entry.sounds.empty()) {
    Bytes sounds;
    for (const auto& sound : entry.sounds) {
      sounds.u32(optional_link_raw(plugin, env, sound.sound, {sig("SNDR"), sig("SOUN")}));
      sounds.u32(sound.flags);
      sounds.f32(require_finite(sound.chance));
    }
    out.push_back(subrecord_of("RDSA", sounds.take()));
  }
  const bool localized = plugin.header.tes4_flags.is_localized();
  if (entry.map_name && !(localized && entry.map_name->empty())) {
    if (localized || entry.map_name->find('\0') != std::string::npos) {
      throw Refusal{RegionEditStatus::invalid_value};
    }
    std::vector<std::byte> text(entry.map_name->size() + 1, std::byte{0});
    std::memcpy(text.data(), entry.map_name->data(), entry.map_name->size());
    out.push_back(subrecord_of("RDMP", std::move(text)));
  } else if (entry.map_name_id) {
    if (!localized) throw Refusal{RegionEditStatus::map_name_unresolved};
    Bytes id;
    id.u32(*entry.map_name_id);
    out.push_back(subrecord_of("RDMP", id.take()));
  }
  if (!entry.objects.empty()) out.push_back(subrecord_of("RDOT", encode_objects(plugin, env, entry.objects)));
  if (!entry.grasses.empty()) {
    Bytes grasses;
    for (const auto& grass : entry.grasses) {
      grasses.u32(link_raw(plugin, env, grass, {sig("GRAS")}));
      grasses.zeros(4);
    }
    out.push_back(subrecord_of("RDGS", grasses.take()));
  }
  if (!entry.weathers.empty()) {
    Bytes weathers;
    for (const auto& weather : entry.weathers) {
      weathers.u32(link_raw(plugin, env, weather.weather, {sig("WTHR")}));
      weathers.u32(weather.chance);
      weathers.u32(optional_link_raw(plugin, env, weather.global, {sig("GLOB")}));
    }
    out.push_back(subrecord_of("RDWT", weathers.take()));
  }
  if (entry.lod_multiplier) {
    Bytes lod;
    lod.f32(require_finite(*entry.lod_multiplier));
    out.push_back(subrecord_of("RLDM", lod.take()));
  }
  if (entry.occlusion_accuracy_dist) {
    Bytes occlusion;
    occlusion.f32(require_finite(*entry.occlusion_accuracy_dist));
    out.push_back(subrecord_of("ANAM", occlusion.take()));
  }
}

std::vector<Subrecord> encode_entries(const Plugin& plugin, const fo4::env::Environment& env,
                                      const std::vector<RegionEditEntry>& entries,
                                      const std::vector<std::vector<Subrecord>>& carried) {
  std::vector<Subrecord> out;
  for (const auto& entry : entries) {
    const std::vector<Subrecord>* extra = nullptr;
    if (entry.source) {
      if (*entry.source >= carried.size()) throw Refusal{RegionEditStatus::invalid_value};
      extra = &carried[*entry.source];
    }
    append_entry(out, plugin, env, entry, extra);
  }
  return out;
}

void apply_edit(Record& record, const Plugin& plugin, const fo4::env::Environment& env,
                const RegionEdit& edit) {
  store_head(record, plugin, env, edit);
  if (!edit.areas && !edit.entries) return;

  const auto blocks = split_blocks(record);
  auto& list = static_cast<std::vector<Subrecord>&>(record.subrecords);
  const auto entry_begin = blocks.area_end;
  const auto carried = carried_by_entry(record, entry_begin);

  std::vector<Subrecord> rebuilt(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(blocks.head_end));
  if (edit.areas) {
    auto areas = encode_areas(*edit.areas);
    rebuilt.insert(rebuilt.end(), std::make_move_iterator(areas.begin()), std::make_move_iterator(areas.end()));
  } else {
    rebuilt.insert(rebuilt.end(), list.begin() + static_cast<std::ptrdiff_t>(blocks.area_begin),
                   list.begin() + static_cast<std::ptrdiff_t>(blocks.area_end));
  }
  if (edit.entries) {
    auto entries = encode_entries(plugin, env, *edit.entries, carried);
    rebuilt.insert(rebuilt.end(), std::make_move_iterator(entries.begin()), std::make_move_iterator(entries.end()));
  } else {
    rebuilt.insert(rebuilt.end(), list.begin() + static_cast<std::ptrdiff_t>(entry_begin), list.end());
  }
  list = std::move(rebuilt);
}

std::set<PluginKey> required_owners(const Plugin& source, const Record& source_region) {
  std::set<PluginKey> owners;
  if (!source.key.filename().empty()) owners.insert(source.key);
  if (!source_region.form_key.owner().empty()) owners.insert(source_region.form_key.owner());
  detail::collect_record_link_owners(source, source_region, owners);
  return owners;
}

bool has_map_name(const Record& region) {
  return std::any_of(region.subrecords.begin(), region.subrecords.end(),
                     [](const Subrecord& sub) { return sub.signature == sig("RDMP"); });
}

RegionEditStatus copy_region_into_patch(Plugin& next,
                                        const Plugin& source,
                                        const FormKey& region,
                                        const Record& source_region) {
  const auto source_context = plugin_form_id_context(source);
  const auto located = detail::locate_record(source, region);
  if (located.record == nullptr) return RegionEditStatus::region_missing;

  detail::add_missing_masters(next, source, required_owners(source, source_region));
  const auto destination_context = plugin_form_id_context(next);
  auto* parent = detail::ensure_group_path(next, located.path, source_context, destination_context);
  parent->children.emplace_back(detail::copy_record_for_destination(
      source_region, region, source, next));
  next.original_range.clear();
  next.original_structure_fingerprint = 0;
  return RegionEditStatus::edited;
}


void collect_links(const RegionEdit& edit, std::vector<FormKey>& keys) {
  if (edit.worldspace) keys.push_back(*edit.worldspace);
  if (!edit.entries) return;
  for (const auto& entry : *edit.entries) {
    if (entry.music) keys.push_back(*entry.music);
    for (const auto& object : entry.objects) keys.push_back(object.object);
    for (const auto& grass : entry.grasses) keys.push_back(grass);
    for (const auto& weather : entry.weathers) {
      keys.push_back(weather.weather);
      if (weather.global) keys.push_back(*weather.global);
    }
    for (const auto& sound : entry.sounds) keys.push_back(sound.sound);
  }
}

void ensure_masters(Plugin& next, const fo4::env::Environment& env, const RegionEdit& edit) {
  std::vector<FormKey> keys;
  collect_links(edit, keys);
  for (const auto& key : keys) {
    if (key.owner().empty() || is_null(key)) continue;
    const auto* winner = env.winner(key);
    if (winner == nullptr) continue;
    detail::add_missing_masters(next, env.plugin(winner->plugin), {key.owner()});
  }
}

}

RegionEditResult edit_region(Plugin& patch,
                             const fo4::env::Environment& env,
                             const FormKey& region,
                             const RegionEdit& edit) {
  auto next = patch;
  assign_record_form_keys(next);
  std::string copied_from;
  if (find_record(next, region) == nullptr) {
    const auto* winner = env.winner(region);
    if (winner == nullptr) return {RegionEditStatus::region_missing, {}};
    if (winner->record->header.flags.is_deleted()) return {RegionEditStatus::region_deleted, {}};
    if (winner->record->header.signature != sig_regn) return {RegionEditStatus::not_a_region, {}};
    if (!edit.entries && !next.header.tes4_flags.is_localized() &&
        env.plugin(winner->plugin).header.tes4_flags.is_localized() && has_map_name(*winner->record)) {
      return {RegionEditStatus::map_name_unresolved, {}};
    }
    const auto status = copy_region_into_patch(next, env.plugin(winner->plugin), region, *winner->record);
    if (status != RegionEditStatus::edited) return {status, {}};
    copied_from = std::string(env.plugin(winner->plugin).key.filename());
  }

  try {
    ensure_masters(next, env, edit);
  } catch (const std::exception&) {
    return {RegionEditStatus::malformed, {}};
  }
  assign_record_form_keys(next);

  Record* record = nullptr;
  try {
    record = fo4::detail::locate_mutable_record(next, region);
  } catch (const std::exception&) {
    return {RegionEditStatus::malformed, {}};
  }
  if (record == nullptr || record->header.signature != sig_regn) {
    return {RegionEditStatus::not_a_region, {}};
  }
  if (record->header.flags.is_deleted()) return {RegionEditStatus::region_deleted, {}};
  try {
    apply_edit(*record, next, env, edit);
  } catch (const Refusal& refusal) {
    return {refusal.status, {}};
  } catch (const FormIdError&) {
    return {RegionEditStatus::invalid_value, {}};
  } catch (const std::exception&) {
    return {RegionEditStatus::malformed, {}};
  }
  fo4::detail::mark_record_modified(next, *record);
  patch = std::move(next);
  return {RegionEditStatus::edited, std::move(copied_from)};
}

}  // namespace fo4::forms
