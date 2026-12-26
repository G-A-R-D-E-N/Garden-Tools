#include "fo4/hkx/animation_index.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/loadorder/mo2_profile.hpp"
#include "fo4/text/encoding.hpp"
#include <algorithm>
#include <set>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/layout.hpp"
#include "../hkx_read_internal.hpp"
#include <array>
#include <cctype>
#include <optional>
#include <string>
#include "fo4/hkx/animation.hpp"
#include "spline_eval.hpp"
#include "animation_internal.hpp"
#include <span>

namespace fo4::hkx {
namespace {

namespace fs = std::filesystem;

std::string folded_name(const fs::path& path) { return text::fold(io::utf8(path.filename())); }

std::vector<fs::path> top_level_archives(const fs::path& dir) {
  std::vector<std::pair<std::string, fs::path>> found;
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code file_ec;
    if (it->is_regular_file(file_ec) && text::fold(io::utf8(it->path().extension())) == ".ba2") {
      found.emplace_back(folded_name(it->path()), it->path());
    }
  }
  std::sort(found.begin(), found.end());
  std::vector<fs::path> paths;
  for (auto& item : found) paths.push_back(std::move(item.second));
  return paths;
}

bool has_vortex_marker(const fs::path& dir) {
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code file_ec;
    if (!it->is_regular_file(file_ec)) continue;
    const auto name = folded_name(it->path());
    if (name.starts_with("vortex.deployment") && name.ends_with(".json")) return true;
  }
  return false;
}

std::vector<fs::path> data_archives_low_to_high(const fs::path& data, const std::vector<std::string>& plugins) {
  const auto by_plugin = archive::archive_load_order(data, {}, plugins);
  std::set<std::string> placed;
  for (const auto& path : by_plugin) placed.insert(folded_name(path));
  const auto all = top_level_archives(data);
  std::vector<fs::path> ordered;
  for (auto it = all.rbegin(); it != all.rend(); ++it) {
    if (!placed.contains(folded_name(*it))) ordered.push_back(*it);
  }
  ordered.insert(ordered.end(), by_plugin.begin(), by_plugin.end());
  return ordered;
}

bool is_plain_name(const std::string& name) {
  return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string::npos;
}

}

