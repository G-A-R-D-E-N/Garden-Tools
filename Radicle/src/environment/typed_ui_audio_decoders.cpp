#include "fo4/environment/ui_hud_barter_decoders.hpp"

#include "record_reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fo4::env {
namespace {

using detail::Reader;

constexpr std::uint8_t k_book_teaches_mask = 0x15u;
constexpr std::size_t k_imgs_enam_size = 56;
constexpr std::size_t k_imgs_hnam_size = 36;
constexpr std::size_t k_imgs_cnam_size = 12;
constexpr std::size_t k_imgs_tnam_size = 16;
constexpr std::size_t k_imgs_dnam_min_size = 12;
constexpr std::size_t k_imgs_dnam_sky_size = 16;
constexpr std::size_t k_imgs_dnam_full_size = 24;
constexpr std::size_t k_book_data_size = 8;
constexpr std::size_t k_book_dnam_size = 13;
constexpr std::size_t k_must_lnam_size = 12;
constexpr std::size_t k_revb_data_size = 14;
constexpr std::size_t k_weap_dnam_min_sound_size = 105;
constexpr std::size_t k_cams_data_min_size = 40;

std::int16_t read_i16(const Subrecord& sub, std::size_t offset) {
  std::int16_t value = 0;
  std::memcpy(&value, sub.data.data() + offset, sizeof(value));
  return value;
}

std::uint8_t read_u8(const Subrecord& sub, std::size_t offset) {
  return std::to_integer<std::uint8_t>(sub.data[offset]);
}

std::int8_t read_i8(const Subrecord& sub, std::size_t offset) {
  return static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub.data[offset]));
}

std::optional<FormKey> non_empty_link(FormKey key) {
  if (key.owner().empty()) return std::nullopt;
  return key;
}

std::optional<FormKey> optional_link(const Reader& reader, Signature sig) {
  const auto linked = reader.link(sig);
  if (!linked) return std::nullopt;
  return non_empty_link(*linked);
}

std::optional<FormKey> optional_link_at(const Reader& reader,
                                        const Subrecord& sub,
                                        std::size_t offset) {
  return non_empty_link(reader.link_at(sub, offset));
}

std::optional<std::string> optional_zstring(const Reader& reader, Signature sig) {
  const auto* sub = reader.unique(sig);
  if (sub == nullptr) return std::nullopt;
  const auto text = zstring_view(sub->data);
  if (!text) reader.fail(sig, "must be a NUL-terminated string");
  return std::string(*text);
}

std::optional<schema::LocalizedString> optional_lstring(const Environment& env,
                                                        const Reader& reader,
                                                        Signature sig) {
  const auto* sub = reader.unique(sig);
  if (sub == nullptr) return std::nullopt;
  try {
    return schema::read_localized_string(env.plugin(reader.ref().plugin),
                                         reader.ref().record->header.signature,
                                         sig,
                                         *sub);
  } catch (const std::exception& error) {
    reader.fail(sig, error.what());
  }
}

std::vector<CtdaCondition> read_conditions_safe(const Reader& reader) {
  try {
    return read_ctda_conditions(*reader.ref().record);
  } catch (const std::exception& error) {
    reader.fail(Signature::from_string("CTDA"), error.what());
  }
}

}  // namespace

