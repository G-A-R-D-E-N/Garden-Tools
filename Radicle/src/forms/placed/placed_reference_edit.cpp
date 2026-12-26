#include "fo4/forms/placed_reference.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/placed_reference_authoring.hpp"
#include "fo4/forms/placed_reference_batch.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <variant>

namespace fo4::forms {
namespace {

constexpr std::initializer_list<const char*> k_refr_order = {
    "EDID", "VMAD", "NAME", "XMBO", "XPRM", "XPOD", "XPTL", "XORD", "XOCP", "XRMR", "LNAM", "INAM", "XLRM",
    "XMBP", "XRDS", "XEMI", "XLIG", "XLTW", "XPWR", "XALP", "XTEL", "XTNM", "XMBR", "XWCN", "XWCU", "XASP",
    "XATP", "XAMC", "XLKT", "XLYR", "XMSP", "XRFG", "XRDO", "XBSD", "XPDD", "XSPC", "XAPD", "XAPR", "XLIB",
    "XLCM", "XLCN", "XTRI", "XLOC", "XEZN", "XNDP", "XLRL", "XLRT", "XIS2", "XOWN", "XRNK", "XCNT", "XHLT",
    "XESP", "XLKR", "XPRD", "XPPA", "XACT", "XHTW", "XFVC", "ONAM", "XMRK", "FNAM", "TNAM", "XATR", "XPLK", "XWPG",
    "XWPN", "XCVL", "XCVR", "XCZR", "XCZC", "XCZA", "XSCL", "XLOD", "DATA", "MNAM"};
constexpr std::initializer_list<const char*> k_achr_order = {
    "EDID", "VMAD", "NAME", "XACT", "XEZN", "XLOC", "XLTW", "XPWR", "XPRD", "XPPA", "INAM", "TNAM", "XLCM", "XCNT",
    "XRDS", "XHLT", "XLKR", "XAPD", "XAPR", "XATP", "XLKT", "XRFG", "XLYR", "XMSP", "XATR", "XLCN", "XLRL",
    "XLRT", "XWCN", "XWCU", "XIS2", "XPLK", "XHTW", "XFVC", "XESP", "XOWN", "XRNK", "XEMI", "XMBR", "XIBS",
    "XSCL", "ONAM", "DATA", "MNAM"};
constexpr std::initializer_list<const char*> k_projectile_order = {
    "EDID", "VMAD", "NAME", "XEZN", "XHTW", "XFVC", "XPWR", "XLKR", "XAPD", "XAPR", "XASP", "XATP", "XAMC",
    "XLKT", "XLYR", "XMSP", "XRFG", "XCVR", "XESP", "XOWN", "XRNK", "XRGD", "XHLT", "XEMI", "XMBR", "XIS2",
    "XLRT", "XLRL", "XSCL", "XLOD", "DATA", "MNAM"};

std::optional<std::size_t> field_rank(Signature record, Signature field) {
  const auto& order = record == sig("REFR") ? k_refr_order : record == sig("ACHR") ? k_achr_order : k_projectile_order;
  std::size_t rank = 0;
  for (const auto* text : order) {
    if (field == Signature::from_string(text)) return rank;
    ++rank;
  }
  return std::nullopt;
}

Subrecord* insertion_point(Record& record, Signature field) {
  const auto target = field_rank(record.header.signature, field);
  if (!target) throw PlacedReferenceError("no xEdit field position for " + field.to_string());
  return std::find_if(record.subrecords.begin(), record.subrecords.end(), [&](const Subrecord& sub) {
    const auto rank = field_rank(record.header.signature, sub.signature);
    return rank && *rank > *target;
  });
}

void write_u32(std::vector<std::byte>& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) data[offset + i] = std::byte{static_cast<std::uint8_t>(value >> (8 * i))};
}

void write_f32(std::vector<std::byte>& data, std::size_t offset, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  write_u32(data, offset, bits);
}

void require_finite(std::initializer_list<float> values) {
  for (const auto value : values) {
    if (!std::isfinite(value)) throw PlacedReferenceError("placed-reference values must be finite");
  }
}

std::size_t count_of(const Record& record, Signature field) {
  return static_cast<std::size_t>(std::count_if(record.subrecords.begin(), record.subrecords.end(),
                                                 [&](const Subrecord& sub) { return sub.signature == field; }));
}

Subrecord* single(Record& record, Signature field) {
  if (count_of(record, field) > 1) throw PlacedReferenceError("placed reference has duplicate " + field.to_string());
  const auto it = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                               [&](const Subrecord& sub) { return sub.signature == field; });
  return it == record.subrecords.end() ? nullptr : &*it;
}

Subrecord& put(Record& record, Signature field, std::vector<std::byte> data) {
  if (auto* existing = single(record, field)) {
    existing->data = std::move(data);
    return *existing;
  }
  Subrecord sub;
  sub.signature = field;
  sub.data = std::move(data);
  return *record.subrecords.insert(insertion_point(record, field), std::move(sub));
}