AnimationSources open_animation_sources(const AnimationSourceRequest& request) {
  AnimationSources out;
  fs::path data = request.data_dir;
  std::vector<fs::path> mod_roots_low_to_high;
  std::vector<std::string> plugins;
  std::error_code ec;

  if (!request.mo2_instance.empty()) {
    if (!fs::is_regular_file(request.mo2_instance / "ModOrganizer.ini", ec)) {
      throw AnimationSourceError("not a Mod Organizer 2 instance, no ModOrganizer.ini in " +
                                 io::utf8(request.mo2_instance) +
                                 ". Vortex mod lists are not supported: pass only the deployed Data folder to index what Vortex linked there");
    }
    const auto instance = loadorder::read_mo2_instance(request.mo2_instance);
    out.profile = request.profile.empty() ? instance.selected_profile : request.profile;
    if (!is_plain_name(out.profile)) throw AnimationSourceError("the profile name must be a single folder name");
    const auto modlist = instance.profiles_dir / io::from_utf8(out.profile) / "modlist.txt";
    if (!fs::is_regular_file(modlist, ec)) {
      throw AnimationSourceError("profile '" + out.profile + "' has no modlist.txt at " + io::utf8(modlist));
    }
    loadorder::Mo2Profile profile;
    try {
      profile = loadorder::read_mo2_profile(instance, out.profile);
    } catch (const AnimationSourceError&) {
      throw;
    } catch (const std::invalid_argument& error) {
      throw AnimationSourceError(error.what());
    } catch (const std::runtime_error& error) {
      throw AnimationSourceError(error.what());
    }
    const auto roots = loadorder::mo2_asset_roots_low_to_high(instance, profile);
    const std::size_t skip = instance.data_dir.empty() ? 0 : 1;
    for (std::size_t i = skip; i < roots.size(); ++i) {
      if (fs::is_directory(roots[i], ec)) {
        mod_roots_low_to_high.push_back(roots[i]);
      } else if (roots[i] != instance.overwrite_dir) {
        out.notes.push_back("an enabled mod folder is missing: " + io::utf8(roots[i]));
        out.incomplete = true;
      }
    }
    for (const auto& entry : profile.plugins.entries) {
      if (entry.active) plugins.push_back(entry.name);
    }
    if (data.empty()) data = instance.data_dir;
    out.manager = "mo2";
  }

  if (data.empty()) {
    throw AnimationSourceError("no game Data folder: give one, or an MO2 instance whose ModOrganizer.ini names the game");
  }
  if (!fs::is_directory(data, ec)) throw AnimationSourceError("the game Data folder was not found: " + io::utf8(data));
  out.data_dir = data;
  if (out.manager == "none" && has_vortex_marker(data)) {
    out.manager = "vortex";
    out.notes.push_back(
        "a Vortex deployment was found: the Data folder is indexed as deployed, so every loose file shows the Data folder as its provider; the mod behind a file and Vortex's priorities are not read. Index an MO2 instance for per-mod providers");
  }

  std::vector<fs::path> roots_high_to_low(mod_roots_low_to_high.rbegin(), mod_roots_low_to_high.rend());
  roots_high_to_low.push_back(data);
  auto archives = data_archives_low_to_high(data, plugins);
  for (const auto& root : mod_roots_low_to_high) {
    const auto found = top_level_archives(root);
    archives.insert(archives.end(), found.begin(), found.end());
  }

  auto opened = archive::AssetResolver::open_roots(roots_high_to_low, archives, archive::ArchiveFailurePolicy::skip);
  for (const auto& failure : opened.failures) {
    out.notes.push_back("archive " + io::utf8(failure.path.filename()) + " was skipped: " + failure.message);
    out.incomplete = true;
  }
  out.resolver = std::move(opened.resolver);
  return out;
}

}

namespace fo4::hkx {
namespace {

constexpr float kTranslationThreshold = 0.01f;
constexpr float kRotationDegrees = 0.5f;
constexpr float kScaleThreshold = 0.01f;
constexpr double kPi = 3.14159265358979323846;

float rotation_degrees(const std::array<float, 4>& rotation) {
  const double length = std::sqrt(static_cast<double>(rotation[0]) * rotation[0] + static_cast<double>(rotation[1]) * rotation[1] +
                                  static_cast<double>(rotation[2]) * rotation[2] + static_cast<double>(rotation[3]) * rotation[3]);
  if (!(length > 0.0)) return 0.0f;
  const double w = std::min(1.0, std::fabs(static_cast<double>(rotation[3])) / length);
  return static_cast<float>(2.0 * std::acos(w) * 180.0 / kPi);
}

}

HkxStatus audit_channels(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
                         HkxChannelAudit& out) {
  out = HkxChannelAudit{};
  const std::size_t bones = skeleton.bone_names.size();
  if (skeleton.reference_pose.size() != bones) return HkxStatus::BadSection;
  if (animation.kind == HkxAnimationKind::View) return HkxStatus::UnsupportedLayout;
  const std::size_t tracks = animation.tracks.size();
  if (binding.transform_track_to_bone_indices.size() != tracks) return HkxStatus::BadSection;
  std::vector<bool> mapped(bones, false);
  for (const std::int16_t bone : binding.transform_track_to_bone_indices) {
    if (bone < 0 || static_cast<std::size_t>(bone) >= bones || mapped[static_cast<std::size_t>(bone)]) {
      return HkxStatus::BadSection;
    }
    mapped[static_cast<std::size_t>(bone)] = true;
  }

  out.tracks = tracks;
  for (std::size_t at = 0; at < tracks; ++at) {
    const HkxAnimationTrack& track = animation.tracks[at];
    const auto bone = static_cast<std::size_t>(binding.transform_track_to_bone_indices[at]);
    const HkxQsTransform& rest = skeleton.reference_pose[bone];

    HkxChannelTrack row;
    row.track = at;
    row.bone = static_cast<std::int32_t>(bone);
    row.bone_name = skeleton.bone_names[bone];
    row.rest_translation_length = static_cast<float>(std::sqrt(static_cast<double>(rest.translation[0]) * rest.translation[0] +
                                                               static_cast<double>(rest.translation[1]) * rest.translation[1] +
                                                               static_cast<double>(rest.translation[2]) * rest.translation[2]));
    row.rest_rotation_degrees = rotation_degrees(rest.rotation);
    row.rest_scale_deviation = static_cast<float>(std::sqrt(
        static_cast<double>(rest.scale[0] - 1.0f) * (rest.scale[0] - 1.0f) + static_cast<double>(rest.scale[1] - 1.0f) * (rest.scale[1] - 1.0f) +
        static_cast<double>(rest.scale[2] - 1.0f) * (rest.scale[2] - 1.0f)));

    const bool translation_driven = track.translation_animated[0] || track.translation_animated[1] || track.translation_animated[2];
    const bool scale_driven = track.scale_animated[0] || track.scale_animated[1] || track.scale_animated[2];
    if (!translation_driven) {
      ++out.no_translation;
      if (row.rest_translation_length > kTranslationThreshold) {
        row.translation_undriven = true;
        ++out.offset_translation;
        out.max_translation_offset = std::max(out.max_translation_offset, row.rest_translation_length);
      }
    }
    if (!track.rotation_animated) {
      ++out.no_rotation;
      if (row.rest_rotation_degrees > kRotationDegrees) {
        row.rotation_undriven = true;
        ++out.offset_rotation;
        out.max_rotation_degrees = std::max(out.max_rotation_degrees, row.rest_rotation_degrees);
      }
    }
    if (!scale_driven) {
      ++out.no_scale;
      if (row.rest_scale_deviation > kScaleThreshold) {
        row.scale_undriven = true;
        ++out.offset_scale;
      }
    }
    if (row.translation_undriven || row.rotation_undriven || row.scale_undriven) out.offsets.push_back(std::move(row));
  }
  return HkxStatus::Ok;
}

}

