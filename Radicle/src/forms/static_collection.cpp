#include "fo4/forms/settlement_blueprint.hpp"
#include "form_io.hpp"

#include "fo4/plugin_core/record_edit.hpp"

#include <cmath>
#include <iterator>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::string_view k_static_part_targets[] = {
    "ACTI", "ALCH", "AMMO", "BOOK", "CONT", "DOOR", "FLOR",
    "FURN", "MISC", "MSTT", "STAT", "TERM", "WEAP"};

Subrecord placements_subrecord(std::span<const StaticPlacementView> placements) {
  std::vector<std::byte> data(placements.size() * fo4::k_static_placement_size);
  for (std::size_t i = 0; i < placements.size(); ++i) {
    const auto& p = placements[i];
    const float f[] = {p.x, p.y, p.z, p.rx, p.ry, p.rz, p.scale};
    for (std::size_t j = 0; j < 7; ++j) {
      fio::write_le(data, i * fo4::k_static_placement_size + j * 4, f[j]);
    }
  }
  return make_subrecord(sig_data, std::move(data));
}

Subrecord onam_subrecord(const FormKey& static_record, const PluginFormIdContext& ctx) {
  RawFormId raw;
  try {
    raw = encode_plugin_form_id(static_record, ctx);
  }
  catch (const FormIdError& e) {
    throw StaticCollectionError("cannot encode static collection part FormKey: " + std::string(e.what()));
  }
  if (raw.value() == 0) {
    throw StaticCollectionError("static collection part cannot encode to a null form ID");
  }
  return make_subrecord(sig_onam, fio::le_bytes(raw.value()));
}

void require_part_signature(std::string_view target_type, const FormKey& static_record) {
  if (std::none_of(std::begin(k_static_part_targets), std::end(k_static_part_targets),
                   [&](std::string_view n) { return n == target_type; })) {
    throw StaticCollectionError(static_record.to_string() + " is " + std::string(target_type) + ", which SCOL parts cannot reference");
  }
}

void validate_part_target(const Plugin& plugin, const FormKey& static_record, const StaticPartTargetResolver& resolve) {
  if (static_record.owner() != plugin.key) {
    if (!resolve) {
      return;
    }
    const auto* t = resolve(static_record);
    if (!t) {
      throw StaticCollectionError("static collection part does not resolve in the loaded environment: " + static_record.to_string());
    }
    require_part_signature(t->header.signature.to_string(), static_record);
    return;
  }
  const auto* t = find_record(plugin, static_record);
  if (!t) {
    throw StaticCollectionError("static collection part does not resolve to a record in this plugin: " + static_record.to_string());
  }
  require_part_signature(t->header.signature.to_string(), static_record);
}

struct PartSlot { std::size_t onam; bool has_data; };

std::vector<PartSlot> part_slots(const Record& record) {
  std::vector<PartSlot> slots;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    const auto s = record.subrecords[i].signature;
    if (s == sig_onam) {
      slots.push_back({i, i + 1 < record.subrecords.size() && record.subrecords[i + 1].signature == sig_data});
    } else if (s == sig_data && (slots.empty() || slots.back().onam + 1 != i)) {
      throw StaticCollectionError("SCOL DATA must follow the ONAM of its part");
    }
  }
  return slots;
}

void require_placements(std::span<const StaticPlacementView> placements) {
  if (placements.empty()) {
    throw StaticCollectionError("static collection part needs at least one placement");
  }
  for (std::size_t i = 0; i < placements.size(); ++i) {
    const auto& p = placements[i];
    for (const float v : {p.x, p.y, p.z, p.rx, p.ry, p.rz, p.scale}) {
      if (!std::isfinite(v)) {
        throw StaticCollectionError("static collection placement " + std::to_string(i) + " has a non-finite position, rotation or scale");
      }
    }
  }
}

Record* editable_scol(Plugin& plugin, const FormKey& scol) {
  assign_record_form_keys(plugin);
  Record* r = nullptr;
  try {
    r = fo4::detail::find_mutable_record(plugin, scol);
  } catch (const std::invalid_argument& e) {
    throw StaticCollectionError(e.what());
  }
  if (!r) {
    return nullptr;
  }
  if (r->header.signature != sig_scol) {
    throw StaticCollectionError("static collection edit requires a SCOL record");
  }
  if (r->undecodable) {
    throw StaticCollectionError("static collection edit requires a decodable SCOL record; the stored payload is undecodable");
  }
  return r;
}

}  // namespace

bool add_static_collection_part(Plugin& plugin, const FormKey& scol, const FormKey& static_record,
                                std::span<const StaticPlacementView> placements, const StaticPartTargetResolver& resolve) {
  auto* r = editable_scol(plugin, scol);
  if (!r) {
    return false;
  }
  require_placements(placements);
  validate_part_target(plugin, static_record, resolve);
  part_slots(*r);
  r->subrecords.push_back(onam_subrecord(static_record, plugin_form_id_context(plugin)));
  r->subrecords.push_back(placements_subrecord(placements));
  fo4::detail::mark_record_modified(plugin, *r);
  return true;
}

bool remove_static_collection_part(Plugin& plugin, const FormKey& scol, std::size_t part_index) {
  auto* r = editable_scol(plugin, scol);
  if (!r) {
    return false;
  }
  const auto slots = part_slots(*r);
  if (part_index >= slots.size()) {
    throw StaticCollectionError("static collection part index is out of range");
  }
  if (slots.size() == 1) {
    throw StaticCollectionError("static collection must keep at least one part, Parts is required");
  }
  const auto first = r->subrecords.begin() + static_cast<std::ptrdiff_t>(slots[part_index].onam);
  r->subrecords.erase(first, first + (slots[part_index].has_data ? 2 : 1));
  fo4::detail::mark_record_modified(plugin, *r);
  return true;
}

bool set_static_collection_part_placements(Plugin& plugin, const FormKey& scol, std::size_t part_index,
                                           std::span<const StaticPlacementView> placements) {
  auto* r = editable_scol(plugin, scol);
  if (!r) {
    return false;
  }
  const auto slots = part_slots(*r);
  if (part_index >= slots.size()) {
    throw StaticCollectionError("static collection part index is out of range");
  }
  require_placements(placements);
  const auto it = r->subrecords.begin() + static_cast<std::ptrdiff_t>(slots[part_index].onam + 1);
  if (slots[part_index].has_data) {
    *it = placements_subrecord(placements);
  }
  else {
    r->subrecords.insert(it, placements_subrecord(placements));
  }
  fo4::detail::mark_record_modified(plugin, *r);
  return true;
}

}  // namespace fo4::forms
