#include "fo4/hkx/packfile.hpp"
#include "fo4/core/error.hpp"
#include <array>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/hkx/layout.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <system_error>

namespace fo4::hkx {
namespace {

constexpr std::array<std::uint8_t, 8> k_magic{0x1E, 0x0D, 0xB0, 0xCA, 0xCE, 0xFA, 0x11, 0xD0};
constexpr std::int64_t k_tag_file_info = 1, k_tag_class = 2, k_tag_object = 3, k_tag_remembered = 4, k_tag_end = 7;
constexpr std::int64_t k_version = 5;
constexpr std::int64_t k_void = 0, k_byte = 1, k_int = 2, k_real = 3, k_vec4 = 4, k_vec16 = 7, k_object = 8,
                       k_struct = 9, k_string = 10;
constexpr std::int64_t k_array = 0x10, k_tuple = 0x20, k_base = 0x0F;
constexpr int k_max_depth = 16;

[[noreturn]] void bad(const std::string& why) { throw fo4::parse_error(0, "Havok tagfile: " + why); }

struct Member {
  std::string name;
  std::int64_t kind{0};
  std::size_t tuple{0};
  std::string class_name;
};

struct Class {
  std::string name;
  std::vector<Member> members;
};

// Invariant: a struct or object keeps names[i] for items[i]; an array keeps items only.
struct Value {
  std::int64_t integer{0};
  float real{0.0f};
  std::vector<std::string> names;
  std::vector<Value> items;

  const Value* find(std::string_view name) const {
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (names[i] == name) return &items[i];
    }
    return nullptr;
  }
};

struct Object {
  std::string class_name;
  Value value;
};

class Reader {
 public:
  explicit Reader(std::span<const std::byte> bytes) : bytes_(bytes), budget_(bytes.size() * 8) {}

  std::vector<Object> read() {
    if (std::memcmp(take(k_magic.size()).data(), k_magic.data(), k_magic.size()) != 0) bad("the magic does not match");
    if (integer() != k_tag_file_info) bad("the file info tag is missing");
    const auto version = integer();
    if (version != k_version) bad("version " + std::to_string(version) + " is not read");
    string();
    take(4);
    std::vector<Object> objects;
    for (auto tag = integer(); tag != k_tag_end; tag = integer()) {
      if (tag == k_tag_class) {
        declare();
      } else if (tag == k_tag_object || tag == k_tag_remembered) {
        const auto index = integer();
        if (index < 0 || static_cast<std::size_t>(index) >= classes_.size()) bad("an object names an unknown class");
        const auto& cls = classes_[static_cast<std::size_t>(index)];
        objects.push_back({cls.name, body(cls, 0)});
      } else {
        bad("unknown tag " + std::to_string(tag));
      }
    }
    if (at_ != bytes_.size()) bad("bytes follow the end tag");
    return objects;
  }

 private:
  std::span<const std::byte> take(std::size_t size) {
    if (size > bytes_.size() - at_) bad("the data ends early");
    const auto out = bytes_.subspan(at_, size);
    at_ += size;
    return out;
  }

  std::uint8_t byte() { return static_cast<std::uint8_t>(take(1)[0]); }

  float real() {
    float out = 0.0f;
    std::memcpy(&out, take(sizeof out).data(), sizeof out);
    return out;
  }

  std::int64_t integer() {
    auto next = byte();
    const bool negative = (next & 1) != 0;
    std::uint64_t value = (next >> 1) & 0x3F;
    for (int shift = 6; (next & 0x80) != 0; shift += 7) {
      if (shift > 55) bad("an integer is too long");
      next = byte();
      value |= static_cast<std::uint64_t>(next & 0x7F) << shift;
    }
    return negative ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
  }

  std::size_t count() {
    const auto value = integer();
    if (value < 0 || static_cast<std::uint64_t>(value) > bytes_.size()) bad("a count is out of range");
    return static_cast<std::size_t>(value);
  }

  void spend(std::size_t values) {
    if (values > budget_) bad("it holds more values than its size allows");
    budget_ -= values;
  }