namespace fo4::hkx {
namespace {

using detail::in_section;
using detail::local_target;
using detail::read_string;
using detail::value_at;

struct RoleName {
  std::string_view key;
  std::string_view role;
};

constexpr std::array<RoleName, 9> k_roles{{
    {"idle", "idle"},
    {"sneakidle", "sneak_idle"},
    {"walkforward", "walk"},
    {"runforward", "run"},
    {"sprintforward", "sprint"},
    {"turnleft90", "turn_left_90"},
    {"turnright90", "turn_right_90"},
    {"turnleft180", "turn_left_180"},
    {"turnright180", "turn_right_180"},
}};

constexpr std::int8_t k_mode_looping = 1;
constexpr std::size_t k_pointer_size = 8;

std::string normalize_path(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char raw : text) {
    const char c = raw == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(raw)));
    if (c == '/' && (out.empty() || out.back() == '/')) continue;
    out.push_back(c);
  }
  return out;
}

bool is_safe(std::string_view path) {
  if (path.empty() || path.find(':') != std::string_view::npos) return false;
  std::size_t start = 0;
  while (start <= path.size()) {
    std::size_t end = path.find('/', start);
    if (end == std::string_view::npos) end = path.size();
    const std::string_view segment = path.substr(start, end - start);
    if (segment == ".." || segment == ".") return false;
    start = end + 1;
  }
  return true;
}

std::optional<std::string> with_hkx_extension(std::string path) {
  const std::size_t slash = path.rfind('/');
  const std::size_t name_at = slash == std::string::npos ? 0 : slash + 1;
  const std::size_t dot = path.rfind('.');
  if (dot == std::string::npos || dot < name_at) return path + ".hkx";
  const std::string_view extension = std::string_view(path).substr(dot);
  if (extension != ".hkt" && extension != ".hkx") return std::nullopt;
  path.replace(dot, std::string::npos, ".hkx");
  return path;
}

