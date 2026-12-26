#include "fo4/forms/typed_rpg.hpp"
#include "form_io.hpp"

#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::uint32_t k_omod_legendary_flag = 1u << 4;

template <typename T>
T read_at(const Record& rec, const Subrecord& sub, std::size_t off) {
  return fio::read_at<T, TypedRpgError>(rec, sub, off);
}

void require_exact(const Record& rec, const Subrecord& sub, std::string_view label, std::size_t n) {
  if (sub.data.size() != n) {
    throw TypedRpgError(rec.form_key.to_string() + " " + std::string{label} + " must be " +
                        std::to_string(n) + " bytes");
  }
}

schema::LocalizedString read_localized_text(const Plugin& plugin, const Record& rec, const Subrecord& sub) {
  schema::LocalizedString result;
  if (plugin.header.tes4_flags.is_localized()) {
    if (sub.data.size() == 4) {
      result.id = read_at<std::uint32_t>(rec, sub, 0);
    }
    else {
      result.raw_id = sub.data;
    }
    return result;
  }
  result.text = fio::read_zstring_strict<TypedRpgError>(rec, sub);
  return result;
}

std::optional<FormKey> resolve_opt(const env::Environment& env, const env::RecordRef& ref,
                                   const Subrecord& sub, std::size_t off) {
  const RawFormId raw{read_at<std::uint32_t>(*ref.record, sub, off)};
  try {
    const auto key = env.resolve_link(ref, raw);
    return key.owner().empty() ? std::nullopt : std::optional<FormKey>{key};
  } catch (const FormIdError& error) {
    throw TypedRpgError(ref.record->form_key.to_string() + " " + sub.signature.to_string() + ": " + error.what());
  }
}

std::vector<FormKey> read_packed_formids(const env::Environment& env, const env::RecordRef& ref, const Subrecord& sub) {
  if (sub.data.size() % 4 != 0) {
    throw TypedRpgError(ref.record->form_key.to_string() + " " + sub.signature.to_string() +
                        " size must be a multiple of 4 bytes");
  }
  std::vector<FormKey> out;
  out.reserve(sub.data.size() / 4);
  for (std::size_t o = 0; o < sub.data.size(); o += 4) {
    if (auto k = resolve_opt(env, ref, sub, o)) {
      out.push_back(std::move(*k));
    }
  }
  return out;
}

GameSettingKind classify_gmst_kind(std::string_view edid) noexcept {
  if (edid.empty()) {
    return GameSettingKind::integer;
  }
  switch (std::tolower(static_cast<unsigned char>(edid.front()))) {
    case 'f': return GameSettingKind::floating;
    case 'b': return GameSettingKind::boolean;
    case 's': return GameSettingKind::string;
    default: return GameSettingKind::integer;
  }
}

void decode_mgef_data(const env::Environment& env, const env::RecordRef& ref, const Subrecord& sub,
                      MagicEffectBodyInfo& info) {
  const auto& rec = *ref.record;
  require_exact(rec, sub, "MGEF DATA", 152);
  const auto u32 = [&](std::size_t o) { return read_at<std::uint32_t>(rec, sub, o); };
  const auto f32 = [&](std::size_t o) { return read_at<float>(rec, sub, o); };
  const auto lnk = [&](std::size_t o) { return resolve_opt(env, ref, sub, o); };
  info.has_data = true;
  info.flags = u32(0);
  info.base_cost = f32(4);
  info.associated_item_raw = u32(8);
  info.magic_skill = read_at<std::int32_t>(rec, sub, 12);
  info.resist_value = lnk(16);
  info.counter_effect_count = u32(20);
  info.casting_light = lnk(24);
  info.taper_weight = f32(28);
  info.hit_shader = lnk(32);
  info.enchant_shader = lnk(36);
  info.minimum_skill_level = u32(40);
  info.spellmaking_area = u32(44);
  info.spellmaking_casting_time = f32(48);
  info.taper_curve = f32(52);
  info.taper_duration = f32(56);
  info.second_av_weight = f32(60);
  info.archetype = u32(64);
  if (const auto off = mgef_assoc_item_formid_offsets(rec, sub); off && !off->empty()) {
    info.associated_item = lnk(off->front());
  }
  info.actor_value = lnk(68);
  info.projectile = lnk(72);
  info.explosion = lnk(76);
  info.casting_type = u32(80);
  info.delivery = u32(84);
  info.second_actor_value = lnk(88);
  info.casting_art = lnk(92);
  info.hit_effect_art = lnk(96);
  info.impact_data = lnk(100);
  info.skill_usage_multiplier = f32(104);
  info.dual_casting_art = lnk(108);
  info.dual_casting_scale = f32(112);
  info.enchant_art = lnk(116);
  info.hit_visuals = lnk(120);
  info.enchant_visuals = lnk(124);
  info.equip_ability = lnk(128);
  info.image_space_modifier = lnk(132);
  info.perk_to_apply = lnk(136);
  info.casting_sound_level = u32(140);
  info.script_effect_ai_score = f32(144);
  info.script_effect_ai_delay_time = f32(148);
}

}  // namespace

