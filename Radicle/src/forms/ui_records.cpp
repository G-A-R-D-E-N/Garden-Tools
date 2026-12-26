#include "fo4/forms/ui_records.hpp"
#include "form_io.hpp"

#include "fo4/forms/perk.hpp"
#include "fo4/schema/condition_scopes.hpp"

#include <set>
#include <stdexcept>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::uint16_t k_marker_params_entry_types_version = 125;

template <typename T>
T read_at(const Record& r, const Subrecord& s, std::size_t o) {
  return fio::read_at<T, UiRecordError>(r, s, o);
}

std::optional<FormKey> link_at(const Record& r, const PluginFormIdContext& ctx, const Subrecord& s, std::size_t o) {
  const RawFormId raw{read_at<std::uint32_t>(r, s, o)};
  try {
    const auto key = resolve_plugin_link(raw, ctx);
    return key.owner().empty() ? std::nullopt : std::optional<FormKey>{key};
  } catch (const FormIdError& error) {
    throw UiRecordError(r.form_key.to_string() + " " + s.signature.to_string() + ": " + error.what());
  }
}

std::optional<FormKey> single_link(const Record& r, const PluginFormIdContext& ctx, const Subrecord& s) {
  if (s.data.size() != 4) {
    throw UiRecordError(r.form_key.to_string() + " " + s.signature.to_string() + " must be 4 bytes");
  }
  return link_at(r, ctx, s, 0);
}

std::string zstring(const Record& r, const Subrecord& s) {
  return fio::read_zstring_strict<UiRecordError>(r, s);
}

schema::LocalizedString localized(const Plugin& plugin, const Record& r, const Subrecord& s) {
  try {
    return schema::read_localized_string(plugin, r.header.signature, s.signature, s);
  } catch (const std::exception& error) {
    throw UiRecordError(r.form_key.to_string() + " " + s.signature.to_string() + ": " + error.what());
  }
}

void require_len(const Record& r, const Subrecord& s, std::size_t n) {
  if (s.data.size() != n) {
    throw UiRecordError(r.form_key.to_string() + " " + s.signature.to_string() + " must be " + std::to_string(n) +
                        (n == 1 ? " byte" : " bytes"));
  }
}

struct Seen {
  const Record& r;
  std::set<std::uint32_t> seen;
  void mark(const Subrecord& s) {
    if (!seen.insert(s.signature.packed()).second) {
      throw UiRecordError(r.form_key.to_string() + " has a duplicate " + s.signature.to_string());
    }
  }
  void reset() {
    seen.clear();
  }
};

struct UiSub {
  const Plugin& plugin;
  const Record& r;
  const PluginFormIdContext& ctx;
  const Subrecord& s;
  Seen& seen;
  bool matched{false};

  bool hit(std::string_view tag) {
    if (matched || s.signature != fo4::sig(tag)) {
      return false;
    }
    seen.mark(s);
    matched = true;
    return true;
  }
  UiSub& loc(std::string_view t, std::optional<schema::LocalizedString>& v) {
    if (hit(t)) {
      v = localized(plugin, r, s);
    }
    return *this;
  }
  UiSub& str(std::string_view t, std::optional<std::string>& v) {
    if (hit(t)) {
      v = zstring(r, s);
    }
    return *this;
  }
  UiSub& str(std::string_view t, std::string& v) {
    if (hit(t)) {
      v = zstring(r, s);
    }
    return *this;
  }
  UiSub& link(std::string_view t, std::optional<FormKey>& v) {
    if (hit(t)) {
      v = single_link(r, ctx, s);
    }
    return *this;
  }
  template <typename T>
  UiSub& scalar(std::string_view t, std::optional<T>& v) {
    if (hit(t)) {
      v = read_at<T>(r, s, 0);
    }
    return *this;
  }
  template <typename T>
  UiSub& exact(std::string_view t, std::optional<T>& v) {
    if (hit(t)) {
      require_len(r, s, sizeof(T));
      v = read_at<T>(r, s, 0);
    }
    return *this;
  }
};

void read_item(const Record& r, const PluginFormIdContext& ctx, const Subrecord& s, std::vector<ItemCount>& items) {
  require_len(r, s, 8);
  if (const auto item = link_at(r, ctx, s, 0)) {
    items.push_back(ItemCount{*item, read_at<std::int32_t>(r, s, 4)});
  }
}