std::string role_key(std::string_view animation) {
  std::string name = normalize_path(animation);
  const std::size_t slash = name.rfind('/');
  if (slash != std::string::npos) name.erase(0, slash + 1);
  const std::size_t dot = name.rfind('.');
  if (dot != std::string::npos) name.erase(dot);
  constexpr std::string_view non_looping = "_nonlooping";
  if (name.ends_with(non_looping)) name.erase(name.size() - non_looping.size());
  std::string_view rest = name;
  if (rest.starts_with("relaxedturninplace")) rest.remove_prefix(std::string_view("relaxed").size());
  constexpr std::string_view in_place = "turninplace";
  if (rest.starts_with(in_place)) return "turn" + std::string(rest.substr(in_place.size()));
  return std::string(rest);
}

std::optional<std::size_t> role_index(std::string_view animation) {
  const std::string key = role_key(animation);
  for (std::size_t i = 0; i < k_roles.size(); ++i) {
    if (k_roles[i].key == key) return i;
  }
  return std::nullopt;
}

}

HkxStatus read_behavior_clips(const HkxPackfile& packfile, std::vector<HkxBehaviorClip>& out) {
  out.clear();
  const HkxClassLayout* node = find_layout("hkbNode");
  std::uint32_t name_offset = 0;
  bool has_name_offset = false;
  if (node != nullptr) {
    if (const auto found = find_member_offset(*node, "name")) {
      name_offset = *found;
      has_name_offset = true;
    }
  }
  std::vector<HkxBehaviorClip> clips;
  for (const HkxObjectView& object : packfile.objects) {
    if (object.class_name != "hkbClipGenerator") continue;
    if (packfile.pointer_size != k_pointer_size || !has_name_offset) return HkxStatus::UnsupportedLayout;
    const HkxClassLayout* layout = find_layout(object.class_name, object.signature);
    if (layout == nullptr) return HkxStatus::UnsupportedLayout;
    const HkxSection& section = packfile.sections[packfile.data_section];
    const auto animation_offset = find_member_offset(*layout, "animationName");
    const auto mode_offset = find_member_offset(*layout, "mode");
    const auto speed_offset = find_member_offset(*layout, "playbackSpeed");
    if (!animation_offset || !mode_offset || !speed_offset) return HkxStatus::UnsupportedLayout;
    const std::size_t reach = std::max({static_cast<std::size_t>(name_offset) + k_pointer_size,
                                        static_cast<std::size_t>(*animation_offset) + k_pointer_size,
                                        static_cast<std::size_t>(*mode_offset) + 1,
                                        static_cast<std::size_t>(*speed_offset) + sizeof(float)});
    if (object.data.size() < reach) return HkxStatus::Truncated;
    const std::size_t base = object.offset;
    if (!in_section(section, base + name_offset, k_pointer_size) ||
        !in_section(section, base + *animation_offset, k_pointer_size) || !in_section(section, base + *mode_offset, 1) ||
        !in_section(section, base + *speed_offset, 4)) {
      return HkxStatus::FixupOutOfRange;
    }
    HkxBehaviorClip clip;
    if (const auto target = local_target(section, base + name_offset)) {
      if (const auto status = read_string(section, *target, clip.generator); status != HkxStatus::Ok) return status;
    }
    if (const auto target = local_target(section, base + *animation_offset)) {
      if (const auto status = read_string(section, *target, clip.animation); status != HkxStatus::Ok) return status;
    }
    clip.mode = value_at<std::int8_t>(section.data, base + *mode_offset);
    const float speed = value_at<float>(section.data, base + *speed_offset);
    clip.playback_speed = std::isfinite(speed) ? speed : 1.0f;
    clips.push_back(std::move(clip));
  }
  if (clips.empty()) return HkxStatus::MissingObject;
  out = std::move(clips);
  return HkxStatus::Ok;
}

std::string_view clip_role_of(std::string_view animation) {
  const auto index = role_index(animation);
  return index ? k_roles[*index].role : std::string_view{};
}