ImageSpaceData decode_image_space(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("IMGS"));
  ImageSpaceData out;

  if (const auto* enam = reader.sized(Signature::from_string("ENAM"), k_imgs_enam_size);
      enam != nullptr) {
    ImageSpaceHdr hdr;
    hdr.eye_adapt_speed = Reader::f32(*enam, 0);
    hdr.tonemap_e = Reader::f32(*enam, 4);
    hdr.bloom_threshold = Reader::f32(*enam, 8);
    hdr.bloom_scale = Reader::f32(*enam, 12);
    hdr.auto_exposure_max = Reader::f32(*enam, 16);
    hdr.auto_exposure_min = hdr.auto_exposure_max;
    hdr.sunlight_scale = Reader::f32(*enam, 20);
    hdr.sky_scale = Reader::f32(*enam, 24);
    out.hdr = hdr;

    out.cinematic = ImageSpaceCinematic{
        Reader::f32(*enam, 28),
        Reader::f32(*enam, 32),
        Reader::f32(*enam, 36),
    };
    out.tint = ImageSpaceTint{
        Reader::f32(*enam, 40),
        Reader::f32(*enam, 44),
        Reader::f32(*enam, 48),
        Reader::f32(*enam, 52),
    };
  }

  if (const auto* hnam = reader.sized(Signature::from_string("HNAM"), k_imgs_hnam_size);
      hnam != nullptr) {
    out.hdr = ImageSpaceHdr{
        Reader::f32(*hnam, 0),
        Reader::f32(*hnam, 4),
        Reader::f32(*hnam, 8),
        Reader::f32(*hnam, 12),
        Reader::f32(*hnam, 16),
        Reader::f32(*hnam, 20),
        Reader::f32(*hnam, 24),
        Reader::f32(*hnam, 28),
        Reader::f32(*hnam, 32),
    };
  }

  if (const auto* cnam = reader.sized(Signature::from_string("CNAM"), k_imgs_cnam_size);
      cnam != nullptr) {
    out.cinematic = ImageSpaceCinematic{
        Reader::f32(*cnam, 0),
        Reader::f32(*cnam, 4),
        Reader::f32(*cnam, 8),
    };
  }

  if (const auto* tnam = reader.sized(Signature::from_string("TNAM"), k_imgs_tnam_size);
      tnam != nullptr) {
    out.tint = ImageSpaceTint{
        Reader::f32(*tnam, 0),
        Reader::f32(*tnam, 4),
        Reader::f32(*tnam, 8),
        Reader::f32(*tnam, 12),
    };
  }

  if (const auto* dnam = reader.unique(Signature::from_string("DNAM")); dnam != nullptr) {
    const auto sz = dnam->data.size();
    if (sz != k_imgs_dnam_min_size && sz != k_imgs_dnam_sky_size && sz != k_imgs_dnam_full_size) {
      reader.fail(Signature::from_string("DNAM"), "must be 12, 16, or 24 bytes");
    }
    ImageSpaceDof dof;
    dof.strength = Reader::f32(*dnam, 0);
    dof.distance = Reader::f32(*dnam, 4);
    dof.range = Reader::f32(*dnam, 8);
    if (sz >= k_imgs_dnam_sky_size) {
      dof.sky_blur_radius = Reader::u16(*dnam, 14);
    }
    if (sz >= k_imgs_dnam_full_size) {
      dof.vignette_radius = Reader::f32(*dnam, 16);
      dof.vignette_strength = Reader::f32(*dnam, 20);
    }
    out.dof = dof;
  }

  out.lut = optional_zstring(reader, Signature::from_string("TX00"));
  return out;
}

BookData decode_book(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("BOOK"));
  BookData out;
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  out.description = optional_lstring(env, reader, Signature::from_string("DESC"));
  out.short_description = optional_lstring(env, reader, Signature::from_string("CNAM"));

  if (const auto* data = reader.sized(Signature::from_string("DATA"), k_book_data_size);
      data != nullptr) {
    out.value = Reader::u32(*data, 0);
    out.weight = Reader::f32(*data, 4);
  }

  if (const auto* dnam = reader.sized(Signature::from_string("DNAM"), k_book_dnam_size);
      dnam != nullptr) {
    const auto flags = read_u8(*dnam, 0);
    const auto raw_teaches = Reader::u32(*dnam, 1);
    out.flags = flags;
    out.teaches_raw = raw_teaches;
    if ((flags & k_book_teaches_mask) != 0u) {
      out.teaches_form = optional_link_at(reader, *dnam, 1);
    }
    out.text_offset_x = Reader::u32(*dnam, 5);
    out.text_offset_y = Reader::u32(*dnam, 9);
  }

  out.model = optional_zstring(reader, Signature::from_string("MODL"));
  out.inventory_art = optional_link(reader, Signature::from_string("INAM"));
  out.featured_item_message = optional_link(reader, Signature::from_string("FIMD"));
  out.pickup_sound = optional_link(reader, Signature::from_string("YNAM"));
  out.putdown_sound = optional_link(reader, Signature::from_string("ZNAM"));
  out.icon = optional_zstring(reader, Signature::from_string("ICON"));
  out.message_icon = optional_zstring(reader, Signature::from_string("MICO"));
  return out;
}