std::uint32_t encode(const Plugin& plugin, const std::optional<FormKey>& key) {
  if (!key || (key->owner().empty() && key->local().value() == 0)) return 0;
  const auto& owner = key->owner();
  if (owner.empty()) throw PlacedReferenceError("form key " + key->to_string() + " has no plugin name");
  const auto context = plugin_form_id_context(plugin);
  const bool known = owner == plugin.key ||
                     std::any_of(plugin.header.masters.begin(), plugin.header.masters.end(),
                                 [&](const MasterReference& master) { return master.key == owner; }) ||
                     resolve_plugin_link(RawFormId{key->local().value()}, context) == *key;
  if (!known) {
    throw PlacedReferenceError(std::string(owner.filename()) + " is not a master of " +
                               std::string(plugin.key.filename()));
  }
  const auto raw = encode_plugin_form_id(*key, context);
  if (resolve_plugin_link(raw, context) != *key) {
    throw PlacedReferenceError("form key " + key->to_string() + " does not fit its plugin's form ID range");
  }
  return raw.value();
}

std::vector<std::byte> u32_bytes(std::uint32_t value) {
  std::vector<std::byte> out(4);
  write_u32(out, 0, value);
  return out;
}

void invalidate(Record& record) {
  record.original_range.clear();
  record.header.data_size = 0;
  record.uncompressed_size = 0;
}

template <class Edit>
std::optional<bool> edit_placed(Plugin& plugin, const FormKey& reference, Edit&& edit) {
  auto next = plugin;
  assign_record_form_keys(next);
  Record* target = nullptr;
  visit_records(next, [&](Record& record) {
    if (target == nullptr && record.header.signature != sig_tes4 && record.form_key == reference) target = &record;
  });
  if (target == nullptr) return std::nullopt;
  if (!is_placed_reference_signature(target->header.signature)) {
    throw PlacedReferenceError("expected a placed-reference record");
  }
  require_decodable(*target);
  if (!edit(next, *target)) return false;
  invalidate(*target);
  next.original_range.clear();
  plugin = std::move(next);
  return true;
}

bool simple(Plugin& plugin, const FormKey& reference, auto&& edit) {
  return edit_placed(plugin, reference, [&](Plugin& next, Record& record) {
           edit(next, record);
           return true;
         }).has_value();
}

PresentFieldEdit present(Plugin& plugin, const FormKey& reference, auto&& edit) {
  const auto result = edit_placed(plugin, reference, edit);
  if (!result) return PresentFieldEdit::record_missing;
  return *result ? PresentFieldEdit::updated : PresentFieldEdit::field_absent;
}

}

bool set_placed_reference_scale(Plugin& plugin, const FormKey& reference, std::optional<float> scale) {
  if (scale) require_finite({*scale});
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    if (const auto* existing = single(record, sig("XSCL")); existing != nullptr && existing->data.size() != 4) {
      throw PlacedReferenceError("XSCL must be exactly 4 bytes");
    }
    if (!scale) {
      erase_subrecords(record, sig("XSCL"));
      return;
    }
    std::vector<std::byte> data(4);
    write_f32(data, 0, *scale);
    put(record, sig("XSCL"), std::move(data));
  });
}

bool set_placed_reference_editor_id(Plugin& plugin, const FormKey& reference, std::string_view editor_id) {
  if (editor_id.find('\0') != std::string_view::npos) throw PlacedReferenceError("EditorID must not contain NUL");
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    single(record, sig("EDID"));
    if (editor_id.empty()) {
      erase_subrecords(record, sig("EDID"));
      return;
    }
    std::vector<std::byte> data;
    for (const char ch : editor_id) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    data.push_back(std::byte{0});
    put(record, sig("EDID"), std::move(data));
  });
}

bool set_placed_reference_record_flags(Plugin& plugin, const FormKey& reference, std::uint32_t flags) {
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    constexpr auto kept = RecordFlags::compressed | RecordFlags::persistent | RecordFlags::deleted;
    record.header.flags = RecordFlags{(flags & ~kept) | (record.header.flags.value() & kept)};
  });
}

bool set_placed_reference_comments(Plugin& plugin,
                                   const FormKey& reference,
                                   std::optional<std::string_view> comments) {
  if (comments && comments->find('\0') != std::string_view::npos) {
    throw PlacedReferenceError("comments must not contain NUL");
  }
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    single(record, sig("MNAM"));
    if (!comments || comments->empty()) {
      erase_subrecords(record, sig("MNAM"));
      return;
    }
    std::vector<std::byte> data;
    for (const char ch : *comments) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    data.push_back(std::byte{0});
    put(record, sig("MNAM"), std::move(data));
  });
}

bool set_placed_reference_location_reference(Plugin& plugin,
                                             const FormKey& reference,
                                             const std::optional<FormKey>& location) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("XLRL"));
    if (!location) {
      erase_subrecords(record, sig("XLRL"));
      return;
    }
    put(record, sig("XLRL"), u32_bytes(encode(next, location)));
  });
}

bool set_placed_reference_layer(Plugin& plugin, const FormKey& reference, const std::optional<FormKey>& layer) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("XLYR"));
    if (!layer) {
      erase_subrecords(record, sig("XLYR"));
      return;
    }
    put(record, sig("XLYR"), u32_bytes(encode(next, layer)));
  });
}