std::vector<HkxClipRole> resolve_clip_roles(std::span<const HkxBehaviorClip> clips, std::string_view animation_root,
                                            std::string_view directory) {
  std::string root = normalize_path(animation_root);
  while (root.ends_with('/')) root.pop_back();
  std::string wanted = normalize_path(directory);
  if (!wanted.empty() && !wanted.ends_with('/')) wanted.push_back('/');

  std::array<std::optional<HkxClipRole>, k_roles.size()> found{};
  for (const HkxBehaviorClip& clip : clips) {
    const auto index = role_index(clip.animation);
    if (!index || found[*index]) continue;
    auto relative = with_hkx_extension(normalize_path(clip.animation));
    if (!relative || !is_safe(*relative)) continue;
    if (!wanted.empty() && !relative->starts_with(wanted)) continue;
    std::string entry = root.empty() ? *relative : root + "/" + *relative;
    if (!is_safe(entry)) continue;
    found[*index] = HkxClipRole{std::string(k_roles[*index].role), std::move(entry), clip.mode == k_mode_looping,
                                clip.playback_speed};
  }
  std::vector<HkxClipRole> out;
  for (auto& role : found) {
    if (role) out.push_back(std::move(*role));
  }
  return out;
}

}

namespace fo4::hkx {

std::vector<HkxMotionPose> motion_second_marks(const HkxExtractedMotion& motion) {
  std::vector<HkxMotionPose> marks;
  if (!motion_previewable(motion)) return marks;
  const float last = std::min(motion.duration, kMotionMaxMarkSeconds);
  for (std::size_t second = 0; static_cast<float>(second) <= last; ++second) {
    marks.push_back(detail::motion_at_time_unchecked(motion, static_cast<float>(second)));
  }
  return marks;
}

std::vector<HkxMotionPose> motion_path_points(const HkxExtractedMotion& motion, std::size_t max_points) {
  std::vector<HkxMotionPose> points;
  if (max_points == 0 || !motion_previewable(motion)) return points;
  const std::size_t count = motion.samples.size();
  const auto pose = [&motion](std::size_t index) {
    const auto& at = motion.samples[index];
    return HkxMotionPose{{at[0], at[1], at[2]}, at[3]};
  };
  if (count <= max_points) {
    for (std::size_t index = 0; index < count; ++index) points.push_back(pose(index));
    return points;
  }
  if (max_points == 1) {
    points.push_back(pose(0));
    return points;
  }
  for (std::size_t slot = 0; slot < max_points; ++slot) {
    points.push_back(pose(slot * (count - 1) / (max_points - 1)));
  }
  return points;
}

}