LoadingScreenData decode_loading_screen(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("LSCR"));
  LoadingScreenData out;
  out.description = optional_lstring(env, reader, Signature::from_string("DESC"));
  out.loading_screen_nif = optional_link(reader, Signature::from_string("NNAM"));
  out.transform = optional_link(reader, Signature::from_string("TNAM"));

  if (const auto* onam = reader.sized(Signature::from_string("ONAM"), 4); onam != nullptr) {
    out.rotation_limits = std::array<std::int16_t, 2>{read_i16(*onam, 0), read_i16(*onam, 2)};
  }
  if (const auto* znam = reader.sized(Signature::from_string("ZNAM"), 8); znam != nullptr) {
    out.zoom_limits = std::array<float, 2>{Reader::f32(*znam, 0), Reader::f32(*znam, 4)};
  }
  out.camera_path = optional_zstring(reader, Signature::from_string("MOD2"));

  if (const auto* rnam = reader.unique(Signature::from_string("RNAM")); rnam != nullptr) {
    if (rnam->data.size() == 6) {
      out.rotation = std::array<float, 3>{
          static_cast<float>(read_i16(*rnam, 0)),
          static_cast<float>(read_i16(*rnam, 2)),
          static_cast<float>(read_i16(*rnam, 4)),
      };
    } else if (rnam->data.size() == 12) {
      out.rotation = reader.vec3(*rnam, 0);
    } else {
      reader.fail(Signature::from_string("RNAM"), "must be 6 or 12 bytes");
    }
  }
  if (const auto* xnam = reader.sized(Signature::from_string("XNAM"), 12); xnam != nullptr) {
    out.offset = reader.vec3(*xnam, 0);
  }
  out.scale = reader.f32(Signature::from_string("SNAM"));
  out.conditions = read_conditions_safe(reader);
  return out;
}

MessageData decode_message(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("MESG"));
  MessageData out;
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  out.description = optional_lstring(env, reader, Signature::from_string("DESC"));
  out.short_title = optional_lstring(env, reader, Signature::from_string("NNAM"));

  if (const auto* inam = reader.sized(Signature::from_string("INAM"), 4); inam != nullptr) {
    out.icon_index = Reader::u32(*inam, 0);
  }
  out.owner_quest = optional_link(reader, Signature::from_string("QNAM"));
  if (const auto* dnam = reader.sized(Signature::from_string("DNAM"), 4); dnam != nullptr) {
    out.flags = Reader::u32(*dnam, 0);
  }
  if (const auto* tnam = reader.sized(Signature::from_string("TNAM"), 4); tnam != nullptr) {
    out.display_time = Reader::u32(*tnam, 0);
  }
  out.swf = optional_zstring(reader, Signature::from_string("SNAM"));

  const auto& record = *ref.record;
  const auto& plugin = env.plugin(ref.plugin);
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != fo4::sig_itxt) continue;
    std::size_t next_itxt = i + 1;
    while (next_itxt < record.subrecords.size() &&
           record.subrecords[next_itxt].signature != fo4::sig_itxt) {
      ++next_itxt;
    }
    MessageButtonData button;
    try {
      button.text = schema::read_localized_string(
          plugin, record.header.signature, fo4::sig_itxt, record.subrecords[i]);
      button.conditions = read_ctda_conditions_in(record, i + 1, next_itxt);
    } catch (const std::exception& error) {
      reader.fail(fo4::sig_itxt, error.what());
    }
    out.buttons.push_back(std::move(button));
  }
  return out;
}