bool set_placed_reference_ownership(Plugin& plugin,
                                    const FormKey& reference,
                                    const std::optional<FormKey>& owner,
                                    bool no_crime,
                                    std::optional<std::int32_t> faction_rank) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    auto* existing = single(record, sig("XOWN"));
    single(record, sig("XRNK"));
    if (!owner) {
      erase_subrecords(record, sig("XOWN"));
      erase_subrecords(record, sig("XRNK"));
      return;
    }
    std::vector<std::byte> data(12, std::byte{0});
    if (existing != nullptr) {
      if (existing->data.size() != 4 && existing->data.size() != 12) {
        throw PlacedReferenceError("XOWN must be 4 or 12 bytes");
      }
      std::copy(existing->data.begin(), existing->data.end(), data.begin());
    }
    write_u32(data, 0, encode(next, owner));
    data[8] = std::byte{static_cast<std::uint8_t>(no_crime ? 1 : 0)};
    put(record, sig("XOWN"), std::move(data));
    if (faction_rank) {
      put(record, sig("XRNK"), u32_bytes(static_cast<std::uint32_t>(*faction_rank)));
    } else {
      erase_subrecords(record, sig("XRNK"));
    }
  });
}

bool set_placed_reference_enable_parent(Plugin& plugin,
                                        const FormKey& reference,
                                        const std::optional<FormKey>& parent,
                                        std::uint8_t flags) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    auto* existing = single(record, sig("XESP"));
    if (!parent) {
      erase_subrecords(record, sig("XESP"));
      return;
    }
    std::vector<std::byte> data(8, std::byte{0});
    if (existing != nullptr) {
      if (existing->data.size() != 4 && existing->data.size() != 8) {
        throw PlacedReferenceError("XESP must be 4 or 8 bytes");
      }
      std::copy(existing->data.begin(), existing->data.end(), data.begin());
    }
    write_u32(data, 0, encode(next, parent));
    data[4] = std::byte{flags};
    put(record, sig("XESP"), std::move(data));
  });
}

bool set_placed_reference_lock(Plugin& plugin, const FormKey& reference, const std::optional<LockDataEdit>& lock) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    auto* existing = single(record, sig("XLOC"));
    if (!lock) {
      erase_subrecords(record, sig("XLOC"));
      return;
    }
    std::vector<std::byte> data(16, std::byte{0});
    if (existing != nullptr) {
      if (existing->data.size() != 16) throw PlacedReferenceError("XLOC must be 16 bytes");
      std::copy(existing->data.begin(), existing->data.end(), data.begin());
    }
    data[0] = std::byte{lock->level};
    write_u32(data, 4, encode(next, lock->key));
    data[8] = std::byte{lock->flags};
    put(record, sig("XLOC"), std::move(data));
  });
}

bool set_placed_reference_linked_references(Plugin& plugin,
                                            const FormKey& reference,
                                            std::span<const LinkedReferenceEdit> links) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    std::vector<Subrecord> fresh;
    for (const auto& link : links) {
      Subrecord sub;
      sub.signature = sig("XLKR");
      sub.data.resize(8);
      write_u32(sub.data, 0, encode(next, link.keyword));
      write_u32(sub.data, 4, encode(next, link.reference));
      fresh.push_back(std::move(sub));
    }
    auto first = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                              [](const Subrecord& sub) { return sub.signature == sig("XLKR"); });
    std::size_t at = static_cast<std::size_t>(first - record.subrecords.begin());
    if (first == record.subrecords.end()) {
      at = static_cast<std::size_t>(insertion_point(record, sig("XLKR")) - record.subrecords.begin());
    }
    erase_subrecords(record, sig("XLKR"));
    record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(at),
                             std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end()));
  });
}

PresentFieldEdit set_placed_reference_teleport(Plugin& plugin,
                                               const FormKey& reference,
                                               const FormKey& door,
                                               const PositionRotation& destination,
                                               std::optional<std::uint32_t> flags,
                                               const std::optional<std::optional<FormKey>>& transition_interior,
                                               bool create_if_absent) {
  require_finite({destination.x, destination.y, destination.z, destination.rx, destination.ry, destination.rz});
  return present(plugin, reference, [&](Plugin& next, Record& record) {
    auto* xtel = single(record, sig("XTEL"));
    if (xtel == nullptr) {
      if (!create_if_absent) return false;
      if (record.header.signature != sig("REFR")) throw PlacedReferenceError("only a REFR can carry teleport data");
      xtel = &put(record, sig("XTEL"), std::vector<std::byte>(32));
    }
    if (xtel->data.size() != 32 && xtel->data.size() != 36) throw PlacedReferenceError("XTEL must be 32 or 36 bytes");
    write_u32(xtel->data, 0, encode(next, door));
    const std::array<float, 6> values{destination.x, destination.y, destination.z,
                                      destination.rx, destination.ry, destination.rz};
    for (std::size_t i = 0; i < values.size(); ++i) write_f32(xtel->data, 4 + i * 4, values[i]);
    if (flags) write_u32(xtel->data, 28, *flags);
    if (transition_interior) {
      const auto raw = encode(next, *transition_interior);
      if (xtel->data.size() == 32 && raw != 0) xtel->data.resize(36);
      if (xtel->data.size() == 36) write_u32(xtel->data, 32, raw);
    }
    return true;
  });
}