GameSettingInfo decode_game_setting(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  fio::require_decodable_sig<TypedRpgError>(rec, fo4::sig("GMST"));
  const auto& plugin = env.plugin(record.plugin);
  GameSettingInfo info;
  info.record = rec.form_key;
  const Subrecord* data_sub = nullptr;
  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = fio::read_zstring_strict<TypedRpgError>(rec, sub);
    }
    else if (sub.signature == sig_data) {
      data_sub = &sub;
    }
  }
  info.kind = classify_gmst_kind(info.editor_id);
  if (data_sub == nullptr) {
    return info;
  }
  info.has_data = true;
  switch (info.kind) {
    case GameSettingKind::integer:
      require_exact(rec, *data_sub, "GMST integer DATA", 4);
      info.int_value = read_at<std::int32_t>(rec, *data_sub, 0);
      break;
    case GameSettingKind::floating:
      require_exact(rec, *data_sub, "GMST float DATA", 4);
      info.float_value = read_at<float>(rec, *data_sub, 0);
      break;
    case GameSettingKind::boolean:
      require_exact(rec, *data_sub, "GMST boolean DATA", 4);
      info.bool_value = read_at<std::uint32_t>(rec, *data_sub, 0) != 0u;
      break;
    case GameSettingKind::string:
      info.string_value = read_localized_text(plugin, rec, *data_sub);
      break;
  }
  return info;
}

std::optional<GameSettingInfo> lookup_game_setting(const env::Environment& env, std::string_view editor_id) {
  if (editor_id.empty()) {
    return std::nullopt;
  }
  const auto* ref = env.find_by_editor_id(editor_id, fo4::sig("GMST"));
  if (ref == nullptr) {
    return std::nullopt;
  }
  const auto* w = env.winner(ref->record->form_key);
  if (w == nullptr || w->record->header.flags.is_deleted() || w->record->header.signature != fo4::sig("GMST")) {
    return std::nullopt;
  }
  return decode_game_setting(env, *w);
}

MagicEffectBodyInfo decode_magic_effect(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  fio::require_decodable_sig<TypedRpgError>(rec, fo4::sig("MGEF"));
  const auto& plugin = env.plugin(record.plugin);
  MagicEffectBodyInfo info;
  info.record = rec.form_key;
  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = fio::read_zstring_strict<TypedRpgError>(rec, sub);
    }
    else if (sub.signature == sig_full) {
      info.full_name = read_localized_text(plugin, rec, sub);
    }
    else if (sub.signature == sig_dnam) {
      info.description = read_localized_text(plugin, rec, sub);
    }
    else if (sub.signature == sig_kwda) {
      info.keywords = read_packed_formids(env, record, sub);
    }
    else if (sub.signature == sig_data) {
      decode_mgef_data(env, record, sub, info);
    }
  }
  return info;
}