void read_links_4(const Record& r, const PluginFormIdContext& ctx, const Subrecord& s, std::vector<FormKey>& out,
                  const char* err_unit = "4") {
  if (s.data.size() % 4 != 0) {
    throw UiRecordError(r.form_key.to_string() + " " + s.signature.to_string() +
                        (std::string_view{err_unit} == "four" ? " length must be a multiple of four bytes"
                                                              : " must be a multiple of 4 bytes"));
  }
  for (std::size_t o = 0; o < s.data.size(); o += 4) {
    if (const auto key = link_at(r, ctx, s, o)) {
      out.push_back(*key);
    }
  }
}

ConditionLinks links_of_ctda(const Record& r, const PluginFormIdContext& ctx, const Subrecord& s) {
  ConditionLinks links;
  for (const auto offset : ctda_formid_offsets(s)) {
    auto key = link_at(r, ctx, s, offset);
    if (offset == 4) {
      links.global = key;
    }
    else if (offset == 12) {
      links.param1 = key;
    }
    else if (offset == 16) {
      links.param2 = key;
    }
    else if (offset == 24) {
      links.reference = key;
    }
  }
  return links;
}

std::vector<ConditionLinks> condition_links_in(const Record& r, const PluginFormIdContext& ctx,
                                               std::size_t begin, std::size_t end) {
  std::vector<ConditionLinks> out;
  for (std::size_t i = begin; i < end; ++i) {
    if (r.subrecords[i].signature == sig_ctda) {
      out.push_back(links_of_ctda(r, ctx, r.subrecords[i]));
    }
  }
  return out;
}

schema::ConditionScopeDescriptor terminal_scope(std::string_view path) {
  const auto found = schema::scoped_condition_path(sig_term, path);
  if (!found) {
    throw UiRecordError("TERM condition scope is missing: " + std::string(path));
  }
  return found->descriptor;
}

void read_owner_conditions(const Record& r, const PluginFormIdContext& ctx,
                           const schema::ConditionScopeDescriptor& scope, std::size_t idx,
                           std::vector<CtdaCondition>& conds, std::vector<ConditionLinks>& links) {
  const auto range = schema::scoped_condition_range(r, scope, idx);
  if (!range) {
    throw UiRecordError(r.form_key.to_string() + " condition scope cannot be resolved");
  }
  try {
    conds = read_ctda_conditions_in(r, range->begin, range->end);
  } catch (const CtdaMultipleListsError& e) {
    throw UiRecordError(r.form_key.to_string() + " " + e.what());
  } catch (const CtdaNotLosslessError&) {
    throw UiRecordError(r.form_key.to_string() + " CTDA list cannot be read losslessly");
  }
  links = condition_links_in(r, ctx, range->begin, range->end);
}

std::vector<ComponentEntry> linked_components(const Plugin& plugin, const Record& r) {
  std::vector<ComponentEntry> out;
  try {
    for (auto& e : decode_components(plugin, r.form_key)) {
      if (!e.component.owner().empty()) {
        out.push_back(std::move(e));
      }
    }
  } catch (const ComponentError& e) {
    throw UiRecordError(e.what());
  }
  return out;
}

void decode_furn_snam(const Record& r, const PluginFormIdContext& ctx, const Subrecord& s,
                      bool has_entry_types, std::vector<FurnitureMarkerParams>& out) {
  const std::size_t sz = has_entry_types ? 24 : 20;
  if (s.data.size() % sz != 0) {
    throw UiRecordError(r.form_key.to_string() + " SNAM must be a multiple of " + std::to_string(sz) + " bytes");
  }
  for (std::size_t base = 0; base < s.data.size(); base += sz) {
    FurnitureMarkerParams p;
    for (std::size_t a = 0; a < 3; ++a) {
      p.offset[a] = read_at<float>(r, s, base + a * 4);
    }
    p.rotation_z = read_at<float>(r, s, base + 12);
    p.keyword = link_at(r, ctx, s, base + 16);
    if (has_entry_types) {
      p.entry_types = read_at<std::uint8_t>(r, s, base + 20);
    }
    out.push_back(p);
  }
}

}  // namespace