  std::string string() {
    const auto length = integer();
    if (length <= 0) {
      const auto index = static_cast<std::uint64_t>(-length);
      if (index >= strings_.size()) bad("a string reference is out of range");
      return strings_[static_cast<std::size_t>(index)];
    }
    const auto raw = take(static_cast<std::size_t>(length));
    strings_.emplace_back(reinterpret_cast<const char*>(raw.data()), raw.size());
    return strings_.back();
  }

  void declare() {
    Class cls;
    cls.name = string();
    integer();
    const auto parent = integer();
    if (parent < 0 || static_cast<std::size_t>(parent) >= classes_.size()) bad("a class has an unknown parent");
    cls.members = classes_[static_cast<std::size_t>(parent)].members;
    for (auto left = count(); left > 0; --left) {
      Member member;
      member.name = string();
      member.kind = integer();
      if ((member.kind & k_tuple) != 0) member.tuple = count();
      const auto base = member.kind & k_base;
      if (base == k_object || base == k_struct) member.class_name = string();
      spend(1);
      cls.members.push_back(std::move(member));
    }
    spend(cls.members.size());
    classes_.push_back(std::move(cls));
  }

  const Class& named(const std::string& name) const {
    for (const auto& cls : classes_) {
      if (cls.name == name) return cls;
    }
    bad("class " + name + " is not declared");
  }

  std::vector<bool> presence(std::size_t size) {
    const auto raw = take((size + 7) / 8);
    std::vector<bool> out(size);
    for (std::size_t i = 0; i < size; ++i) out[i] = ((static_cast<unsigned>(raw[i / 8]) >> (i % 8)) & 1u) != 0;
    return out;
  }

  Value body(const Class& cls, int depth) {
    if (depth > k_max_depth) bad("structs nest too deep");
    const auto present = presence(cls.members.size());
    Value out;
    for (std::size_t i = 0; i < cls.members.size(); ++i) {
      if (!present[i]) continue;
      out.names.push_back(cls.members[i].name);
      out.items.push_back(value(cls.members[i], depth));
    }
    return out;
  }

  Value value(const Member& member, int depth) {
    const auto base = member.kind & k_base;
    Value out;
    if (base == k_void) return out;
    if ((member.kind & k_array) != 0) {
      out.items = array(member, count(), depth);
    } else if ((member.kind & k_tuple) != 0) {
      spend(member.tuple);
      for (std::size_t i = 0; i < member.tuple; ++i) out.items.push_back(single(member, depth));
    } else {
      out = single(member, depth);
    }
    return out;
  }

  Value single(const Member& member, int depth) {
    const auto base = member.kind & k_base;
    spend(1);
    Value out;
    if (base == k_byte) {
      out.integer = byte();
    } else if (base == k_int || base == k_object) {
      out.integer = integer();
    } else if (base == k_real) {
      out.real = real();
    } else if (base >= k_vec4 && base <= k_vec16) {
      take(static_cast<std::size_t>(base - k_vec4 + 1) * 16);
    } else if (base == k_struct) {
      out = body(named(member.class_name), depth + 1);
    } else if (base == k_string) {
      string();
    } else {
      bad("unknown member type " + std::to_string(member.kind));
    }
    return out;
  }

  std::vector<Value> array(const Member& member, std::size_t size, int depth) {
    const auto base = member.kind & k_base;
    spend(size);
    std::vector<Value> out(size);
    if (base == k_int) {
      integer();
      for (auto& item : out) item.integer = integer();
    } else if (base == k_vec4) {
      const auto components = integer();
      if (components != 3 && components != 4) bad("a vector array has an unknown width");
      for (std::size_t i = 0; i < size; ++i) take(static_cast<std::size_t>(components) * 4);
    } else if (base == k_struct) {
      if (depth >= k_max_depth) bad("structs nest too deep");
      const auto& cls = named(member.class_name);
      const auto present = presence(cls.members.size());
      for (std::size_t i = 0; i < cls.members.size(); ++i) {
        if (!present[i]) continue;
        const auto& column = cls.members[i];
        std::vector<Value> values;
        if ((column.kind & (k_array | k_tuple)) != 0) {
          for (std::size_t row = 0; row < size; ++row) values.push_back(value(column, depth + 1));
        } else if ((column.kind & k_base) == k_void) {
          values.resize(size);
        } else {
          values = array(column, size, depth + 1);
        }
        for (std::size_t row = 0; row < size; ++row) {
          out[row].names.push_back(column.name);
          out[row].items.push_back(std::move(values[row]));
        }
      }
    } else {
      for (auto& item : out) item = single(member, depth);
    }
    return out;
  }