ArmorResistanceInfo decode_armor_resistance(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  fio::require_decodable_sig<TypedRpgError>(rec, fo4::sig("ARMO"));
  ArmorResistanceInfo info;
  info.record = rec.form_key;
  bool has_fnam = false;
  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = fio::read_zstring_strict<TypedRpgError>(rec, sub);
    } else if (sub.signature == sig_data) {
      require_exact(rec, sub, "ARMO DATA", 12);
      info.has_data = true;
      info.value = read_at<std::int32_t>(rec, sub, 0);
      info.weight = read_at<float>(rec, sub, 4);
      info.health = read_at<std::uint32_t>(rec, sub, 8);
    } else if (sub.signature == sig_fnam) {
      require_exact(rec, sub, "ARMO FNAM", 8);
      has_fnam = info.has_armor_rating = true;
      info.armor_rating = read_at<std::uint16_t>(rec, sub, 0);
      info.base_addon_index = read_at<std::uint16_t>(rec, sub, 2);
      info.stagger_rating = read_at<std::uint8_t>(rec, sub, 4);
    } else if (sub.signature == sig_dnam && !has_fnam) {
      require_exact(rec, sub, "ARMO DNAM", 4);
      info.has_armor_rating = true;
      info.armor_rating = read_at<std::uint32_t>(rec, sub, 0);
    } else if (sub.signature == fo4::sig("BOD2")) {
      if (sub.data.size() < 4) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO BOD2 must be at least 4 bytes");
      }
      info.has_biped_flags = true;
      info.biped_slot_flags = read_at<std::uint32_t>(rec, sub, 0);
    } else if (sub.signature == fo4::sig("INRD")) {
      require_exact(rec, sub, "ARMO INRD", 4);
      info.instance_naming = resolve_opt(env, record, sub, 0);
    } else if (sub.signature == fo4::sig("DAMA")) {
      if (sub.data.size() % 8 != 0) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO DAMA size must be a multiple of 8 bytes");
      }
      for (std::size_t o = 0; o < sub.data.size(); o += 8) {
        const auto dmg = resolve_opt(env, record, sub, o).value_or(FormKey{});
        info.resistances.push_back(ArmorResistanceEntry{dmg, read_at<std::uint32_t>(rec, sub, o + 4)});
      }
    } else if (sub.signature == sig_kwda) {
      info.keywords = read_packed_formids(env, record, sub);
    }
  }
  return info;
}

std::optional<FormKey> resolve_damage_type_actor_value(const env::Environment& env, const env::RecordRef& record) {
  constexpr std::uint16_t k_link_form_version = 78;
  constexpr std::uint32_t k_hardcoded_avif_base = 0x2BC;
  constexpr std::uint32_t k_max_local_id = 0xFFFFFF;
  const auto& rec = *record.record;
  fio::require_decodable_sig<TypedRpgError>(rec, fo4::sig("DMGT"));
  const auto* dnam = find_subrecord(rec, sig_dnam);
  if (dnam == nullptr) return std::nullopt;
  const bool link = rec.header.form_version >= k_link_form_version;
  if (dnam->data.size() < (link ? 8U : 4U))
    throw TypedRpgError(rec.form_key.to_string() + " DMGT DNAM is shorter than one entry");
  std::optional<FormKey> target;
  if (link) {
    target = resolve_opt(env, record, *dnam, 0);
  } else if (const auto index = read_at<std::uint32_t>(rec, *dnam, 0); index <= k_max_local_id - k_hardcoded_avif_base) {
    target = FormKey{PluginKey::from_filename("Fallout4.esm"), LocalFormId{k_hardcoded_avif_base + index}};
  }
  if (!target) return std::nullopt;
  const auto* avif = env.winner(*target);
  if (avif == nullptr || avif->record->header.flags.is_deleted() || avif->record->header.signature != fo4::sig("AVIF"))
    return std::nullopt;
  return avif->record->form_key;
}