ConstructibleObject decode_constructible_object(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_cobj);
  const auto ctx = plugin_form_id_context(plugin);
  ConstructibleObject out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.link("BNAM", out.workbench_keyword).link("CNAM", out.created_object).loc("DESC", out.description);
    if (u.matched) {
      continue;
    }
    if (s.signature == sig_fnam) {
      read_links_4(record, ctx, s, out.category_keywords, "four");
    } else if (s.signature == sig_intv) {
      seen.mark(s);
      out.created_count = read_at<std::uint16_t>(record, s, 0);
      if (s.data.size() >= 4) {
        out.priority = read_at<std::uint16_t>(record, s, 2);
      }
    }
  }
  out.components = linked_components(plugin, record);
  const auto read = schema::read_root_conditions(record);
  if (!read.ok) {
    throw UiRecordError(record.form_key.to_string() + " CTDA list cannot be read losslessly");
  }
  out.conditions = read.conditions;
  out.condition_links = condition_links_in(record, ctx, 0, record.subrecords.size());
  if (out.condition_links.size() != out.conditions.size()) {
    throw UiRecordError(record.form_key.to_string() + " has CTDA rows outside its condition list");
  }
  return out;
}

PerkEntryPointsInfo decode_perk_entry_points(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_perk);
  PerkEntryPointsInfo out;
  out.key = record.form_key;
  const auto ctx = plugin_form_id_context(plugin);
  std::vector<PerkEffectEntry> entries;
  try {
    entries = read_perk_effects(plugin, record);
  } catch (const PerkError& e) {
    throw UiRecordError(e.what());
  } catch (const FormIdError& e) {
    throw UiRecordError(record.form_key.to_string() + " PERK effect: " + e.what());
  } catch (const CtdaMultipleListsError& e) {
    throw UiRecordError(record.form_key.to_string() + " PERK effect: " + e.what());
  } catch (const CtdaNotLosslessError&) {
    throw UiRecordError(record.form_key.to_string() + " PERK effect CTDA list cannot be read losslessly");
  }
  for (const auto& entry : entries) {
    if (entry.type != PerkEffectType::entry_point) {
      continue;
    }
    PerkEntryPointEffect effect;
    effect.rank = entry.rank;
    effect.priority = entry.priority;
    effect.entry_point = entry.entry_point;
    effect.function = entry.function;
    effect.parameter_type = entry.parameters.type;
    effect.value = perk_epfd_float(entry);
    effect.function_type = static_cast<std::uint8_t>(perk_function_type(entry));
    effect.value_pair = perk_epfd_float_pair(entry);
    effect.text = perk_epfd_text(entry);
    try {
      effect.form = perk_epfd_form(plugin, entry);
      effect.actor_value = perk_epfd_actor_value(plugin, entry);
    } catch (const FormIdError&) {
      effect.form.reset();
      effect.actor_value.reset();
    }
    for (const auto& tab : entry.tabs) {
      PerkEntryPointTab row{tab.run_on, tab.conditions, {}};
      for (const auto& cond : tab.conditions) {
        row.condition_links.push_back(links_of_ctda(record, ctx, Subrecord{sig_ctda, serialize_ctda_condition(cond), false}));
      }
      effect.tabs.push_back(std::move(row));
    }
    out.effects.push_back(std::move(effect));
  }
  return out;
}

PerkInfo decode_perk_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_perk);
  PerkInfo out;
  out.key = record.form_key;
  try {
    const auto links = read_perk_links(plugin, record);
    if (!links.next_perk.owner().empty()) {
      out.next_perk = links.next_perk;
    }
    if (!links.sound.owner().empty()) {
      out.sound = links.sound;
    }
    out.swf = links.swf;
  } catch (const PerkError& e) {
    throw UiRecordError(e.what());
  } catch (const FormIdError& e) {
    throw UiRecordError(record.form_key.to_string() + " PERK link: " + e.what());
  }
  const auto ctx = plugin_form_id_context(plugin);
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    if (s.signature == sig_prke) {
      break;
    }
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name).loc("DESC", out.description).str("ICON", out.image);
    if (!u.matched && s.signature == sig_data) {
      seen.mark(s);
      if (s.data.size() < 3) {
        throw UiRecordError(record.form_key.to_string() + " DATA must be at least 3 bytes");
      }
      out.data = PerkData{read_at<std::uint8_t>(record, s, 0), read_at<std::uint8_t>(record, s, 1),
                          read_at<std::uint8_t>(record, s, 2),
                          s.data.size() >= 4 ? read_at<std::uint8_t>(record, s, 3) : std::uint8_t{0},
                          s.data.size() >= 5 ? read_at<std::uint8_t>(record, s, 4) : std::uint8_t{0}};
    }
  }
  return out;
}

