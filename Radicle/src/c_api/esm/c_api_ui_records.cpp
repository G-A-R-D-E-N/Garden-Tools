#include "c_api_forms_internal.hpp"
#include "fo4/c_api_ui_records.h"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"

#include <array>

namespace {

constexpr std::uint8_t k_leveled_lock_bit = 0x04;

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

struct FormLinksHolder {
  radicle_form_links view{};
  std::vector<radicle_form_link> links;
};

struct ConstructibleObjectHolder {
  radicle_constructible_object view{};
  TextStore text;
  std::vector<radicle_form_key> keywords;
  std::vector<radicle_component_entry> components;
  std::deque<std::string> condition_text;
  std::vector<radicle_condition> conditions;
  std::vector<radicle_condition_links> condition_links;
};

struct TerminalConditionRows {
  std::vector<radicle_condition> conditions;
  std::vector<radicle_condition_links> condition_links;
};

struct TerminalHolder {
  radicle_terminal_info view{};
  TextStore text;
  std::deque<std::string> condition_text;
  std::deque<TerminalConditionRows> condition_rows;
  std::vector<radicle_terminal_body_text> bodies;
  std::vector<radicle_terminal_menu_item> items;
  std::vector<radicle_terminal_holotape> holotapes;
};

struct PerkEntryPointsHolder {
  radicle_perk_entry_points_info view{};
  std::deque<std::string> condition_text;
  std::deque<TerminalConditionRows> condition_rows;
  std::deque<std::vector<radicle_perk_entry_point_tab>> tab_rows;
  std::vector<radicle_perk_entry_point_effect> effects;
};

struct PerkEntryPointsTypedHolder {
  radicle_perk_entry_points_typed_info view{};
  std::deque<std::string> text;
  std::vector<radicle_perk_entry_point_effect_typed> effects;
};

struct OmodPropertiesHolder {
  radicle_omod_properties_info view{};
  std::vector<radicle_omod_property_row> properties;
};

struct BodyPartDataHolder {
  radicle_body_part_data_info view{};
  TextStore text;
  std::vector<radicle_body_part_info> parts;
};

struct ContainerHolder {
  radicle_container_info view{};
  TextStore text;
  std::vector<radicle_item_count> items;
};

struct DoorHolder {
  radicle_door_info view{};
  TextStore text;
  std::vector<radicle_form_key> destinations;
};

struct FurnitureHolder {
  radicle_furniture_info view{};
  TextStore text;
  std::vector<radicle_item_count> items;
  std::vector<radicle_furniture_marker> markers;
  std::vector<radicle_furniture_entry_point> entry_points;
  std::vector<radicle_furniture_marker_params> marker_params;
};

struct DefaultObjectManagerHolder {
  radicle_default_object_manager_info view{};
  std::vector<radicle_default_object_entry> entries;
};

struct IdleMarkerHolder {
  radicle_idle_marker_info view{};
  TextStore text;
  std::vector<radicle_form_key> idles;
  std::vector<radicle_form_key> keywords;
};

std::vector<radicle_item_count> to_c_items(const radicle_env& env, const std::vector<fo4::forms::ItemCount>& items) {
  std::vector<radicle_item_count> out;
  out.reserve(items.size());
  for (const auto& entry : items) out.push_back(radicle_item_count{to_c_key(env, entry.item), entry.count});
  return out;
}

const char* condition_string(std::deque<std::string>& text, const std::optional<std::string>& value) {
  if (!value) return nullptr;
  text.push_back(fo4::text::windows1252_to_utf8(*value));
  return text.back().c_str();
}

void append_condition_rows(const radicle_env& env, std::deque<std::string>& text,
                           const std::vector<fo4::CtdaCondition>& conditions,
                           const std::vector<fo4::forms::ConditionLinks>& links,
                           std::vector<radicle_condition>& rows, std::vector<radicle_condition_links>& link_rows) {
  for (std::size_t i = 0; i < conditions.size(); ++i) {
    const auto& c = conditions[i];
    rows.push_back({c.flags_byte, c.comparison_raw, c.function, c.unknown2, c.param1, c.param2, c.run_on, c.reference,
                    c.unknown3, condition_string(text, c.parameter1_string),
                    condition_string(text, c.parameter2_string)});
    link_rows.push_back({to_c_key(env, links[i].global), to_c_key(env, links[i].param1),
                         to_c_key(env, links[i].param2), to_c_key(env, links[i].reference)});
  }
}

const TerminalConditionRows& terminal_condition_rows(const radicle_env& env, std::deque<std::string>& text,
                                                     std::deque<TerminalConditionRows>& rows,
                                                     const std::vector<fo4::CtdaCondition>& conditions,
                                                     const std::vector<fo4::forms::ConditionLinks>& links) {
  auto& out = rows.emplace_back();
  append_condition_rows(env, text, conditions, links, out.conditions, out.condition_links);
  return out;
}

template <typename Out, typename Body>
radicle_status decode_ui_holder(const radicle_env* env, const radicle_record* record, Out** out,
                                const char* what, Body&& body) {
  if (out != nullptr) *out = nullptr;
  return guarded(env, record, out, what, [&](FirstArgT<Body>& holder) -> radicle_status {
    try {
      const auto& ref = *to_ref(record);
      body(holder, env->value.plugin(ref.plugin), *ref.record);
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::UiRecordError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::forms::ComponentError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

// Requires: every property read goes through the OMOD DATA run rows, which refuse a miscounted payload.
void fill_omod_properties(const radicle_env* env,
                          const fo4::Plugin& plugin,
                          const fo4::Record& source,
                          OmodPropertiesHolder& holder) {
  const bool has_data = std::any_of(source.subrecords.begin(), source.subrecords.end(),
                                    [](const auto& sub) { return sub.signature == fo4::sig_data; });
  if (!has_data) {
    throw fo4::schema::ScalarError("OMOD record has no data subrecord");
  }
  const auto row = [](const char* leaf) {
    const auto field = fo4::schema::scalar_field_descriptor(std::string("OMOD\\Property") + leaf);
    if (!field) throw fo4::schema::ScalarError(std::string("missing OMOD property row ") + leaf);
    return *field;
  };
  const auto value_type = row("ValueType");
  const auto function_type = row("FunctionType");
  const auto property_id = row("Property");
  const auto value1 = row("Value1");
  const auto value2 = row("Value2");
  const auto step = row("Step");
  const auto bytes = [&]<std::size_t N>(const fo4::schema::ScalarFieldDescriptor& field,
                                       std::size_t index, std::integral_constant<std::size_t, N>) {
    const auto stored = fo4::record_scalar_bytes(source, field, index);
    if (!stored || stored->size() != N) {
      throw fo4::schema::ScalarError(std::string(field.path) + " is missing or the wrong width");
    }
    std::array<std::byte, N> fixed{};
    std::copy_n(stored->begin(), N, fixed.begin());
    return fixed;
  };
  constexpr std::integral_constant<std::size_t, 1> w1;
  constexpr std::integral_constant<std::size_t, 2> w2;
  constexpr std::integral_constant<std::size_t, 4> w4;
  const auto count = fo4::record_field_count(source, value_type);
  auto& view = holder.view;
  view.record = to_c_key(*env, source.form_key);
  holder.properties.reserve(count);
  const auto context = fo4::plugin_form_id_context(plugin);
  for (std::size_t index = 0; index < count; ++index) {
    radicle_omod_property_row out{};
    out.value_type = std::to_integer<std::uint8_t>(bytes(value_type, index, w1)[0]);
    out.function_type = std::to_integer<std::uint8_t>(bytes(function_type, index, w1)[0]);
    const auto id = bytes(property_id, index, w2);
    std::memcpy(&out.property, id.data(), sizeof(out.property));
    std::memcpy(out.value1, bytes(value1, index, w4).data(), 4);
    std::memcpy(out.value2, bytes(value2, index, w4).data(), 4);
    const auto step_bytes = bytes(step, index, w4);
    std::memcpy(&out.step, step_bytes.data(), sizeof(out.step));
    std::optional<fo4::FormKey> linked;
    if (out.value_type == 4 || out.value_type == 6) {
      std::uint32_t raw = 0;
      std::memcpy(&raw, out.value1, sizeof(raw));
      linked = fo4::resolve_plugin_form_id(fo4::RawFormId{raw}, context);
    }
    out.value1_form = to_c_key(*env, linked);
    holder.properties.push_back(out);
  }
  view.properties = data_or_null(holder.properties);
  view.property_count = holder.properties.size();
}

}  // namespace

extern "C" {

radicle_status radicle_record_form_links(const radicle_env* env,
                                         const radicle_record* record,
                                         radicle_form_links** out_links) {
  return decode_ui_holder(env, record, out_links, "unknown exception while reading form links",
                          [&](FormLinksHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto collection = fo4::collect_record_form_links(source, fo4::plugin_form_id_context(plugin),
                                                           fo4::plugin_type_lookup(plugin));
    h.links.reserve(collection.links.size());
    for (const auto& hit : collection.links) {
      radicle_form_link link{};
      const auto signature = hit.subrecord.to_string();
      std::memcpy(link.subrecord, signature.data(), 4);
      link.subrecord[4] = '\0';
      link.ordinal = hit.subrecord_ordinal;
      link.offset = hit.offset;
      link.raw_form_id = hit.raw.value();
      link.key = to_c_key(*env, hit.key);
      h.links.push_back(link);
    }
    h.view.links = data_or_null(h.links);
    h.view.link_count = h.links.size();
  });
}

void radicle_form_links_free(radicle_form_links* links) {
  clear_error();
  free_holder<FormLinksHolder>(links);
}

radicle_status radicle_constructible_object_decode(const radicle_env* env,
                                                   const radicle_record* record,
                                                   radicle_constructible_object** out_object) {
  return decode_ui_holder(env, record, out_object, "unknown exception while decoding COBJ",
                          [&](ConstructibleObjectHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_constructible_object(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    view.workbench_keyword = to_c_key(*env, data.workbench_keyword);
    view.created_object = to_c_key(*env, data.created_object);
    view.has_created_count = data.created_count ? 1 : 0;
    view.created_count = data.created_count.value_or(0);
    view.has_priority = data.priority ? 1 : 0;
    view.priority = data.priority.value_or(0);
    fill_text(h.text, data.description, view.description);
    for (const auto& keyword : data.category_keywords) h.keywords.push_back(to_c_key(*env, keyword));
    for (const auto& entry : data.components) {
      h.components.push_back(radicle_component_entry{to_c_key(*env, entry.component), entry.count});
    }
    view.category_keywords = data_or_null(h.keywords);
    view.category_keyword_count = h.keywords.size();
    view.components = data_or_null(h.components);
    view.component_count = h.components.size();
    append_condition_rows(*env, h.condition_text, data.conditions, data.condition_links, h.conditions,
                          h.condition_links);
    view.conditions = data_or_null(h.conditions);
    view.condition_links = data_or_null(h.condition_links);
    view.condition_count = h.conditions.size();
  });
}

void radicle_constructible_object_free(radicle_constructible_object* object) {
  clear_error();
  free_holder<ConstructibleObjectHolder>(object);
}

radicle_status radicle_perk_entry_points_decode(const radicle_env* env,
                                                const radicle_record* record,
                                                radicle_perk_entry_points_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding PERK entry points",
                          [&](PerkEntryPointsHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_perk_entry_points(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    for (const auto& source_effect : data.effects) {
      radicle_perk_entry_point_effect row{};
      row.rank = source_effect.rank;
      row.priority = source_effect.priority;
      row.entry_point = source_effect.entry_point;
      row.function = source_effect.function;
      row.has_parameter_type = source_effect.parameter_type ? 1 : 0;
      row.parameter_type = source_effect.parameter_type.value_or(0);
      row.has_value = source_effect.value ? 1 : 0;
      row.value = source_effect.value.value_or(0.0f);
      auto& tabs = h.tab_rows.emplace_back();
      for (const auto& source_tab : source_effect.tabs) {
        const auto& rows = terminal_condition_rows(*env, h.condition_text, h.condition_rows,
                                                   source_tab.conditions, source_tab.condition_links);
        tabs.push_back({source_tab.run_on, data_or_null(rows.conditions),
                        data_or_null(rows.condition_links), rows.conditions.size()});
      }
      row.tabs = data_or_null(tabs);
      row.tab_count = tabs.size();
      h.effects.push_back(row);
    }
    view.effects = data_or_null(h.effects);
    view.effect_count = h.effects.size();
  });
}

void radicle_perk_entry_points_free(radicle_perk_entry_points_info* info) {
  clear_error();
  free_holder<PerkEntryPointsHolder>(info);
}

radicle_status radicle_perk_entry_points_typed_decode(const radicle_env* env,
                                                      const radicle_record* record,
                                                      radicle_perk_entry_points_typed_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding PERK entry point values",
                          [&](PerkEntryPointsTypedHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_perk_entry_points(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    for (const auto& source_effect : data.effects) {
      radicle_perk_entry_point_effect_typed row{};
      row.function_type = source_effect.function_type;
      row.has_value_pair = source_effect.value_pair ? 1 : 0;
      row.value_pair_first = source_effect.value_pair ? source_effect.value_pair->first : 0.0f;
      row.value_pair_second = source_effect.value_pair ? source_effect.value_pair->second : 0.0f;
      row.form = to_c_key(*env, source_effect.form);
      row.has_actor_value = source_effect.actor_value ? 1 : 0;
      if (source_effect.actor_value) {
        row.actor_value = to_c_key(*env, source_effect.actor_value->first);
        row.actor_value_amount = source_effect.actor_value->second;
      }
      row.text = condition_string(h.text, source_effect.text);
      h.effects.push_back(row);
    }
    view.effects = data_or_null(h.effects);
    view.effect_count = h.effects.size();
  });
}

void radicle_perk_entry_points_typed_free(radicle_perk_entry_points_typed_info* info) {
  clear_error();
  free_holder<PerkEntryPointsTypedHolder>(info);
}

radicle_status radicle_omod_properties_decode(const radicle_env* env,
                                              const radicle_record* record,
                                              radicle_omod_properties_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding OMOD properties",
                          [&](OmodPropertiesHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    fill_omod_properties(env, plugin, source, h);
  });
}

void radicle_omod_properties_free(radicle_omod_properties_info* info) {
  clear_error();
  free_holder<OmodPropertiesHolder>(info);
}

radicle_status radicle_body_part_data_decode(const radicle_env* env,
                                             const radicle_record* record,
                                             radicle_body_part_data_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding BPTD",
                          [&](BodyPartDataHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_body_part_data(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    for (const auto& part : data.parts) {
      radicle_body_part_info row{};
      fill_text(h.text, part.name, row.name);
      row.part_node = h.text.keep(part.part_node);
      row.vats_target = h.text.keep(part.vats_target);
      if (part.data) {
        const auto& node = *part.data;
        row.has_data = 1;
        row.damage_mult = node.damage_mult;
        row.flags = node.flags;
        row.part_type = node.part_type;
        row.health_percent = node.health_percent;
        row.actor_value = to_c_key(*env, node.actor_value);
        row.to_hit_chance = node.to_hit_chance;
        row.explodable_explosion_chance = node.explodable_explosion_chance;
        row.non_lethal_dismemberment_chance = node.non_lethal_dismemberment_chance;
        row.geometry_segment_index = node.geometry_segment_index;
      }
      h.parts.push_back(row);
    }
    view.parts = data_or_null(h.parts);
    view.part_count = h.parts.size();
  });
}

void radicle_body_part_data_free(radicle_body_part_data_info* info) {
  clear_error();
  free_holder<BodyPartDataHolder>(info);
}

radicle_status radicle_terminal_decode(const radicle_env* env,
                                       const radicle_record* record,
                                       radicle_terminal_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding TERM",
                          [&](TerminalHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_terminal_info(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    fill_text(h.text, data.full_name, view.full_name);
    fill_text(h.text, data.header_text, view.header_text);
    fill_text(h.text, data.welcome_text, view.welcome_text);
    for (const auto& body : data.body_texts) {
      radicle_terminal_body_text item{};
      fill_text(h.text, body.text, item.text);
      item.condition_count = body.condition_count;
      const auto& rows = terminal_condition_rows(*env, h.condition_text, h.condition_rows,
                                                 body.conditions, body.condition_links);
      item.conditions = data_or_null(rows.conditions);
      item.condition_links = data_or_null(rows.condition_links);
      h.bodies.push_back(item);
    }
    for (const auto& source_item : data.menu_items) {
      radicle_terminal_menu_item item{};
      fill_text(h.text, source_item.item_text, item.item_text);
      fill_text(h.text, source_item.response_text, item.response_text);
      fill_text(h.text, source_item.display_text, item.display_text);
      item.has_type = source_item.type ? 1 : 0;
      item.type = source_item.type.value_or(0);
      item.has_item_id = source_item.item_id ? 1 : 0;
      item.item_id = source_item.item_id.value_or(0);
      item.image = h.text.keep(source_item.image);
      item.submenu = to_c_key(*env, source_item.submenu);
      item.condition_count = source_item.condition_count;
      const auto& rows = terminal_condition_rows(*env, h.condition_text, h.condition_rows,
                                                 source_item.conditions, source_item.condition_links);
      item.conditions = data_or_null(rows.conditions);
      item.condition_links = data_or_null(rows.condition_links);
      h.items.push_back(item);
    }
    for (const auto& tape : data.holotapes) {
      h.holotapes.push_back(radicle_terminal_holotape{to_c_key(*env, tape.holotape), tape.count});
    }
    view.body_texts = data_or_null(h.bodies);
    view.body_text_count = h.bodies.size();
    view.menu_items = data_or_null(h.items);
    view.menu_item_count = h.items.size();
    view.holotapes = data_or_null(h.holotapes);
    view.holotape_count = h.holotapes.size();
  });
}

void radicle_terminal_free(radicle_terminal_info* info) {
  clear_error();
  free_holder<TerminalHolder>(info);
}

radicle_status radicle_activator_decode(const radicle_env* env,
                                        const radicle_record* record,
                                        radicle_activator_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding ACTI",
                          [&](TextHolder<radicle_activator_info>& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_activator_info(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    fill_text(h.text, data.full_name, view.full_name);
    fill_text(h.text, data.activate_text, view.activate_text);
    view.has_flags = data.flags ? 1 : 0;
    view.flags = data.flags.value_or(0);
    view.interaction_keyword = to_c_key(*env, data.interaction_keyword);
    view.looping_sound = to_c_key(*env, data.looping_sound);
    view.activation_sound = to_c_key(*env, data.activation_sound);
    view.water_type = to_c_key(*env, data.water_type);
  });
}

void radicle_activator_free(radicle_activator_info* info) {
  clear_error();
  free_holder<TextHolder<radicle_activator_info>>(info);
}

radicle_status radicle_container_decode(const radicle_env* env,
                                        const radicle_record* record,
                                        radicle_container_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding CONT",
                          [&](ContainerHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_container_info(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    fill_text(h.text, data.full_name, view.full_name);
    view.has_data = data.flags ? 1 : 0;
    view.flags = data.flags.value_or(0);
    view.weight = data.weight.value_or(0.0f);
    h.items = to_c_items(*env, data.items);
    view.items = data_or_null(h.items);
    view.item_count = h.items.size();
    view.open_sound = to_c_key(*env, data.open_sound);
    view.close_sound = to_c_key(*env, data.close_sound);
    view.take_all_sound = to_c_key(*env, data.take_all_sound);
    view.filter_list = to_c_key(*env, data.filter_list);
  });
}

void radicle_container_free(radicle_container_info* info) {
  clear_error();
  free_holder<ContainerHolder>(info);
}

radicle_status radicle_door_decode(const radicle_env* env,
                                   const radicle_record* record,
                                   radicle_door_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding DOOR",
                          [&](DoorHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_door_info(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    fill_text(h.text, data.full_name, view.full_name);
    view.has_flags = data.flags ? 1 : 0;
    view.flags = data.flags.value_or(0);
    view.open_sound = to_c_key(*env, data.open_sound);
    view.close_sound = to_c_key(*env, data.close_sound);
    view.loop_sound = to_c_key(*env, data.loop_sound);
    fill_text(h.text, data.open_text, view.open_text);
    fill_text(h.text, data.close_text, view.close_text);
    for (const auto& destination : data.random_destinations) h.destinations.push_back(to_c_key(*env, destination));
    view.random_destinations = data_or_null(h.destinations);
    view.random_destination_count = h.destinations.size();
  });
}

void radicle_door_free(radicle_door_info* info) {
  clear_error();
  free_holder<DoorHolder>(info);
}

radicle_status radicle_furniture_decode(const radicle_env* env,
                                        const radicle_record* record,
                                        radicle_furniture_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding FURN",
                          [&](FurnitureHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_furniture_info(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    fill_text(h.text, data.full_name, view.full_name);
    fill_text(h.text, data.activate_text, view.activate_text);
    view.has_flags = data.flags ? 1 : 0;
    view.flags = data.flags.value_or(0);
    view.has_marker_flags = data.marker_flags ? 1 : 0;
    view.marker_flags = data.marker_flags.value_or(0);
    view.has_bench_type = data.bench_type ? 1 : 0;
    view.bench_type = data.bench_type.value_or(0);
    view.drinking_water_type = to_c_key(*env, data.drinking_water_type);
    view.associated_form = to_c_key(*env, data.associated_form);
    h.items = to_c_items(*env, data.items);
    for (const auto& marker : data.markers) {
      h.markers.push_back(radicle_furniture_marker{
          marker.index, static_cast<uint8_t>(marker.disabled_entry_points ? 1 : 0),
          marker.disabled_entry_points.value_or(0)});
    }
    for (const auto& entry : data.entry_points) {
      h.entry_points.push_back(radicle_furniture_entry_point{entry.anim_type, entry.entry_points});
    }
    for (const auto& params : data.marker_params) {
      radicle_furniture_marker_params row{};
      for (size_t axis = 0; axis < 3; ++axis) row.offset[axis] = params.offset[axis];
      row.rotation_z = params.rotation_z;
      row.keyword = to_c_key(*env, params.keyword);
      row.entry_types = params.entry_types;
      h.marker_params.push_back(row);
    }
    view.items = data_or_null(h.items);
    view.item_count = h.items.size();
    view.markers = data_or_null(h.markers);
    view.marker_count = h.markers.size();
    view.entry_points = data_or_null(h.entry_points);
    view.entry_point_count = h.entry_points.size();
    view.marker_params = data_or_null(h.marker_params);
    view.marker_param_count = h.marker_params.size();
    view.marker_model = data.marker_model.empty() ? nullptr : h.text.keep(std::string_view(data.marker_model));
  });
}

void radicle_furniture_free(radicle_furniture_info* info) {
  clear_error();
  free_holder<FurnitureHolder>(info);
}

radicle_status radicle_default_object_manager_decode(const radicle_env* env,
                                                     const radicle_record* record,
                                                     radicle_default_object_manager_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding DOBJ",
                          [&](DefaultObjectManagerHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_default_object_manager(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    h.entries.reserve(data.entries.size());
    for (const auto& entry : data.entries) {
      radicle_default_object_entry row{};
      const auto use = entry.use.view();
      for (std::size_t i = 0; i < 4; ++i) row.use[i] = use[i];
      row.use[4] = '\0';
      row.object = to_c_key(*env, entry.object);
      h.entries.push_back(row);
    }
    view.entries = data_or_null(h.entries);
    view.entry_count = h.entries.size();
  });
}

void radicle_default_object_manager_free(radicle_default_object_manager_info* info) {
  clear_error();
  free_holder<DefaultObjectManagerHolder>(info);
}

radicle_status radicle_default_object_manager_lookup(const radicle_default_object_manager_info* info,
                                                     const char* use,
                                                     radicle_form_key* out_object) {
  clear_error();
  if (out_object != nullptr) *out_object = radicle_form_key{nullptr, 0};
  if (info == nullptr || use == nullptr || out_object == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "null argument");
  }
  if (std::strlen(use) != 4) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "default object use signature must be 4 characters");
  }
  for (std::size_t i = 0; i < info->entry_count; ++i) {
    if (std::memcmp(info->entries[i].use, use, 4) == 0) {
      if (info->entries[i].object.plugin == nullptr) {
        return RADICLE_STATUS_NOT_FOUND;
      }
      *out_object = info->entries[i].object;
      return RADICLE_STATUS_OK;
    }
  }
  return RADICLE_STATUS_NOT_FOUND;
}

radicle_status radicle_idle_marker_decode(const radicle_env* env,
                                          const radicle_record* record,
                                          radicle_idle_marker_info** out_info) {
  return decode_ui_holder(env, record, out_info, "unknown exception while decoding IDLM",
                          [&](IdleMarkerHolder& h, const fo4::Plugin& plugin, const fo4::Record& source) {
    const auto data = fo4::forms::decode_idle_marker(plugin, source);
    auto& view = h.view;
    view.record = to_c_key(*env, data.key);
    if (data.bounds) {
      view.has_bounds = 1;
      view.bounds = radicle_object_bounds{
          data.bounds->min_x, data.bounds->min_y, data.bounds->min_z,
          data.bounds->max_x, data.bounds->max_y, data.bounds->max_z,
      };
    }
    if (data.model) view.model = h.text.keep(std::string_view(*data.model));
    view.has_flags = data.flags ? 1 : 0;
    view.flags = data.flags.value_or(0);
    view.has_animation_count = data.animation_count ? 1 : 0;
    view.animation_count = data.animation_count.value_or(0);
    view.has_idle_timer = data.idle_timer ? 1 : 0;
    view.idle_timer = data.idle_timer.value_or(0.0f);
    h.idles.reserve(data.idles.size());
    for (const auto& idle : data.idles) h.idles.push_back(to_c_key(*env, idle));
    h.keywords.reserve(data.keywords.size());
    for (const auto& kw : data.keywords) h.keywords.push_back(to_c_key(*env, kw));
    view.idles = data_or_null(h.idles);
    view.idle_count = h.idles.size();
    view.keywords = data_or_null(h.keywords);
    view.keyword_count = h.keywords.size();
  });
}

void radicle_idle_marker_free(radicle_idle_marker_info* info) {
  clear_error();
  free_holder<IdleMarkerHolder>(info);
}

radicle_status radicle_lock_info_read(const radicle_env* env,
                                      const radicle_record* record,
                                      radicle_lock_info* out_info) {
  if (out_info) *out_info = {};
  return guarded(env, record, out_info, "unknown exception while reading lock data",
                 [&](radicle_lock_info& view) -> radicle_status {
    const auto& ref = *to_ref(record);
    if (!fo4::env::is_placed_reference_signature(ref.record->header.signature)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a placed reference");
    }
    try {
      const auto placed = fo4::env::decode_placed_reference(env->value, ref);
      if (placed.lock) {
        view.has_lock_data = 1;
        view.level = placed.lock->level;
        view.kind = static_cast<radicle_lock_kind>(fo4::forms::classify_lock_level(placed.lock->level));
        view.key = to_c_key(*env, placed.lock->key);
        view.flags = placed.lock->flags;
        view.leveled_lock = (placed.lock->flags & k_leveled_lock_bit) != 0 ? 1 : 0;
      }
      return RADICLE_STATUS_OK;
    } catch (const fo4::env::WorldDecodeError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

}  // extern "C"