PresentFieldEdit remove_placed_reference_teleport(Plugin& plugin, const FormKey& reference) {
  return present(plugin, reference, [&](Plugin&, Record& record) {
    if (count_of(record, sig("XTEL")) == 0) return false;
    erase_subrecords(record, sig("XTEL"));
    return true;
  });
}

PresentFieldEdit set_placed_reference_primitive(Plugin& plugin,
                                                const FormKey& reference,
                                                const std::array<float, 3>& bounds,
                                                std::uint32_t type) {
  require_finite({bounds[0], bounds[1], bounds[2]});
  return present(plugin, reference, [&](Plugin&, Record& record) {
    auto* xprm = single(record, sig("XPRM"));
    if (xprm == nullptr) return false;
    if (xprm->data.size() != 32) throw PlacedReferenceError("XPRM must be 32 bytes");
    for (std::size_t i = 0; i < 3; ++i) write_f32(xprm->data, i * 4, bounds[i]);
    write_u32(xprm->data, 28, type);
    return true;
  });
}

PresentFieldEdit set_placed_reference_primitive_values(Plugin& plugin,
                                                       const FormKey& reference,
                                                       const std::optional<std::array<float, 3>>& bounds,
                                                       const std::optional<std::array<float, 4>>& color) {
  if (bounds) require_finite({(*bounds)[0], (*bounds)[1], (*bounds)[2]});
  if (color) require_finite({(*color)[0], (*color)[1], (*color)[2], (*color)[3]});
  return present(plugin, reference, [&](Plugin&, Record& record) {
    auto* xprm = single(record, sig("XPRM"));
    if (xprm == nullptr) return false;
    if (xprm->data.size() != 32) throw PlacedReferenceError("XPRM must be 32 bytes");
    if (bounds) {
      for (std::size_t i = 0; i < 3; ++i) write_f32(xprm->data, i * 4, (*bounds)[i]);
    }
    if (color) {
      for (std::size_t i = 0; i < 4; ++i) write_f32(xprm->data, 12 + i * 4, (*color)[i]);
    }
    return true;
  });
}

bool set_placed_reference_open_by_default(Plugin& plugin, const FormKey& reference, bool open) {
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    if (!open) {
      erase_subrecords(record, sig("ONAM"));
      return;
    }
    if (single(record, sig("ONAM")) == nullptr) put(record, sig("ONAM"), {});
  });
}

bool set_placed_reference_ignored_by_sandbox(Plugin& plugin, const FormKey& reference, bool ignored) {
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    if (!ignored) {
      erase_subrecords(record, sig("XIS2"));
      return;
    }
    if (single(record, sig("XIS2")) == nullptr) put(record, sig("XIS2"), {});
  });
}

PresentFieldEdit set_placed_reference_activate_parent_delay(Plugin& plugin,
                                                            const FormKey& reference,
                                                            std::size_t index,
                                                            float delay) {
  require_finite({delay});
  return present(plugin, reference, [&](Plugin&, Record& record) {
    std::size_t seen = 0;
    for (auto& sub : record.subrecords) {
      if (sub.signature != sig("XAPR")) continue;
      if (seen++ != index) continue;
      if (sub.data.size() != 8) throw PlacedReferenceError("XAPR must be 8 bytes");
      write_f32(sub.data, 4, delay);
      return true;
    }
    return false;
  });
}