NoteInfo decode_note_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_note);
  const auto ctx = plugin_form_id_context(plugin);
  NoteInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name).scalar("DNAM", out.type).str("PNAM", out.program_file).link("SNAM", out.target);
    if (!u.matched && s.signature == sig_data) {
      seen.mark(s);
      require_len(record, s, 8);
      out.value = read_at<std::uint32_t>(record, s, 0);
      out.weight = read_at<float>(record, s, 4);
    }
  }
  return out;
}

TerminalInfo decode_terminal_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_term);
  const auto ctx = plugin_form_id_context(plugin);
  TerminalInfo out;
  out.key = record.form_key;
  const auto body_scope = terminal_scope("Body Text[0].Conditions");
  const auto item_scope = terminal_scope("Menu Items[0].Conditions");
  enum class Owner { none, body, item } owner = Owner::none;
  Seen seen{record, {}}, item_seen{record, {}};
  const auto in_item = [&](const Subrecord& s) -> TerminalMenuItem& {
    if (owner != Owner::item) {
      throw UiRecordError(record.form_key.to_string() + " " + s.signature.to_string() + " appears outside a menu item");
    }
    item_seen.mark(s);
    return out.menu_items.back();
  };
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name).loc("NAM0", out.header_text).loc("WNAM", out.welcome_text);
    if (u.matched) {
      continue;
    }
    const auto sig = s.signature;
    if (sig == sig_cnto) {
      require_len(record, s, 8);
      if (const auto h = link_at(record, ctx, s, 0)) {
        out.holotapes.push_back({*h, read_at<std::int32_t>(record, s, 4)});
      }
    } else if (sig == sig_bsiz || sig == sig_isiz) {
      owner = Owner::none;
    } else if (sig == sig_btxt) {
      TerminalBodyText b;
      b.text = localized(plugin, record, s);
      read_owner_conditions(record, ctx, body_scope, out.body_texts.size(), b.conditions, b.condition_links);
      b.condition_count = b.conditions.size();
      out.body_texts.push_back(std::move(b));
      owner = Owner::body;
    } else if (sig == sig_itxt) {
      TerminalMenuItem it;
      it.item_text = localized(plugin, record, s);
      read_owner_conditions(record, ctx, item_scope, out.menu_items.size(), it.conditions, it.condition_links);
      it.condition_count = it.conditions.size();
      out.menu_items.push_back(std::move(it));
      item_seen.reset();
      owner = Owner::item;
    } else if (sig == sig_rnam) { in_item(s).response_text = localized(plugin, record, s);
    } else if (sig == sig_anam) { in_item(s).type = read_at<std::uint8_t>(record, s, 0);
    } else if (sig == sig_itid) { in_item(s).item_id = read_at<std::uint16_t>(record, s, 0);
    } else if (sig == sig_unam) { in_item(s).display_text = localized(plugin, record, s);
    } else if (sig == sig_vnam) { in_item(s).image = zstring(record, s);
    } else if (sig == sig_tnam) { in_item(s).submenu = single_link(record, ctx, s);
    }
  }
  return out;
}

BodyPartDataInfo decode_body_part_data(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, fo4::sig("BPTD"));
  const auto ctx = plugin_form_id_context(plugin);
  BodyPartDataInfo out;
  out.key = record.form_key;
  Seen part_seen{record, {}};
  const auto in_part = [&](const Subrecord& s) -> BodyPart& {
    if (out.parts.empty()) {
      throw UiRecordError(record.form_key.to_string() + " " + s.signature.to_string() + " appears outside a body part");
    }
    part_seen.mark(s);
    return out.parts.back();
  };
  for (const auto& s : record.subrecords) {
    if (s.signature == fo4::sig("BPTN")) {
      out.parts.emplace_back();
      part_seen.reset();
      part_seen.mark(s);
      out.parts.back().name = localized(plugin, record, s);
    } else if (s.signature == fo4::sig("BPNN")) {
      if (out.parts.empty() || out.parts.back().part_node) {
        out.parts.emplace_back();
        part_seen.reset();
      }
      part_seen.mark(s);
      out.parts.back().part_node = zstring(record, s);
    } else if (s.signature == fo4::sig("BPNT")) {
      in_part(s).vats_target = zstring(record, s);
    } else if (s.signature == fo4::sig("BPND")) {
      auto& part = in_part(s);
      require_len(record, s, 101);
      part.data = BodyPartNodeData{
          read_at<float>(record, s, 0), read_at<std::uint8_t>(record, s, 64),
          read_at<std::uint8_t>(record, s, 65), read_at<std::uint8_t>(record, s, 66),
          link_at(record, ctx, s, 67), read_at<std::uint8_t>(record, s, 71),
          read_at<std::uint8_t>(record, s, 72), read_at<std::uint8_t>(record, s, 73),
          read_at<std::uint8_t>(record, s, 78)};
    }
  }
  return out;
}