  std::span<const std::byte> bytes_;
  std::size_t at_{0};
  std::size_t budget_;
  std::vector<std::string> strings_{"", ""};
  std::vector<Class> classes_{Class{}};
};

const Object* first_of(const std::vector<Object>& objects, std::string_view class_name) {
  for (const auto& object : objects) {
    if (object.class_name == class_name) return &object;
  }
  return nullptr;
}

}  // namespace

HkxTerrainCollision read_terrain_collision(std::span<const std::byte> bytes) {
  const auto objects = Reader(bytes).read();
  const auto* shape = first_of(objects, "hknpCompressedHeightFieldShape");
  if (!shape) bad("it holds no compressed height field");
  const auto& fields = shape->value;

  constexpr auto side = k_terrain_collision_side;
  const auto* width = fields.find("intSizeX");
  const auto* depth = fields.find("intSizeZ");
  const auto* storage = fields.find("storage");
  if (!width || !depth || width->integer != side - 1 || depth->integer != side - 1 || !storage ||
      storage->items.size() != side * side) {
    bad("the height field is not 33 by 33");
  }
  const auto* offset = fields.find("offset");
  const auto* scale = fields.find("scale");
  const float low = offset ? offset->real : 0.0f;
  const float step = scale ? scale->real : 0.0f;

  const auto* tags = fields.find("shapeTags");
  if (tags && tags->items.empty()) tags = nullptr;
  if (tags && tags->items.size() != side * side) bad("the material tags do not match the heights");
  const auto* properties = first_of(objects, "hknpBSMaterialProperties");
  const auto* materials = properties ? properties->value.find("MaterialA") : nullptr;

  HkxTerrainCollision out;
  out.heights.reserve(side * side);
  if (tags) out.materials.reserve(side * side);
  for (std::size_t row = side; row-- > 0;) {
    for (std::size_t column = 0; column < side; ++column) {
      const auto at = row * side + column;
      out.heights.push_back(low + static_cast<float>(storage->items[at].integer) * step);
      if (!tags) continue;
      const auto tag = tags->items[at].integer;
      std::uint32_t crc = 0;
      if (tag != 0xFFFF) {
        if (!materials || tag < 0 || static_cast<std::size_t>(tag) >= materials->items.size()) {
          bad("a material tag has no material");
        }
        const auto* found = materials->items[static_cast<std::size_t>(tag)].find("uiMaterialCRC");
        crc = found ? static_cast<std::uint32_t>(found->integer) : 0u;
      }
      out.materials.push_back(crc);
    }
  }
  return out;
}

}  // namespace fo4::hkx