namespace {

struct FieldSub {
  const char* signature;
  const char* layout;
  std::size_t min_tokens;
  std::size_t size = 0;
  bool repeat = false;
  bool multi = false;
  const char* links = "";
  bool achr_only = false;
};

struct FieldGroup {
  const char* name;
  const FieldSub* subs;
  std::size_t count;
  bool many_runs = false;
};

constexpr FieldSub k_count[] = {{"XCNT", "i", 1}};
constexpr FieldSub k_health[] = {{"XHLT", "u", 1}};
constexpr FieldSub k_head_tracking[] = {{"XHTW", "f", 1}};
constexpr FieldSub k_action_flags[] = {{"XACT", "u", 1}};
constexpr FieldSub k_level_modifier[] = {{"XLCM", "i", 1}};
constexpr FieldSub k_radius[] = {{"XRDS", "f", 1}};
constexpr FieldSub k_emittance[] = {{"XEMI", "L", 1, 0, false, false, "LIGH REGN"}};
constexpr FieldSub k_encounter_zone[] = {{"XEZN", "L", 1, 0, false, false, "ECZN"}};
constexpr FieldSub k_multibound[] = {{"XMBR", "L", 1, 0, false, false, "@"}};
constexpr FieldSub k_multibound_primitive[] = {{"XMBP", "", 0}};
constexpr FieldSub k_alpha[] = {{"XALP", "bb", 2}};
constexpr FieldSub k_light_data[] = {{"XLIG", "ffffff", 4}};
constexpr FieldSub k_location_ref_types[] = {{"XLRT", "L", 1, 0, true, false, "LCRT"}};
constexpr FieldSub k_portals[] = {{"XPOD", "LL", 2, 0, true, false, "@"}};
constexpr FieldSub k_activate_parent_flags[] = {{"XAPD", "b", 1}};
constexpr FieldSub k_activate_parents[] = {{"XAPR", "Lf", 2, 0, false, true, "@"}};
constexpr FieldSub k_room[] = {{"XRMR", "bbbb", 2, 4},
                               {"LNAM", "L", 1, 0, false, false, "LGTM"},
                               {"INAM", "L", 1, 0, false, false, "IMGS"},
                               {"XLRM", "L", 1, 0, false, true, "@"}};
constexpr FieldSub k_patrol[] = {{"XPRD", "f", 1},
                                 {"XPPA", "", 0},
                                 {"INAM", "L", 1, 0, false, false, "IDLE"},
                                 {"PDTO", "ux", 2, 0, false, true, "DIAL"},
                                 {"TNAM", "L", 1, 0, false, false, "DIAL", true}};
constexpr FieldSub k_spline[] = {{"XBSD", "fffffb", 5}};
constexpr FieldSub k_spline_connections[] = {{"XPLK", "Lu", 1, 8, false, true, "REFR ACHR"}};
constexpr FieldSub k_map_marker[] = {{"XMRK", "", 0}, {"FNAM", "b", 1}, {"FULL", "s", 1}, {"TNAM", "bb", 1, 2}};

template <std::size_t N>
constexpr FieldGroup field_group(const char* name, const FieldSub (&table)[N], bool many_runs = false) {
  return FieldGroup{name, table, N, many_runs};
}

constexpr FieldGroup k_field_groups[] = {
    field_group("count", k_count),
    field_group("health", k_health),
    field_group("headTracking", k_head_tracking),
    field_group("actionFlags", k_action_flags),
    field_group("levelModifier", k_level_modifier),
    field_group("radius", k_radius),
    field_group("emittance", k_emittance),
    field_group("encounterZone", k_encounter_zone),
    field_group("multibound", k_multibound),
    field_group("multiboundPrimitive", k_multibound_primitive),
    field_group("alpha", k_alpha),
    field_group("lightData", k_light_data),
    field_group("locationRefTypes", k_location_ref_types),
    field_group("portals", k_portals),
    field_group("activateParentFlags", k_activate_parent_flags),
    field_group("activateParents", k_activate_parents),
    field_group("room", k_room),
    field_group("patrol", k_patrol, true),
    field_group("mapMarker", k_map_marker),
    field_group("spline", k_spline),
    field_group("splineConnections", k_spline_connections),
};

const std::vector<std::byte>* single_or_first(const Record& record, Signature field) {
  const auto it = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                               [&](const Subrecord& sub) { return sub.signature == field; });
  return it == record.subrecords.end() ? nullptr : &it->data;
}

const FieldGroup& find_field_group(const std::string& name) {
  for (const auto& group : k_field_groups) {
    if (name == group.name) return group;
  }
  throw PlacedReferenceError("unknown placed-reference field group " + name);
}

bool group_member(const FieldGroup& group, const Record& record, Signature field, std::size_t* index = nullptr) {
  for (std::size_t i = 0; i < group.count; ++i) {
    const auto& spec = group.subs[i];
    if (spec.achr_only && record.header.signature != sig("ACHR")) continue;
    if (field != Signature::from_string(spec.signature)) continue;
    if (index != nullptr) *index = i;
    return true;
  }
  return false;
}

double token_number(const PlacedFieldToken& token, const std::string& field) {
  const auto* value = std::get_if<double>(&token);
  if (value == nullptr || !std::isfinite(*value)) throw PlacedReferenceError(field + " needs a number");
  return *value;
}

std::uint32_t token_integer(const PlacedFieldToken& token, const std::string& field, double low, double high) {
  const auto value = token_number(token, field);
  if (value != std::floor(value) || value < low || value > high) {
    throw PlacedReferenceError(field + " is out of range");
  }
  return static_cast<std::uint32_t>(static_cast<std::int64_t>(value));
}

std::uint32_t token_link(const Plugin& plugin, const PlacedFieldToken& token, const char* allowed,
                         const PlacedLinkSignature& signature_of, const std::string& field) {
  if (std::holds_alternative<std::monostate>(token)) return 0;
  const auto* text = std::get_if<std::string>(&token);
  if (text == nullptr) throw PlacedReferenceError(field + " needs a form key or null");
  if (text->empty()) return 0;
  FormKey key;
  try {
    key = FormKey::parse(*text);
  } catch (const std::exception& error) {
    throw PlacedReferenceError(field + ": " + error.what());
  }
  const auto target = signature_of(plugin, key);
  if (!target) throw PlacedReferenceError(field + " " + key.to_string() + " was not found");
  const std::string_view rules{allowed};
  if (rules == "@") {
    if (!is_placed_reference_signature(*target)) {
      throw PlacedReferenceError(field + " " + key.to_string() + " is not a placed reference");
    }
  } else if (!rules.empty()) {
    bool match = false;
    for (std::size_t at = 0; at < rules.size() && !match; at += 5) match = target->to_string() == rules.substr(at, 4);
    if (!match) {
      throw PlacedReferenceError(field + " " + key.to_string() + " is a " + target->to_string() + " record, expected " +
                                 std::string(rules));
    }
  }
  return encode(plugin, key);
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  out.resize(out.size() + 4);
  write_u32(out, out.size() - 4, value);
}