namespace fo4::hkx {
namespace {

using detail::compose;
using detail::normalize_quat;

struct FrameSample {
  std::size_t lower{0};
  std::size_t upper{0};
  float fraction{0.0f};
};

FrameSample frame_at(const HkxAnimation& animation, float time) {
  if (animation.frame_count <= 1 || !(animation.duration > 0.0f)) return {};
  const float ratio = std::clamp(time, 0.0f, animation.duration) / animation.duration;
  const float position = ratio * static_cast<float>(animation.frame_count - 1);
  const std::size_t lower = std::min(static_cast<std::size_t>(position), animation.frame_count - 2);
  return {lower, lower + 1, position - static_cast<float>(lower)};
}

template <std::size_t N>
std::array<float, N> blend(const std::array<float, N>& a, const std::array<float, N>& b, float t) {
  std::array<float, N> out{};

  for (std::size_t c = 0; c < N; ++c) {
    out[c] = static_cast<float>(static_cast<double>(a[c]) + (static_cast<double>(b[c]) - a[c]) * t);
  }
  return out;
}

std::array<float, 4> interpolate_rotation(const std::array<float, 4>& a, std::array<float, 4> b, float t) {
  const float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (dot < 0.0f) {
    for (float& value : b) value = -value;
  }
  return normalize_quat(blend(a, b, t));
}

HkxQsTransform motion_root_unchecked(const HkxExtractedMotion& motion, float time, bool loop) {
  HkxQsTransform out;
  out.scale = {1.0f, 1.0f, 1.0f};
  const HkxMotionPose at = detail::motion_at_time_unchecked(motion, time, loop);
  std::array<float, 3> up = motion.up;
  const float length_squared = up[0] * up[0] + up[1] * up[1] + up[2] * up[2];
  if (length_squared > 1e-8f) {
    const float length = std::sqrt(length_squared);
    for (float& axis : up)
      axis /= length;
  } else {
    up = {0.0f, 0.0f, 1.0f};
  }
  const float half_sine = std::sin(at.turn_radians * 0.5f);
  out.rotation = {up[0] * half_sine, up[1] * half_sine, up[2] * half_sine, std::cos(at.turn_radians * 0.5f)};
  out.translation = at.position;
  return out;
}

}  // namespace

namespace detail {

std::array<float, 3> rotate_vector(const std::array<float, 4>& q, const std::array<float, 3>& v) {
  const float x = q[0];
  const float y = q[1];
  const float z = q[2];
  const float w = q[3];
  const float tx = 2.0f * (y * v[2] - z * v[1]);
  const float ty = 2.0f * (z * v[0] - x * v[2]);
  const float tz = 2.0f * (x * v[1] - y * v[0]);
  return {v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx)};
}

HkxQsTransform compose(const HkxQsTransform& parent, const HkxQsTransform& child) {
  const auto& p = parent.rotation;
  const auto& r = child.rotation;
  const std::array<float, 4> rotation = normalize_quat({
      p[3] * r[0] + p[0] * r[3] + p[1] * r[2] - p[2] * r[1],
      p[3] * r[1] - p[0] * r[2] + p[1] * r[3] + p[2] * r[0],
      p[3] * r[2] + p[0] * r[1] - p[1] * r[0] + p[2] * r[3],
      p[3] * r[3] - p[0] * r[0] - p[1] * r[1] - p[2] * r[2],
  });
  std::array<float, 3> scaled_child = child.translation;
  for (std::size_t c = 0; c < 3; ++c) scaled_child[c] *= parent.scale[c];
  const std::array<float, 3> moved = rotate_vector(p, scaled_child);
  HkxQsTransform out{};
  out.rotation = rotation;
  for (std::size_t c = 0; c < 3; ++c) {
    out.translation[c] = parent.translation[c] + moved[c];
    out.scale[c] = parent.scale[c] * child.scale[c];
  }
  return out;
}

// Constraint: hkQsTransform::setMul, which the additive blend uses, never scales the right-hand translation by the left-hand scale.
HkxQsTransform havok_mul(const HkxQsTransform& left, const HkxQsTransform& right) {
  HkxQsTransform unscaled = left;
  unscaled.scale = {1.0f, 1.0f, 1.0f};
  HkxQsTransform out = compose(unscaled, right);
  for (std::size_t c = 0; c < 3; ++c) out.scale[c] = left.scale[c] * right.scale[c];
  return out;
}

HkxQsTransform place_bone_unchecked(const HkxQsTransform& bone, const HkxExtractedMotion& motion, float time) {
  return compose(motion_root_unchecked(motion, time, false), bone);
}

}  // namespace detail

HkxQsTransform motion_transform_at(const HkxExtractedMotion& motion, float time, bool loop) {
  if (motion_previewable(motion))
    return motion_root_unchecked(motion, time, loop);
  HkxQsTransform identity;
  identity.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
  identity.scale = {1.0f, 1.0f, 1.0f};
  return identity;
}

std::vector<HkxQsTransform> place_pose(std::span<const HkxQsTransform> model_pose, const HkxExtractedMotion& motion, float time) {
  std::vector<HkxQsTransform> placed(model_pose.begin(), model_pose.end());
  if (!motion_previewable(motion)) return placed;
  const HkxQsTransform root = motion_transform_at(motion, time);
  for (HkxQsTransform& bone : placed) bone = compose(root, bone);
  return placed;
}