SoundCategoryData decode_sound_category(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("SNCT"));
  SoundCategoryData out;
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  if (const auto* fnam = reader.sized(Signature::from_string("FNAM"), 4); fnam != nullptr) {
    out.flags = Reader::u32(*fnam, 0);
  }
  out.parent_category = optional_link(reader, Signature::from_string("PNAM"));
  out.menu_slider_category = optional_link(reader, Signature::from_string("ONAM"));
  if (const auto* vnam = reader.sized(Signature::from_string("VNAM"), 2); vnam != nullptr) {
    out.static_volume_raw = Reader::u16(*vnam, 0);
  }
  if (const auto* unam = reader.sized(Signature::from_string("UNAM"), 2); unam != nullptr) {
    out.default_menu_value_raw = Reader::u16(*unam, 0);
  }
  out.min_frequency_multiplier = reader.f32(Signature::from_string("MNAM"));
  out.sidechain_target_multiplier = reader.f32(Signature::from_string("CNAM"));
  return out;
}

MusicTrackData decode_music_track(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("MUST"));
  MusicTrackData out;
  if (const auto* cnam = reader.sized(Signature::from_string("CNAM"), 4); cnam != nullptr) {
    out.track_type = Reader::u32(*cnam, 0);
  }
  out.duration = reader.f32(Signature::from_string("FLTV"));
  out.fade_out = reader.f32(Signature::from_string("DNAM"));
  out.track_file = optional_zstring(reader, Signature::from_string("ANAM"));
  out.finale_file = optional_zstring(reader, Signature::from_string("BNAM"));
  if (const auto* lnam = reader.sized(Signature::from_string("LNAM"), k_must_lnam_size);
      lnam != nullptr) {
    out.loop = MusicTrackLoop{
        Reader::f32(*lnam, 0),
        Reader::f32(*lnam, 4),
        Reader::u32(*lnam, 8),
    };
  }
  if (const auto* fnam = reader.unique(Signature::from_string("FNAM")); fnam != nullptr) {
    if (fnam->data.size() % 4 != 0) {
      reader.fail(Signature::from_string("FNAM"), "must be a multiple of 4 bytes");
    }
    const std::size_t count = fnam->data.size() / 4;
    out.cue_points.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      out.cue_points.push_back(Reader::f32(*fnam, i * 4));
    }
  }
  if (const auto* snam = reader.unique(Signature::from_string("SNAM")); snam != nullptr) {
    if (snam->data.size() % 4 != 0) {
      reader.fail(Signature::from_string("SNAM"), "must be a multiple of 4 bytes");
    }
    const std::size_t count = snam->data.size() / 4;
    out.subtracks.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      if (auto key = optional_link_at(reader, *snam, i * 4); key.has_value()) {
        out.subtracks.push_back(std::move(*key));
      }
    }
  }
  out.conditions = read_conditions_safe(reader);
  return out;
}

ReverbData decode_reverb(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("REVB"));
  ReverbData out;
  if (const auto* data = reader.sized(Signature::from_string("DATA"), k_revb_data_size);
      data != nullptr) {
    out.has_data = true;
    out.decay_time = Reader::u16(*data, 0);
    out.hf_reference = Reader::u16(*data, 2);
    out.room_filter = read_i8(*data, 4);
    out.room_hf_filter = read_i8(*data, 5);
    out.reflections = read_i8(*data, 6);
    out.reverb_amp = read_i8(*data, 7);
    out.decay_hf_ratio = read_u8(*data, 8);
    out.reflect_delay = read_u8(*data, 9);
    out.reverb_delay = read_u8(*data, 10);
    out.diffusion = read_u8(*data, 11);
    out.density = read_u8(*data, 12);
    out.unknown = read_u8(*data, 13);
  }
  if (const auto* anam = reader.sized(Signature::from_string("ANAM"), 4); anam != nullptr) {
    out.reverb_class = Reader::u32(*anam, 0);
  }
  return out;
}

AcousticSpaceData decode_acoustic_space(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("ASPC"));
  AcousticSpaceData out;
  out.looping_sound = optional_link(reader, Signature::from_string("SNAM"));
  out.region_sound = optional_link(reader, Signature::from_string("RDAT"));
  out.reverb = optional_link(reader, Signature::from_string("BNAM"));
  if (const auto* xtri = reader.sized(Signature::from_string("XTRI"), 1); xtri != nullptr) {
    out.is_interior = read_u8(*xtri, 0);
  }
  if (const auto* wnam = reader.sized(Signature::from_string("WNAM"), 2); wnam != nullptr) {
    out.weather_attenuation = Reader::u16(*wnam, 0);
  }
  return out;
}