std::vector<std::byte> encode_field(const Plugin& plugin,
                                    const FieldSub& spec,
                                    const std::vector<PlacedFieldToken>& tokens,
                                    const std::vector<std::byte>* stored,
                                    const PlacedLinkSignature& signature_of) {
  const std::string field = spec.signature;
  const std::string_view layout{spec.layout};
  const bool fixed = !spec.repeat;
  if (layout.empty()) {
    if (!tokens.empty()) throw PlacedReferenceError(field + " takes no values");
  } else if (spec.repeat ? tokens.empty() || tokens.size() % layout.size() != 0
                         : tokens.size() < spec.min_tokens || tokens.size() > layout.size()) {
    throw PlacedReferenceError(field + " has the wrong number of values");
  }
  std::vector<std::byte> out;
  std::uint32_t previous = 0;
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    const auto& token = tokens[i];
    char kind = layout[i % layout.size()];
    if (kind == 'x') kind = previous == 0 ? 'L' : previous == 1 ? 'a' : '?';
    if (kind == '?') throw PlacedReferenceError(field + " has an unknown topic type");
    switch (kind) {
      case 'L':
        append_u32(out, token_link(plugin, token, spec.links, signature_of, field));
        break;
      case 'f': {
        const auto value = token_number(token, field);
        if (std::abs(value) > 3.0e38) throw PlacedReferenceError(field + " is out of range");
        out.resize(out.size() + 4);
        write_f32(out, out.size() - 4, static_cast<float>(value));
        break;
      }
      case 'u':
        previous = token_integer(token, field, 0.0, 4294967295.0);
        append_u32(out, previous);
        break;
      case 'i':
        append_u32(out, token_integer(token, field, -2147483648.0, 2147483647.0));
        break;
      case 'b':
        out.push_back(std::byte{static_cast<std::uint8_t>(token_integer(token, field, 0.0, 255.0))});
        break;
      case 'a': {
        const auto* text = std::get_if<std::string>(&token);
        if (text == nullptr || text->size() != 4) throw PlacedReferenceError(field + " needs four characters");
        for (const char ch : *text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
        break;
      }
      default: {
        if (plugin.header.tes4_flags.is_localized()) {
          append_u32(out, token_integer(token, field, 0.0, 4294967295.0));
          break;
        }
        const auto* text = std::get_if<std::string>(&token);
        if (text == nullptr || text->find('\0') != std::string::npos) {
          throw PlacedReferenceError(field + " needs text without NUL");
        }
        for (const char ch : *text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
        out.push_back(std::byte{0});
      }
    }
  }
  if (fixed && spec.size != 0) {
    if (out.size() > spec.size) throw PlacedReferenceError(field + " has too many values");
    const auto written = out.size();
    out.resize(spec.size);
    if (stored != nullptr && stored->size() == spec.size) {
      std::copy(stored->begin() + static_cast<std::ptrdiff_t>(written), stored->end(),
                out.begin() + static_cast<std::ptrdiff_t>(written));
    }
  }
  return out;
}

}