// --- plain.cpp ---
namespace fo4::hkx {
namespace {

constexpr std::size_t k_max_keys = std::size_t{1} << 16;
constexpr std::size_t k_max_samples = std::size_t{1} << 22;
constexpr double k_fallback_rate = 30.0;

std::array<double, 4> motion_at(const HkxExtractedMotion& motion, double time) {
  const std::size_t count = motion.samples.size();
  std::array<double, 4> out{};
  if (count == 1) {
    for (std::size_t c = 0; c < 4; ++c) out[c] = motion.samples[0][c];
    return out;
  }
  const double ratio = std::clamp(time / static_cast<double>(motion.duration), 0.0, 1.0);
  const double position = ratio * static_cast<double>(count - 1);
  const std::size_t lower = std::min(static_cast<std::size_t>(position), count - 2);
  const double fraction = position - static_cast<double>(lower);
  for (std::size_t c = 0; c < 4; ++c) {
    const double a = motion.samples[lower][c];
    out[c] = a + (static_cast<double>(motion.samples[lower + 1][c]) - a) * fraction;
  }
  return out;
}

bool all_finite(const std::vector<std::array<float, 4>>& values) {
  return std::all_of(values.begin(), values.end(), [](const std::array<float, 4>& value) {
    return std::all_of(value.begin(), value.end(), [](float component) { return std::isfinite(component); });
  });
}

bool motion_usable(const HkxExtractedMotion& motion) {
  if (motion.samples.empty() || !all_finite(motion.samples)) return false;
  if (motion.samples.size() > 1 && !(std::isfinite(motion.duration) && motion.duration > 0.0f)) return false;
  return std::fabs(motion.up[0]) <= k_plain_up_tolerance && std::fabs(motion.up[1]) <= k_plain_up_tolerance &&
         std::fabs(motion.up[2] - 1.0f) <= k_plain_up_tolerance;
}

HkxPlainRootMotion plain_root_motion(const HkxExtractedMotion* motion, std::size_t key_count, double rate) {
  HkxPlainRootMotion out;
  if (motion == nullptr || motion->kind == HkxMotionKind::None) return out;
  out.kind = HkxMotionKind::Unsupported;
  if (motion->kind != HkxMotionKind::Default || !motion_usable(*motion)) return out;

  const double scale = 1.0 / static_cast<double>(k_plain_units_per_metre);
  std::vector<std::array<float, 4>> deltas;
  deltas.reserve(key_count);
  deltas.push_back({0.0f, 0.0f, 0.0f, 0.0f});
  std::array<double, 4> previous = motion_at(*motion, 0.0);
  for (std::size_t key = 1; key < key_count; ++key) {
    const std::array<double, 4> current = motion_at(*motion, static_cast<double>(key) / rate);
    const double dx = current[0] - previous[0];
    const double dy = current[1] - previous[1];
    const double dz = current[2] - previous[2];
    const double cosine = std::cos(previous[3]);
    const double sine = std::sin(previous[3]);
    const double local_x = cosine * dx + sine * dy;
    const double local_y = -sine * dx + cosine * dy;
    deltas.push_back({static_cast<float>(local_x * scale), static_cast<float>(dz * scale),
                      static_cast<float>(-local_y * scale), static_cast<float>(current[3] - previous[3])});
    previous = current;
  }
  if (!all_finite(deltas)) return out;

  const HkxMotionSummary summary = summarize_motion(*motion);
  const float reported[] = {summary.net_translation[0], summary.net_translation[1], summary.net_translation[2],
                            summary.net_turn_radians, summary.mean_planar_speed, summary.mean_turn_rate};
  if (!std::all_of(std::begin(reported), std::end(reported), [](float value) { return std::isfinite(value); })) return out;
  const float inverse = 1.0f / k_plain_units_per_metre;
  out.kind = HkxMotionKind::Default;
  out.deltas = std::move(deltas);
  out.net_translation = {summary.net_translation[0] * inverse, summary.net_translation[2] * inverse,
                         -summary.net_translation[1] * inverse};
  out.net_yaw = summary.net_turn_radians;
  out.mean_planar_speed = summary.mean_planar_speed * inverse;
  out.mean_turn_rate = summary.mean_turn_rate;
  return out;
}

void append_pose_key(const HkxAnimationBinding& binding, const std::vector<HkxQsTransform>& pose, HkxPlainClip& clip) {
  if (clip.tracks.empty()) {
    for (const std::int16_t bone : binding.transform_track_to_bone_indices) {
      HkxPlainTrack track;
      track.bone = bone;
      track.translations.reserve(clip.key_count);
      track.rotations.reserve(clip.key_count);
      track.scales.reserve(clip.key_count);
      clip.tracks.push_back(std::move(track));
    }
  }
  for (HkxPlainTrack& track : clip.tracks) {
    const HkxQsTransform engine = to_engine_axes(pose[static_cast<std::size_t>(track.bone)]);
    track.translations.push_back(engine.translation);
    track.rotations.push_back(engine.rotation);
    track.scales.push_back(engine.scale);
  }
}

bool has_duplicate_bone(const std::vector<std::int16_t>& map) {
  std::vector<std::int16_t> sorted(map);
  std::sort(sorted.begin(), sorted.end());
  return std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end();
}

// Constraint: a track bound to a bone index the skeleton lacks (e.g. CamTarget on a rig without it) has no bone to drive, so it is dropped; a negative index stays a refusal in sample_pose.
bool drop_tracks_beyond_skeleton(const HkxSkeleton& skeleton, const HkxAnimation& animation,
                                 const HkxAnimationBinding& binding, std::vector<std::size_t>& kept) {
  const auto& map = binding.transform_track_to_bone_indices;
  const std::size_t bones = skeleton.bone_names.size();
  const auto beyond = [bones](std::int16_t bone) { return bone >= 0 && static_cast<std::size_t>(bone) >= bones; };
  if (map.size() != animation.tracks.size() || std::none_of(map.begin(), map.end(), beyond)) return false;
  for (std::size_t track = 0; track < map.size(); ++track) {
    if (!beyond(map[track])) kept.push_back(track);
  }
  return true;
}

void keep_tracks(const HkxAnimation& animation, const HkxAnimationBinding& binding,
                 const std::vector<std::size_t>& kept, HkxAnimation& fitted_animation,
                 HkxAnimationBinding& fitted_binding) {
  fitted_animation.kind = animation.kind;
  fitted_animation.duration = animation.duration;
  fitted_animation.frame_count = animation.frame_count;
  fitted_animation.frame_duration = animation.frame_duration;
  for (const std::size_t track : kept) {
    fitted_animation.tracks.push_back(animation.tracks[track]);
    fitted_binding.transform_track_to_bone_indices.push_back(binding.transform_track_to_bone_indices[track]);
  }
}

// Requires a finite non-negative duration and rate.
bool plain_key_timing(const HkxAnimation& animation, float rate, std::size_t& key_count, double& key_rate) {
  key_rate = rate;
  if (rate != 0.0f) {
    const double span = static_cast<double>(animation.duration) * key_rate;
    if (span > static_cast<double>(k_max_keys)) return false;
    key_count = static_cast<std::size_t>(std::llround(span)) + 1;
  } else if (animation.frame_count >= 2 && animation.duration > 0.0f) {
    key_count = animation.frame_count;
    key_rate = static_cast<double>(animation.frame_count - 1) / static_cast<double>(animation.duration);
  } else {
    key_count = 1;
    key_rate = animation.frame_duration > 0.0f ? 1.0 / static_cast<double>(animation.frame_duration) : k_fallback_rate;
  }
  return key_count <= k_max_keys && std::isfinite(key_rate) && key_rate > 0.0;
}

}  // namespace

HkxQsTransform to_engine_axes(const HkxQsTransform& transform) {
  const float inverse = 1.0f / k_plain_units_per_metre;
  HkxQsTransform out;
  out.translation = {transform.translation[0] * inverse, transform.translation[2] * inverse,
                     -transform.translation[1] * inverse};
  out.rotation = {transform.rotation[0], transform.rotation[2], -transform.rotation[1], transform.rotation[3]};
  out.scale = {transform.scale[0], transform.scale[2], transform.scale[1]};
  return out;
}

std::vector<HkxQsTransform> plain_rest_pose(const HkxSkeleton& skeleton) {
  std::vector<HkxQsTransform> out;
  out.reserve(skeleton.reference_pose.size());
  for (const HkxQsTransform& transform : skeleton.reference_pose) out.push_back(to_engine_axes(transform));
  return out;
}

HkxStatus sample_plain_clip(const HkxSkeleton& skeleton, const HkxAnimation& full_animation,
                            const HkxAnimationBinding& full_binding, const HkxExtractedMotion* motion, float rate,
                            bool loop, HkxPlainClip& out) {
  out = HkxPlainClip{};
  const auto& full_map = full_binding.transform_track_to_bone_indices;
  if (has_duplicate_bone(full_map)) return HkxStatus::BadSection;
  std::vector<std::size_t> kept;
  const bool dropped = drop_tracks_beyond_skeleton(skeleton, full_animation, full_binding, kept);
  if (dropped && kept.empty()) return HkxStatus::BadSection;
  const std::size_t track_count = dropped ? kept.size() : full_map.size();
  if (!std::isfinite(rate) || rate < 0.0f || rate > k_plain_max_rate) return HkxStatus::BadSection;
  if (!std::isfinite(full_animation.duration) || full_animation.duration < 0.0f) return HkxStatus::BadSection;

  HkxPlainClip clip;
  clip.length = full_animation.duration;
  clip.loop = loop;
  double key_rate = 0.0;
  if (!plain_key_timing(full_animation, rate, clip.key_count, key_rate)) return HkxStatus::BadSection;
  if (track_count > k_max_samples / clip.key_count) return HkxStatus::BadSection;
  clip.rate = static_cast<float>(key_rate);

  HkxAnimation fitted_animation;
  HkxAnimationBinding fitted_binding;
  if (dropped) keep_tracks(full_animation, full_binding, kept, fitted_animation, fitted_binding);
  const HkxAnimation& animation = dropped ? fitted_animation : full_animation;
  const HkxAnimationBinding& binding = dropped ? fitted_binding : full_binding;

  std::vector<HkxQsTransform> pose;
  for (std::size_t key = 0; key < clip.key_count; ++key) {
    const auto time = static_cast<float>(static_cast<double>(key) / key_rate);
    if (const auto status = sample_pose(skeleton, animation, binding, time, pose); status != HkxStatus::Ok) {
      return status;
    }
    append_pose_key(binding, pose, clip);
  }

  for (const HkxAnnotationTrack& annotations : full_animation.annotation_tracks) {
    for (const HkxAnimationAnnotation& annotation : annotations.annotations) {
      if (!std::isfinite(annotation.time)) return HkxStatus::BadSection;
      clip.events.push_back({annotation.time, annotation.text});
    }
  }
  std::stable_sort(clip.events.begin(), clip.events.end(),
                   [](const HkxPlainEvent& a, const HkxPlainEvent& b) { return a.time < b.time; });

  clip.root_motion = plain_root_motion(motion, clip.key_count, key_rate);
  out = std::move(clip);
  return HkxStatus::Ok;
}

}  // namespace fo4::hkx