HkxStatus sample_pose(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
                      float time, std::vector<HkxQsTransform>& out) {
  const std::size_t bones = skeleton.bone_names.size();
  if (skeleton.reference_pose.size() != bones || !std::isfinite(time) || !std::isfinite(animation.duration)) {
    return HkxStatus::BadSection;
  }
  if (animation.kind == HkxAnimationKind::View) return HkxStatus::UnsupportedLayout;
  const std::size_t tracks = animation.tracks.size();
  if (binding.transform_track_to_bone_indices.size() != tracks) return HkxStatus::BadSection;
  if (animation.frame_count == 0 && tracks != 0) return HkxStatus::BadSection;
  std::vector<bool> mapped(bones, false);
  for (std::size_t track = 0; track < tracks; ++track) {
    const HkxAnimationTrack& sampled = animation.tracks[track];
    if (sampled.translations.size() != animation.frame_count || sampled.rotations.size() != animation.frame_count ||
        sampled.scales.size() != animation.frame_count) {
      return HkxStatus::BadSection;
    }
    const std::int16_t bone = binding.transform_track_to_bone_indices[track];
    if (bone < 0 || static_cast<std::size_t>(bone) >= bones) return HkxStatus::BadSection;
    if (mapped[static_cast<std::size_t>(bone)]) return HkxStatus::BadSection;
    mapped[static_cast<std::size_t>(bone)] = true;
  }

  std::vector<HkxQsTransform> pose = skeleton.reference_pose;
  const FrameSample frame = frame_at(animation, time);
  for (std::size_t track = 0; track < tracks; ++track) {
    const HkxAnimationTrack& sampled = animation.tracks[track];
    HkxQsTransform& into = pose[static_cast<std::size_t>(binding.transform_track_to_bone_indices[track])];
    into.translation = blend(sampled.translations[frame.lower], sampled.translations[frame.upper], frame.fraction);
    into.rotation =
        interpolate_rotation(sampled.rotations[frame.lower], sampled.rotations[frame.upper], frame.fraction);
    into.scale = blend(sampled.scales[frame.lower], sampled.scales[frame.upper], frame.fraction);
  }
  for (const HkxQsTransform& transform : pose) {
    if (!detail::transform_is_finite(transform)) return HkxStatus::BadSection;
  }
  out = std::move(pose);
  return HkxStatus::Ok;
}

HkxStatus layer_pose(const HkxSkeleton& skeleton, const HkxAnimation& animation, const HkxAnimationBinding& binding,
                     float time, std::vector<HkxQsTransform>& pose) {
  constexpr int k_normal = 0;
  constexpr int k_additive_deprecated = 1;
  constexpr int k_additive = 2;
  const std::size_t bones = skeleton.bone_names.size();
  if (pose.size() != bones) return HkxStatus::BadSection;
  if (binding.blend_hint != k_normal && binding.blend_hint != k_additive_deprecated && binding.blend_hint != k_additive) {
    return HkxStatus::UnsupportedLayout;
  }
  HkxSkeleton neutral = skeleton;
  neutral.reference_pose.assign(bones, HkxQsTransform{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}});
  std::vector<HkxQsTransform> sampled;
  if (const auto status = sample_pose(neutral, animation, binding, time, sampled); status != HkxStatus::Ok) {
    return status;
  }
  for (const std::int16_t track_bone : binding.transform_track_to_bone_indices) {
    const auto bone = static_cast<std::size_t>(track_bone);
    if (binding.blend_hint == k_normal) {
      pose[bone] = sampled[bone];
    } else if (binding.blend_hint == k_additive) {
      pose[bone] = detail::havok_mul(pose[bone], sampled[bone]);
    } else {
      pose[bone] = detail::havok_mul(sampled[bone], pose[bone]);
    }
  }
  return HkxStatus::Ok;
}