bool set_placed_reference_field_group(Plugin& plugin,
                                      const FormKey& reference,
                                      const PlacedFieldGroupEdit& edit,
                                      const PlacedLinkSignature& signature_of) {
  const auto& group = find_field_group(edit.group);
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    std::vector<Subrecord> fresh;
    std::size_t previous = 0;
    std::size_t runs = 0;
    std::size_t linked_rooms = 0;
    bool has_lighting = false;
    bool has_image_space = false;
    for (const auto& item : edit.subs) {
      std::size_t index = 0;
      if (!group_member(group, record, Signature::from_string(item.signature), &index)) {
        throw PlacedReferenceError(item.signature + " does not belong to the " + edit.group + " group");
      }
      if (index == 0) {
        if (++runs > 1 && !group.many_runs && !group.subs[0].multi) throw PlacedReferenceError(edit.group + " takes one " + item.signature);
      } else if (runs == 0 || index < previous || (index == previous && !group.subs[index].multi)) {
        throw PlacedReferenceError(item.signature + " is out of order in the " + edit.group + " group");
      }
      previous = index;
      Subrecord sub;
      sub.signature = Signature::from_string(item.signature);
      const auto* stored = single_or_first(record, sub.signature);
      sub.data = encode_field(next, group.subs[index], item.tokens, stored, signature_of);
      if (sub.signature == sig("XBSD")) {
        std::vector<std::byte> sized(record.header.form_version < 131 ? 32 : 24);
        if (stored != nullptr && stored->size() == sized.size()) std::copy(stored->begin(), stored->end(), sized.begin());
        std::copy_n(sub.data.begin(), 20, sized.begin());
        if (item.tokens.size() > 5) sized[fo4::env::spline_flag_offset(record.header.form_version)] = sub.data[20];
        sub.data = std::move(sized);
      }
      if (edit.group == "room") {
        if ((index == 1 || index == 2) && binary::raw::read_u32(sub.data, 0) == 0) continue;
        linked_rooms += index == 3 ? 1 : 0;
        has_lighting = has_lighting || index == 1;
        has_image_space = has_image_space || index == 2;
      }
      fresh.push_back(std::move(sub));
    }
    if (edit.group == "room" && !fresh.empty()) {
      if (linked_rooms > 255) throw PlacedReferenceError("a room can link at most 255 rooms");
      auto& header = fresh.front().data;
      header[0] = std::byte{static_cast<std::uint8_t>(linked_rooms)};
      header[1] = std::byte{static_cast<std::uint8_t>((has_lighting ? 0x80u : 0u) | (has_image_space ? 0x40u : 0u))};
    }
    if (edit.group == "patrol") {
      bool open = false;
      for (const auto& sub : fresh) {
        if (sub.signature == sig("XPRD") && open) break;
        if (sub.signature == sig("XPPA")) open = true;
        if (sub.signature == sig("PDTO") || sub.signature == sig("TNAM")) open = false;
      }
      if (open) throw PlacedReferenceError("XPPA needs a following PDTO, or TNAM on a placed actor");
    }
    std::vector<bool> doomed(record.subrecords.size(), false);
    bool inside = false;
    std::size_t first = record.subrecords.size();
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      std::size_t index = 0;
      if (!group_member(group, record, record.subrecords[i].signature, &index) || (index != 0 && !inside)) {
        inside = false;
        continue;
      }
      inside = true;
      doomed[i] = true;
      first = std::min(first, i);
    }
    std::size_t at = first;
    if (first == record.subrecords.size()) {
      at = static_cast<std::size_t>(insertion_point(record, Signature::from_string(group.subs[0].signature)) -
                                    record.subrecords.begin());
    }
    std::vector<Subrecord> kept;
    kept.reserve(record.subrecords.size() + fresh.size());
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      if (i == at) {
        for (auto& sub : fresh) kept.push_back(std::move(sub));
      }
      if (!doomed[i]) kept.push_back(std::move(record.subrecords[i]));
    }
    if (at >= record.subrecords.size()) {
      for (auto& sub : fresh) kept.push_back(std::move(sub));
    }
    record.subrecords = std::move(kept);
  });
}

bool set_placed_reference_base(Plugin& plugin, const FormKey& reference, const FormKey& base) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("NAME"));
    put(record, sig("NAME"), u32_bytes(encode(next, base)));
  });
}

std::array<float, 4> axis_angle_from_euler(float rx, float ry, float rz) {
  const float cx = std::cos(rx), sx = std::sin(rx), cy = std::cos(ry), sy = std::sin(ry), cz = std::cos(rz), sz = std::sin(rz);
  const float m00 = cz * cy, m01 = cz * sy * sx - sz * cx, m02 = cz * sy * cx + sz * sx;
  const float m10 = sz * cy, m11 = sz * sy * sx + cz * cx, m12 = sz * sy * cx - cz * sx;
  const float m20 = -sy, m21 = cy * sx, m22 = cy * cx;
  const float angle = std::acos(std::clamp((m00 + m11 + m22 - 1.0f) * 0.5f, -1.0f, 1.0f));
  if (angle < 1e-6f) return {0.0f, 0.0f, 1.0f, 0.0f};
  const float pi = 3.14159265358979f;
  if (pi - angle < 1e-4f) {
    const float x = std::sqrt(std::max(0.0f, (m00 + 1.0f) * 0.5f));
    const float y = std::sqrt(std::max(0.0f, (m11 + 1.0f) * 0.5f));
    const float z = std::sqrt(std::max(0.0f, (m22 + 1.0f) * 0.5f));
    return {x, m01 + m10 < 0.0f ? -y : y, m02 + m20 < 0.0f ? -z : z, angle};
  }
  const float scale = 1.0f / (2.0f * std::sin(angle));
  return {(m21 - m12) * scale, (m02 - m20) * scale, (m10 - m01) * scale, angle};
}

bool set_placed_reference_primitive_block(Plugin& plugin, const FormKey& reference, const std::optional<PrimitiveBlock>& block) {
  if (block) {
    require_finite({block->bounds[0], block->bounds[1], block->bounds[2], block->color[0], block->color[1], block->color[2],
                    block->color[3]});
  }
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    single(record, sig("XPRM"));
    if (!block) {
      erase_subrecords(record, sig("XPRM"));
      return;
    }
    std::vector<std::byte> data(32);
    for (std::size_t i = 0; i < 3; ++i) write_f32(data, i * 4, block->bounds[i]);
    for (std::size_t i = 0; i < 4; ++i) write_f32(data, 12 + i * 4, block->color[i]);
    write_u32(data, 28, block->type);
    put(record, sig("XPRM"), std::move(data));
  });
}

bool set_placed_reference_multibound_extent(Plugin& plugin, const FormKey& reference,
                                            const std::optional<std::array<float, 3>>& half_extents) {
  if (half_extents) require_finite({(*half_extents)[0], (*half_extents)[1], (*half_extents)[2]});
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    single(record, sig("XMBO"));
    if (!half_extents) {
      erase_subrecords(record, sig("XMBO"));
      return;
    }
    std::vector<std::byte> data(12);
    for (std::size_t i = 0; i < 3; ++i) write_f32(data, i * 4, (*half_extents)[i]);
    put(record, sig("XMBO"), std::move(data));
  });
}