// --- hkx_file_ops.cpp ---
namespace fo4::hkx {
namespace {

constexpr std::array<std::string_view, 10> k_status_names{
    "Ok",
    "Truncated",
    "BadMagic",
    "UnsupportedLayout",
    "MissingSection",
    "BadSection",
    "FixupOutOfRange",
    "DuplicateFixup",
    "BadClassName",
    "MissingObject",
};

std::vector<std::byte> read_checked_hkx(const std::filesystem::path& path) {
  if (path.empty()) {
    throw std::invalid_argument("HKX path is empty");
  }
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    throw fo4::io_error("HKX not found: " + fo4::io::utf8(path));
  }
  return fo4::io::read_binary_file(path);
}

}

std::string_view status_name(HkxStatus status) noexcept {
  const auto index = static_cast<std::size_t>(status);
  if (index < k_status_names.size()) {
    return k_status_names[index];
  }
  return "Unknown";
}

std::string format_status_error(std::string_view step,
                                HkxStatus status,
                                std::span<const std::byte> bytes) {
  std::string message = std::string(step) + " failed: " + std::string(status_name(status));
  if (!bytes.empty()) {
    if (const auto reason = describe_packfile_refusal(bytes); !reason.empty()) {
      message += " (" + reason + ")";
    }
  }
  return message;
}