InstanceNamingInfo decode_instance_naming_rules(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  fio::require_decodable_sig<TypedRpgError>(rec, fo4::sig("INNR"));
  const auto& plugin = env.plugin(record.plugin);
  InstanceNamingInfo info;
  info.record = rec.form_key;
  const auto require_rule = [&](std::string_view tag) -> InstanceNamingRule& {
    if (info.rulesets.empty() || info.rulesets.back().rules.empty()) {
      throw TypedRpgError(rec.form_key.to_string() + " INNR " + std::string{tag} + " appears before WNAM");
    }
    return info.rulesets.back().rules.back();
  };
  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) { info.editor_id = fio::read_zstring_strict<TypedRpgError>(rec, sub);
    } else if (sub.signature == sig_unam) {
      require_exact(rec, sub, "INNR UNAM", 4);
      info.has_target = true;
      info.target = read_at<std::uint32_t>(rec, sub, 0);
    } else if (sub.signature == sig_vnam) {
      require_exact(rec, sub, "INNR VNAM", 4);
      info.rulesets.push_back({read_at<std::uint32_t>(rec, sub, 0), {}});
    } else if (sub.signature == sig_wnam) {
      if (info.rulesets.empty()) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR WNAM appears before VNAM");
      }
      InstanceNamingRule r;
      r.text = read_localized_text(plugin, rec, sub);
      info.rulesets.back().rules.push_back(std::move(r));
    } else if (sub.signature == sig_ksiz) {
      (void)require_rule("KSIZ");
      require_exact(rec, sub, "INNR KSIZ", 4);
    } else if (sub.signature == sig_kwda) {
      require_rule("KWDA").keywords = read_packed_formids(env, record, sub);
    } else if (sub.signature == sig_xnam) {
      auto& r = require_rule("XNAM");
      require_exact(rec, sub, "INNR XNAM", 6);
      r.has_property = true;
      r.property_value = read_at<float>(rec, sub, 0);
      r.property_target = read_at<std::uint8_t>(rec, sub, 4);
      r.property_operator = read_at<std::uint8_t>(rec, sub, 5);
    } else if (sub.signature == fo4::sig("YNAM")) {
      auto& r = require_rule("YNAM");
      require_exact(rec, sub, "INNR YNAM", 2);
      r.has_name_index = true;
      r.name_index = read_at<std::uint16_t>(rec, sub, 0);
    }
  }
  return info;
}

LegendaryModInfo decode_legendary_mod_info(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  fio::require_decodable_sig<TypedRpgError>(rec, fo4::sig("OMOD"));
  const auto& plugin = env.plugin(record.plugin);
  LegendaryModInfo info;
  info.record = rec.form_key;
  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = fio::read_zstring_strict<TypedRpgError>(rec, sub);
    }
    else if (sub.signature == sig_full) {
      info.full_name = read_localized_text(plugin, rec, sub);
    }
    else if (sub.signature == sig_desc) {
      info.description = read_localized_text(plugin, rec, sub);
    }
    else if (sub.signature == sig_data) {
      const auto layout = omod_data_layout(rec.header.form_version);
      const auto minimum = layout.attach_point + 8;
      if (sub.data.size() < minimum) {
        throw TypedRpgError(rec.form_key.to_string() + " OMOD DATA must be at least " + std::to_string(minimum) +
                            " bytes");
      }
      info.has_data = true;
      if (layout.counts) {
        info.include_count = read_at<std::uint32_t>(rec, sub, *layout.counts);
        info.property_count = read_at<std::uint32_t>(rec, sub, *layout.counts + 4);
      }
      if (layout.form_type) info.form_type = read_at<std::uint32_t>(rec, sub, *layout.form_type);
      if (layout.max_rank) info.max_rank = read_at<std::uint8_t>(rec, sub, *layout.max_rank);
      if (layout.level_tier) info.level_tier_scaled_offset = read_at<std::uint8_t>(rec, sub, *layout.level_tier);
      info.attach_point = resolve_opt(env, record, sub, layout.attach_point);
    } else if (sub.signature == sig_lnam) {
      require_exact(rec, sub, "OMOD LNAM", 4);
      info.loose_mod = resolve_opt(env, record, sub, 0);
    } else if (sub.signature == sig_mnam) {
      info.target_keywords = read_packed_formids(env, record, sub);
    }
    else if (sub.signature == sig_fnam) {
      info.filter_keywords = read_packed_formids(env, record, sub);
    }
  }
  info.is_legendary = rec.header.flags.test(k_omod_legendary_flag);
  return info;
}

}  // namespace fo4::forms