WeaponSoundsData decode_weapon_sounds(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("WEAP"));
  WeaponSoundsData out;
  if (const auto* dnam = reader.unique(Signature::from_string("DNAM")); dnam != nullptr) {
    if (dnam->data.size() < k_weap_dnam_min_sound_size) {
      reader.fail(Signature::from_string("DNAM"), "must be at least 105 bytes");
    }
    const auto version = ref.record->header.form_version;
    if (version < 87) reader.fail(Signature::from_string("DNAM"), "is older than form version 87");
    out.sound_level = Reader::u32(*dnam, 69);
    out.attack_3d = optional_link_at(reader, *dnam, 73);
    out.attack_2d = optional_link_at(reader, *dnam, 77);
    out.attack_loop = optional_link_at(reader, *dnam, 81);
    out.attack_fail = optional_link_at(reader, *dnam, 85);
    out.idle = optional_link_at(reader, *dnam, 89);
    out.equip = optional_link_at(reader, *dnam, 93);
    out.unequip = optional_link_at(reader, *dnam, 97);
    if (version >= 123) out.fast_equip = optional_link_at(reader, *dnam, 101);
  }
  out.pickup = optional_link(reader, Signature::from_string("YNAM"));
  out.putdown = optional_link(reader, Signature::from_string("ZNAM"));
  out.animation_sound = optional_link(reader, Signature::from_string("STCP"));
  return out;
}

CameraShotData decode_camera_shot(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("CAMS"));
  CameraShotData out;
  out.model = optional_zstring(reader, Signature::from_string("MODL"));
  out.image_space_modifier = optional_link(reader, Signature::from_string("MNAM"));
  if (const auto* data = reader.unique(Signature::from_string("DATA")); data != nullptr) {
    const auto sz = data->data.size();
    if (sz < k_cams_data_min_size) {
      reader.fail(Signature::from_string("DATA"), "must be at least 40 bytes");
    }
    out.has_data = true;
    out.action = Reader::u32(*data, 0);
    out.location = Reader::u32(*data, 4);
    out.target = Reader::u32(*data, 8);
    out.flags = Reader::u32(*data, 12);
    out.player_time_multiplier = Reader::f32(*data, 16);
    out.target_time_multiplier = Reader::f32(*data, 20);
    out.global_time_multiplier = Reader::f32(*data, 24);
    out.max_time = Reader::f32(*data, 28);
    out.min_time = Reader::f32(*data, 32);
    out.target_percent_between_actors = Reader::f32(*data, 36);
    if (sz >= 44) out.near_target_distance = Reader::f32(*data, 40);
    if (sz >= 52) {
      out.location_spring = Reader::f32(*data, 44);
      out.target_spring = Reader::f32(*data, 48);
    }
    if (sz >= 64) {
      out.rotation_offset = reader.vec3(*data, 52);
    }
  }
  out.conditions = read_conditions_safe(reader);
  return out;
}

CameraPathData decode_camera_path(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("CPTH"));
  CameraPathData out;
  if (const auto* anam = reader.sized(Signature::from_string("ANAM"), 8); anam != nullptr) {
    out.parent = optional_link_at(reader, *anam, 0);
    out.previous = optional_link_at(reader, *anam, 4);
  }
  if (const auto* data = reader.sized(Signature::from_string("DATA"), 1); data != nullptr) {
    out.flags = read_u8(*data, 0);
  }
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != fo4::sig_snam) continue;
    if (sub.data.size() != 4) {
      reader.fail(fo4::sig_snam, "must be 4 bytes");
    }
    if (auto shot = optional_link_at(reader, sub, 0); shot.has_value()) {
      out.camera_shots.push_back(std::move(*shot));
    }
  }
  out.conditions = read_conditions_safe(reader);
  return out;
}

}  // namespace fo4::env