HkxPackfileLoad read_packfile_file(const std::filesystem::path& path) {
  HkxPackfileLoad loaded;
  loaded.bytes = read_checked_hkx(path);
  const auto status = read_packfile(loaded.bytes, loaded.packfile);
  if (status != HkxStatus::Ok) {
    throw fo4::format_parse_error(format_status_error("packfile read", status, loaded.bytes));
  }
  return loaded;
}

std::vector<std::string> read_skeleton_bone_names_file(const std::filesystem::path& path) {
  const auto loaded = read_packfile_file(path);
  HkxSkeleton skeleton;
  const auto status = read_skeleton(loaded.packfile, skeleton);
  if (status != HkxStatus::Ok) {
    throw fo4::format_parse_error(format_status_error("skeleton read", status, loaded.bytes));
  }
  if (skeleton.bone_names.empty()) {
    throw fo4::format_parse_error("The skeleton lists no bones");
  }
  return skeleton.bone_names;
}

HkxBehaviorModelLoad read_behavior_model_file(const std::filesystem::path& path) {
  auto loaded = read_packfile_file(path);
  HkxBehaviorModelLoad result;
  result.bytes = std::move(loaded.bytes);
  const auto status = read_behavior_model(loaded.packfile, result.model);
  if (status != HkxStatus::Ok) {
    throw fo4::format_parse_error(format_status_error("behavior model read", status, result.bytes));
  }
  return result;
}