LockKind classify_lock_level(std::uint8_t level) {
  if (level == 0) {
    return LockKind::none;
  }
  if (level < 50) {
    return LockKind::novice;
  }
  if (level < 75) {
    return LockKind::advanced;
  }
  if (level < 100) {
    return LockKind::expert;
  }
  if (level < 251) {
    return LockKind::master;
  }
  if (level == 251) {
    return LockKind::barred;
  }
  if (level == 252) {
    return LockKind::chained;
  }
  if (level == 253) {
    return LockKind::requires_terminal;
  }
  if (level == 254) {
    return LockKind::inaccessible;
  }
  return LockKind::requires_key;
}

MiscInfo decode_misc_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_misc);
  const auto ctx = plugin_form_id_context(plugin);
  MiscInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name);
    if (!u.matched && s.signature == sig_data) {
      seen.mark(s);
      require_len(record, s, 8);
      out.value = read_at<std::int32_t>(record, s, 0);
      out.weight = read_at<float>(record, s, 4);
    }
  }
  out.components = linked_components(plugin, record);
  return out;
}

ActivatorInfo decode_activator_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_acti);
  const auto ctx = plugin_form_id_context(plugin);
  ActivatorInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub{plugin, record, ctx, s, seen}
        .loc("FULL", out.full_name).loc("ATTX", out.activate_text).scalar("FNAM", out.flags)
        .link("KNAM", out.interaction_keyword).link("SNAM", out.looping_sound)
        .link("VNAM", out.activation_sound).link("WNAM", out.water_type);
  }
  return out;
}

ContainerInfo decode_container_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, fo4::sig("CONT"));
  const auto ctx = plugin_form_id_context(plugin);
  ContainerInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name).link("SNAM", out.open_sound).link("QNAM", out.close_sound)
        .link("TNAM", out.take_all_sound).link("ONAM", out.filter_list);
    if (u.matched) {
      continue;
    }
    if (s.signature == sig_cnto) {
      read_item(record, ctx, s, out.items);
    } else if (s.signature == sig_data) {
      seen.mark(s);
      require_len(record, s, 5);
      out.flags = read_at<std::uint8_t>(record, s, 0);
      out.weight = read_at<float>(record, s, 1);
    }
  }
  return out;
}

DoorInfo decode_door_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, fo4::sig("DOOR"));
  const auto ctx = plugin_form_id_context(plugin);
  DoorInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name).link("SNAM", out.open_sound).link("ANAM", out.close_sound)
        .link("BNAM", out.loop_sound).scalar("FNAM", out.flags)
        .loc("ONAM", out.open_text).loc("CNAM", out.close_text);
    if (!u.matched && s.signature == sig_tnam) {
      if (const auto d = single_link(record, ctx, s)) {
        out.random_destinations.push_back(*d);
      }
    }
  }
  return out;
}