bool set_placed_reference_multibound_link(Plugin& plugin, const FormKey& reference, const std::optional<FormKey>& multibound) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("XMBR"));
    if (!multibound) {
      erase_subrecords(record, sig("XMBR"));
      return;
    }
    put(record, sig("XMBR"), u32_bytes(encode(next, multibound)));
  });
}

bool set_placed_reference_room(Plugin& plugin, const FormKey& reference, bool is_room) {
  return simple(plugin, reference, [&](Plugin&, Record& record) {
    single(record, sig("XRMR"));
    if (!is_room) {
      const auto first = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                                      [](const Subrecord& sub) { return sub.signature == sig("XRMR"); });
      if (first != record.subrecords.end()) {
        const auto last = std::find_if_not(first + 1, record.subrecords.end(), [](const Subrecord& sub) {
          return sub.signature == sig("LNAM") || sub.signature == sig("INAM") || sub.signature == sig("XLRM");
        });
        record.subrecords.erase(first, last);
      }
      erase_subrecords(record, sig("XLRM"));
      return;
    }
    if (single(record, sig("XRMR")) == nullptr) put(record, sig("XRMR"), std::vector<std::byte>(4, std::byte{0}));
  });
}

bool add_placed_reference_linked_room(Plugin& plugin, const FormKey& reference, const FormKey& room) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    auto* header = single(record, sig("XRMR"));
    if (header == nullptr || header->data.size() != 4) throw PlacedReferenceError("the reference is not a room");
    const auto raw = encode(next, room);
    std::size_t linked = 0;
    for (const auto& sub : record.subrecords) {
      if (sub.signature != sig("XLRM")) continue;
      ++linked;
      if (sub.data.size() == 4 && std::memcmp(sub.data.data(), &raw, 4) == 0) return;
    }
    if (linked >= 255) throw PlacedReferenceError("a room can link at most 255 rooms");
    Subrecord link;
    link.signature = sig("XLRM");
    link.data = u32_bytes(raw);
    record.subrecords.insert(insertion_point(record, sig("XLRM")), std::move(link));
    header = single(record, sig("XRMR"));
    header->data[0] = std::byte{static_cast<std::uint8_t>(linked + 1)};
    header->data[1] &= std::byte{0xC0};
  });
}

namespace {

std::vector<std::byte> plane_bytes(const PlaneEdit& plane) {
  require_finite({plane.width, plane.height, plane.position[0], plane.position[1], plane.position[2], plane.rotation[0],
                  plane.rotation[1], plane.rotation[2], plane.rotation[3]});
  std::vector<std::byte> data(36);
  write_f32(data, 0, plane.width);
  write_f32(data, 4, plane.height);
  for (std::size_t i = 0; i < 3; ++i) write_f32(data, 8 + i * 4, plane.position[i]);
  for (std::size_t i = 0; i < 4; ++i) write_f32(data, 20 + i * 4, plane.rotation[i]);
  return data;
}

}  // namespace

bool set_placed_reference_portal(Plugin& plugin, const FormKey& reference, const std::optional<PlaneEdit>& plane,
                                 const std::optional<std::pair<FormKey, FormKey>>& rooms) {
  const auto bytes = plane ? plane_bytes(*plane) : std::vector<std::byte>{};
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("XPTL"));
    single(record, sig("XPOD"));
    if (!plane) {
      erase_subrecords(record, sig("XPTL"));
    } else {
      put(record, sig("XPTL"), bytes);
    }
    if (!rooms) {
      erase_subrecords(record, sig("XPOD"));
      return;
    }
    std::vector<std::byte> data(8);
    write_u32(data, 0, encode(next, rooms->first));
    write_u32(data, 4, encode(next, rooms->second));
    put(record, sig("XPOD"), std::move(data));
  });
}

bool set_placed_reference_occlusion_plane(Plugin& plugin, const FormKey& reference, const std::optional<PlaneEdit>& plane,
                                          const std::array<std::optional<FormKey>, 4>& neighbours) {
  const auto bytes = plane ? plane_bytes(*plane) : std::vector<std::byte>{};
  const bool linked = std::any_of(neighbours.begin(), neighbours.end(), [](const auto& key) { return key.has_value(); });
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("XOCP"));
    single(record, sig("XORD"));
    if (!plane) {
      erase_subrecords(record, sig("XOCP"));
    } else {
      put(record, sig("XOCP"), bytes);
    }
    if (!linked) {
      erase_subrecords(record, sig("XORD"));
      return;
    }
    std::vector<std::byte> data(16);
    for (std::size_t i = 0; i < 4; ++i) write_u32(data, i * 4, encode(next, neighbours[i]));
    put(record, sig("XORD"), std::move(data));
  });
}

bool set_placed_reference_persist_location(Plugin& plugin, const FormKey& reference, const std::optional<FormKey>& location) {
  return simple(plugin, reference, [&](Plugin& next, Record& record) {
    single(record, sig("XLCN"));
    if (!location) {
      erase_subrecords(record, sig("XLCN"));
      return;
    }
    put(record, sig("XLCN"), u32_bytes(encode(next, location)));
  });
}

}