HkxAnimationClipLoad read_animation_clip_file(const std::filesystem::path& path) {
  const auto loaded = read_packfile_file(path);
  HkxAnimationClipLoad result;
  const auto anim_status = read_animation(loaded.packfile, result.animation);
  if (anim_status != HkxStatus::Ok) {
    auto message = format_status_error("animation read", anim_status, loaded.bytes);
    if (anim_status == HkxStatus::UnsupportedLayout) {
      std::string detail = result.animation.refusal.class_name;
      if (!result.animation.refusal.feature.empty()) {
        detail += ": " + result.animation.refusal.feature;
      }
      if (!detail.empty()) {
        message += " (" + detail + ")";
      }
    }
    throw fo4::format_parse_error(std::move(message));
  }
  if (!std::isfinite(result.animation.duration)) {
    throw fo4::format_parse_error("Animation duration is not finite");
  }
  const auto bind_status = read_binding(loaded.packfile, result.binding);
  if (bind_status != HkxStatus::Ok) {
    throw fo4::format_parse_error(format_status_error("binding read", bind_status, loaded.bytes));
  }
  return result;
}

NifSkinBindingFileResult check_nif_skin_binding_files(
    const std::filesystem::path& nif_path,
    std::optional<std::uint32_t> shape_block,
    const std::filesystem::path& skeleton_hkx_path,
    const std::filesystem::path& skeleton_nif_path) {
  auto skeleton_bones = read_skeleton_bone_names_file(skeleton_hkx_path);
  const auto loaded_nif = fo4::nif::read_nif_file(nif_path);
  std::optional<fo4::nif::NifFile> tree;
  std::vector<fo4::nif::SkinNodeSource> sources;
  if (!skeleton_nif_path.empty()) {
    tree.emplace(fo4::nif::read_nif_file(skeleton_nif_path).nif);
    sources.push_back({&*tree, fo4::io::utf8(skeleton_nif_path.filename())});
  }
  sources.push_back({&loaded_nif.nif, "body NIF"});
  auto bound = fo4::nif::bind_skin_shapes(loaded_nif.nif, shape_block, skeleton_bones, sources);
  return NifSkinBindingFileResult{std::move(bound), std::move(skeleton_bones)};
}

}

// --- layout.cpp ---
namespace fo4::hkx {

const HkxClassLayout* find_layout(std::string_view class_name, std::uint32_t signature) {
  const HkxClassLayout* layout = find_layout(class_name);
  return layout != nullptr && layout->signature == signature ? layout : nullptr;
}

const HkxClassLayout* find_layout(std::string_view class_name) {
  for (const HkxClassLayout& layout : class_layouts()) {
    if (layout.name == class_name) return &layout;
  }
  return nullptr;
}

std::vector<HkxMemberLayout> all_members(const HkxClassLayout& layout) {
  constexpr std::size_t kDepthCeiling = 16;
  std::vector<const HkxClassLayout*> chain{&layout};
  while (chain.size() < kDepthCeiling && !chain.back()->parent.empty()) {
    const HkxClassLayout* parent = find_layout(chain.back()->parent);
    if (parent == nullptr) break;
    chain.push_back(parent);
  }
  std::vector<HkxMemberLayout> members;
  for (auto link = chain.rbegin(); link != chain.rend(); ++link) {
    members.insert(members.end(), (*link)->members.begin(), (*link)->members.end());
  }
  return members;
}

std::string enum_value_name(const HkxEnumLayout& table, bool flags, std::int64_t value) {
  for (const HkxEnumValue& entry : table.values) {
    if (entry.value == value) return std::string(entry.name);
  }
  if (!flags || value <= 0) return {};
  std::string text;
  std::int64_t rest = value;
  for (const HkxEnumValue& entry : table.values) {
    if (entry.value <= 0 || (entry.value & rest) != entry.value) continue;
    if (!text.empty()) text.push_back('|');
    text += entry.name;
    rest &= ~entry.value;
  }
  return rest == 0 ? text : std::string{};
}

std::optional<std::uint32_t> find_member_offset(const HkxClassLayout& layout, std::string_view member_name) {
  for (const HkxMemberLayout& member : layout.members) {
    if (member.name == member_name) return member.offset;
  }
  return std::nullopt;
}

}  // namespace fo4::hkx