HkxStatus model_space_pose(const HkxSkeleton& skeleton, std::span<const HkxQsTransform> local,
                           std::vector<HkxQsTransform>& out) {
  const std::size_t bones = skeleton.bone_names.size();
  if (skeleton.parent_indices.size() != bones || local.size() != bones) return HkxStatus::BadSection;
  std::vector<HkxQsTransform> pose(bones);
  for (std::size_t bone = 0; bone < bones; ++bone) {
    const std::int16_t parent = skeleton.parent_indices[bone];
    if (parent == -1) {
      pose[bone] = local[bone];
      continue;
    }
    if (parent < 0 || static_cast<std::size_t>(parent) >= bone) return HkxStatus::BadSection;
    pose[bone] = compose(pose[static_cast<std::size_t>(parent)], local[bone]);
  }
  out = std::move(pose);
  return HkxStatus::Ok;
}

}

namespace fo4::hkx {
namespace {

constexpr float kRadiansToDegrees = 57.29577951308232f;

float length_of(const std::array<float, 3>& vector) {
  return std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
}

std::array<float, 4> conjugate(const std::array<float, 4>& quaternion) {
  return {-quaternion[0], -quaternion[1], -quaternion[2], quaternion[3]};
}

std::array<float, 4> product(const std::array<float, 4>& left, const std::array<float, 4>& right) {
  return {
      left[3] * right[0] + left[0] * right[3] + left[1] * right[2] - left[2] * right[1],
      left[3] * right[1] - left[0] * right[2] + left[1] * right[3] + left[2] * right[0],
      left[3] * right[2] + left[0] * right[1] - left[1] * right[0] + left[2] * right[3],
      left[3] * right[3] - left[0] * right[0] - left[1] * right[1] - left[2] * right[2],
  };
}


float yaw_between(const std::array<float, 4>& first, const std::array<float, 4>& last) {
  const auto relative = product(last, conjugate(first));
  const float degrees = 2.0f * std::atan2(relative[2], relative[3]) * kRadiansToDegrees;
  if (degrees > 180.0f) return degrees - 360.0f;
  if (degrees <= -180.0f) return degrees + 360.0f;
  return degrees;
}

}

HkxStatus read_root_motion(const HkxAnimation& animation, const HkxAnimationBinding& binding,
                           std::int32_t bone, std::size_t sample_limit, HkxRootMotion& out) {
  out = HkxRootMotion{};
  out.bone = bone;
  out.duration = animation.duration;
  out.frame_duration = animation.frame_duration;

  std::optional<std::size_t> track;
  for (std::size_t index = 0; index < binding.transform_track_to_bone_indices.size(); ++index) {
    if (binding.transform_track_to_bone_indices[index] == bone) {
      track = index;
      break;
    }
  }
  if (!track || *track >= animation.tracks.size()) return HkxStatus::MissingObject;
  const HkxAnimationTrack& found = animation.tracks[*track];

  if (found.translations.empty()) return HkxStatus::MissingObject;

  out.has_track = true;
  out.track = *track;
  out.frame_count = found.translations.size();

  const auto& first = found.translations.front();
  const auto& last = found.translations.back();
  for (std::size_t axis = 0; axis < 3; ++axis) out.total[axis] = last[axis] - first[axis];
  out.loop_gap = length_of(out.total);
  out.loops = out.loop_gap <= kRootMotionLoopTolerance;
  if (animation.duration > 0.0f) {
    for (std::size_t axis = 0; axis < 3; ++axis) out.velocity[axis] = out.total[axis] / animation.duration;
  }

  float distance = 0.0f;
  const std::size_t shown = std::min(out.frame_count, sample_limit);
  out.samples.reserve(shown);
  for (std::size_t frame = 0; frame < out.frame_count; ++frame) {
    std::array<float, 3> delta{};
    if (frame > 0) {
      const auto& previous = found.translations[frame - 1];
      const auto& current = found.translations[frame];
      for (std::size_t axis = 0; axis < 3; ++axis) delta[axis] = current[axis] - previous[axis];
      distance += length_of(delta);
    }

    if (frame < shown) {
      out.samples.push_back({frame, static_cast<float>(frame) * animation.frame_duration,
                             found.translations[frame], delta});
    }
  }
  out.distance = distance;

  if (out.frame_count >= 2 && found.rotations.size() == out.frame_count) {
    out.yaw_degrees = yaw_between(found.rotations.front(), found.rotations.back());
  }
  return HkxStatus::Ok;
}

}