FurnitureInfo decode_furniture_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_furn);
  const auto ctx = plugin_form_id_context(plugin);
  const bool has_entry_types = record.header.form_version >= k_marker_params_entry_types_version;
  FurnitureInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  bool in_template = false;
  for (const auto& s : record.subrecords) {
    if (s.signature == sig_obte) {
      in_template = true;
      continue;
    }
    if (s.signature == sig_full && in_template) {
      continue;
    }
    UiSub u{plugin, record, ctx, s, seen};
    u.loc("FULL", out.full_name).loc("ATTX", out.activate_text).scalar("FNAM", out.flags)
        .scalar("MNAM", out.marker_flags).scalar("WBDT", out.bench_type)
        .link("WNAM", out.drinking_water_type).link("NAM1", out.associated_form).str("XMRK", out.marker_model);
    if (u.matched) {
      continue;
    }
    if (s.signature == sig_cnto) {
      read_item(record, ctx, s, out.items);
    } else if (s.signature == sig_enam) {
      out.markers.push_back({read_at<std::int32_t>(record, s, 0), std::nullopt});
    } else if (s.signature == sig_nam0) {
      if (out.markers.empty()) {
        throw UiRecordError(record.form_key.to_string() + " NAM0 appears before any ENAM");
      }
      out.markers.back().disabled_entry_points = read_at<std::uint16_t>(record, s, 2);
    } else if (s.signature == fo4::sig("FNPR")) {
      out.entry_points.push_back({read_at<std::uint16_t>(record, s, 0), read_at<std::uint16_t>(record, s, 2)});
    } else if (s.signature == sig_snam) {
      seen.mark(s);
      decode_furn_snam(record, ctx, s, has_entry_types, out.marker_params);
    }
  }
  return out;
}

ComponentInfo decode_component_info(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_cmpo);
  const auto ctx = plugin_form_id_context(plugin);
  ComponentInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    UiSub{plugin, record, ctx, s, seen}
        .loc("FULL", out.full_name).scalar("DATA", out.auto_calc_value)
        .link("MNAM", out.scrap_item).link("GNAM", out.mod_scrap_scalar).link("CUSD", out.crafting_sound);
  }
  return out;
}

std::optional<FormKey> DefaultObjectManagerInfo::find(Signature use) const noexcept {
  for (const auto& e : entries) {
    if (e.use == use) {
      return e.object;
    }
  }
  return std::nullopt;
}

std::optional<FormKey> DefaultObjectManagerInfo::find(std::string_view use) const noexcept {
  return use.size() == 4 ? find(Signature::from_string(use)) : std::nullopt;
}

DefaultObjectManagerInfo decode_default_object_manager(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, sig_dobj);
  const auto ctx = plugin_form_id_context(plugin);
  DefaultObjectManagerInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  for (const auto& s : record.subrecords) {
    if (s.signature != sig_dnam) {
      continue;
    }
    seen.mark(s);
    if (s.data.size() % 8 != 0) {
      throw UiRecordError(record.form_key.to_string() + " DNAM must be a multiple of 8 bytes");
    }
    out.entries.reserve(s.data.size() / 8);
    for (std::size_t o = 0; o < s.data.size(); o += 8) {
      out.entries.push_back({Signature::from_bytes(read_at<std::uint32_t>(record, s, o)), link_at(record, ctx, s, o + 4)});
    }
  }
  return out;
}

IdleMarkerInfo decode_idle_marker(const Plugin& plugin, const Record& record) {
  fio::require_decodable_sig<UiRecordError>(record, fo4::sig("IDLM"));
  const auto ctx = plugin_form_id_context(plugin);
  IdleMarkerInfo out;
  out.key = record.form_key;
  Seen seen{record, {}};
  std::optional<std::uint32_t> ksiz;
  std::optional<std::size_t> kwda_count;
  for (const auto& s : record.subrecords) {
    UiSub u{plugin, record, ctx, s, seen};
    u.str("MODL", out.model).exact("IDLF", out.flags).exact("IDLC", out.animation_count)
        .exact("IDLT", out.idle_timer).exact("KSIZ", ksiz);
    if (u.matched) {
      continue;
    }
    if (s.signature == sig_obnd) {
      seen.mark(s);
      require_len(record, s, 12);
      const auto b = fio::decode_bounds_lossy(s.data);
      out.bounds = ObjectBounds{b[0], b[1], b[2], b[3], b[4], b[5]};
    } else if (s.signature == fo4::sig("IDLA")) {
      seen.mark(s);
      read_links_4(record, ctx, s, out.idles);
    } else if (s.signature == sig_kwda) {
      seen.mark(s);
      kwda_count = s.data.size() / 4;
      read_links_4(record, ctx, s, out.keywords);
    }
  }
  if (ksiz && !kwda_count && *ksiz != 0) {
    throw UiRecordError(record.form_key.to_string() + " KSIZ count without KWDA");
  }
  if (ksiz && kwda_count && *ksiz != *kwda_count) {
    throw UiRecordError(record.form_key.to_string() + " KWDA size does not match KSIZ");
  }
  return out;
}

}  // namespace fo4::forms
