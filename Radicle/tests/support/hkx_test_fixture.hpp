#pragma once

#include "support_test_common.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "gltf_glb_reader.hpp"
#include <cmath>
#include <cstdio>
#include <nlohmann/json.hpp>

// --- hkx_test_fixture.hpp ---
namespace fo4::test::hkx {

struct TestSection {
  std::string tag;
  std::vector<std::byte> data;
  std::vector<std::uint32_t> local;
  std::vector<std::uint32_t> global;
  std::vector<std::uint32_t> virtuals;
};

inline void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::byte>((value >> shift) & 0xFF));
}

inline void put_words(std::vector<std::byte>& out, const std::vector<std::uint32_t>& words) {
  for (std::uint32_t word : words) put_u32(out, word);
}

inline void patch_u32(std::vector<std::byte>& bytes, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF);
}

// Requires room for the pointer, count and capacity of one array member.
inline void reserve_array(std::vector<std::byte>& bytes, std::size_t field) {
  if (bytes.size() < field + 12) bytes.resize(field + 12, std::byte{0});
}

inline void set_count(std::vector<std::byte>& bytes, std::size_t field, std::size_t count) {
  reserve_array(bytes, field);
  patch_u32(bytes, field + 8, static_cast<std::uint32_t>(count));
}

inline std::vector<std::byte> build_packfile(const std::vector<TestSection>& sections) {
  std::vector<std::byte> header;
  put_u32(header, 0x57E0E057u);
  put_u32(header, 0x10C0C010u);
  put_u32(header, 0);
  put_u32(header, 11);
  const std::uint8_t rules[] = {8, 1, 0, 1};
  for (std::uint8_t rule : rules) header.push_back(static_cast<std::byte>(rule));
  put_u32(header, static_cast<std::uint32_t>(sections.size()));
  header.resize(0x3E, std::byte{0});
  header.push_back(std::byte{16});
  header.push_back(std::byte{0});
  header.resize(0x50, std::byte{0});

  std::vector<std::byte> table;
  std::vector<std::byte> bodies;
  const std::size_t bodies_at = 0x50 + sections.size() * 0x40;
  for (const TestSection& section : sections) {
    const auto start = static_cast<std::uint32_t>(bodies_at + bodies.size());
    const auto data_end = static_cast<std::uint32_t>(section.data.size());
    const auto local_end = data_end + static_cast<std::uint32_t>(section.local.size() * 4);
    const auto global_end = local_end + static_cast<std::uint32_t>(section.global.size() * 4);
    const auto virtual_end = global_end + static_cast<std::uint32_t>(section.virtuals.size() * 4);
    for (std::size_t i = 0; i < 20; ++i) {
      table.push_back(i < section.tag.size() ? static_cast<std::byte>(section.tag[i]) : std::byte{0});
    }
    put_u32(table, start);
    for (std::uint32_t mark : {data_end, local_end, global_end, virtual_end, virtual_end, virtual_end}) {
      put_u32(table, mark);
    }
    table.resize(table.size() + 16, std::byte{0});
    bodies.insert(bodies.end(), section.data.begin(), section.data.end());
    put_words(bodies, section.local);
    put_words(bodies, section.global);
    put_words(bodies, section.virtuals);
  }
  header.insert(header.end(), table.begin(), table.end());
  header.insert(header.end(), bodies.begin(), bodies.end());
  return header;
}

inline std::uint32_t add_class_name(std::vector<std::byte>& names, std::uint32_t signature, const std::string& name) {
  put_u32(names, signature);
  names.push_back(std::byte{0x09});
  const auto name_at = static_cast<std::uint32_t>(names.size());
  for (char ch : name) names.push_back(static_cast<std::byte>(ch));
  names.push_back(std::byte{0});
  return name_at;
}

inline std::vector<std::byte> single_object_packfile(const std::string& class_name, std::uint32_t signature,
                                                     std::vector<std::byte> data, std::vector<std::uint32_t> local) {
  std::vector<std::byte> names;
  const std::uint32_t name_at = add_class_name(names, signature, class_name);
  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, {0, 0, name_at}},
  });
}

inline std::vector<std::byte> filled(std::size_t size, std::byte value) { return std::vector<std::byte>(size, value); }

inline void put_float(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put_u32(out, bits);
}

inline std::size_t member_at(const char* layout, const char* member) {
  return *fo4::hkx::find_member_offset(*fo4::hkx::find_layout(layout), member);
}

inline void link(std::vector<std::uint32_t>& local, std::size_t source, std::size_t destination) {
  local.push_back(static_cast<std::uint32_t>(source));
  local.push_back(static_cast<std::uint32_t>(destination));
}

}  // namespace fo4::test::hkx

// --- hkx_animation_manifest.hpp ---
namespace fo4::test::hkx {

inline std::int64_t manifest_ten_thousandths(float value) {
  return std::llround(static_cast<double>(value) * 10000.0);
}

// Requires BGS's HkxAnimationManifestTests shape: ten-thousandths per value, then an FNV-1a 64 hash line.
inline std::string animation_manifest_body(const fo4::hkx::HkxAnimation& animation) {
  std::string out = "hkx-animation-manifest 1\n";
  out += "class " + animation.class_name + "\n";
  out += "frames " + std::to_string(animation.frame_count) + "\n";
  out += "tracks " + std::to_string(animation.tracks.size()) + "\n";
  out += "blocks " + std::to_string(animation.blocks.count) + "\n";
  out += "max_frames_per_block " + std::to_string(animation.blocks.max_frames_per_block) + "\n";
  out += "duration_tenk " + std::to_string(manifest_ten_thousandths(animation.duration)) + "\n";
  out += "frame_duration_tenk " + std::to_string(manifest_ten_thousandths(animation.frame_duration)) + "\n";

  const std::size_t frames = animation.frame_count;
  const std::size_t pose_indices[3] = {0, frames / 2, frames == 0 ? 0 : frames - 1};
  const char* pose_names[3] = {"first", "middle", "last"};
  for (std::size_t track = 0; track < animation.tracks.size(); ++track) {
    const fo4::hkx::HkxAnimationTrack& data = animation.tracks[track];
    std::string flags = "track " + std::to_string(track) + " flags ";
    for (std::size_t axis = 0; axis < 3; ++axis) {
      flags += (data.translation_animated[axis] ? "1" : "0");
    }
    flags += " ";
    flags += (data.rotation_animated ? "1" : "0");
    flags += " ";
    for (std::size_t axis = 0; axis < 3; ++axis) {
      flags += (data.scale_animated[axis] ? "1" : "0");
    }
    out += flags + "\n";
    if (frames == 0) continue;

    for (std::size_t pose = 0; pose < 3; ++pose) {
      const std::size_t frame = pose_indices[pose];
      std::string line = "track " + std::to_string(track) + " " + pose_names[pose];
      const std::array<float, 3>& translation = data.translations[frame];
      const std::array<float, 4>& rotation = data.rotations[frame];
      const std::array<float, 3>& scale = data.scales[frame];
      for (float value : translation) line += " " + std::to_string(manifest_ten_thousandths(value));
      for (float value : rotation) line += " " + std::to_string(manifest_ten_thousandths(value));
      for (float value : scale) line += " " + std::to_string(manifest_ten_thousandths(value));
      out += line + "\n";
    }
  }
  return out;
}

inline std::string manifest_fnv1a_hex(const std::string& body) {
  std::uint64_t hash = 14695981039346656037ull;
  for (char ch : body) {
    hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(ch));
    hash *= 1099511628211ull;
  }
  char hex[17] = {};
  std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(hash));
  return hex;
}

inline std::string animation_manifest(const fo4::hkx::HkxAnimation& animation) {
  const std::string body = animation_manifest_body(animation);
  return body + "hash " + manifest_fnv1a_hex(body) + "\n";
}

}  // namespace fo4::test::hkx

// --- hkx_seam_ratio.hpp ---
namespace fo4::test::hkx {

// Requires unit quaternions: |dot| folds the sign and the angle is twice the half-angle.
inline float rotation_angle(const std::array<float, 4>& a, const std::array<float, 4>& b) {
  const float dot = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
  return 2.0f * std::acos(std::min(1.0f, dot));
}

// Requires the same scale for both parts: the step is the translation distance plus the turn in radians.
inline float pose_step(const fo4::hkx::HkxAnimationTrack& track, std::size_t frame) {
  const auto& from = track.translations[frame];
  const auto& to = track.translations[frame + 1];
  const float dx = to[0] - from[0];
  const float dy = to[1] - from[1];
  const float dz = to[2] - from[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz) +
         rotation_angle(track.rotations[frame], track.rotations[frame + 1]);
}

struct SeamRatio {
  std::size_t moving{0};
  std::size_t within_band{0};
  float median{0.0f};
};

// Requires the seam step and two neighbours either side; the ratio must collapse under a packed stride.
inline SeamRatio seam_ratio(const fo4::hkx::HkxAnimation& animation, float min_step) {
  SeamRatio result;
  if (animation.blocks.max_frames_per_block < 4) return result;
  const std::size_t seam = animation.blocks.max_frames_per_block - 1;
  if (animation.frame_count < seam + 4) return result;

  std::vector<float> ratios;
  for (const fo4::hkx::HkxAnimationTrack& track : animation.tracks) {
    if (track.translations.size() < seam + 4 || track.rotations.size() < seam + 4) continue;
    const float neighbours = 0.25f * (pose_step(track, seam - 3) + pose_step(track, seam - 2) +
                                      pose_step(track, seam + 1) + pose_step(track, seam + 2));
    if (!(neighbours > min_step)) continue;
    ratios.push_back(pose_step(track, seam) / neighbours);
  }

  result.moving = ratios.size();
  if (ratios.empty()) return result;
  for (const float ratio : ratios) {
    if (ratio >= 0.25f && ratio <= 4.0f) ++result.within_band;
  }
  std::sort(ratios.begin(), ratios.end());
  const std::size_t middle = ratios.size() / 2;
  result.median =
      ratios.size() % 2 == 0 ? 0.5f * (ratios[middle - 1] + ratios[middle]) : ratios[middle];
  return result;
}

}  // namespace fo4::test::hkx

// --- hkx_turret_glb.hpp ---
namespace fo4::test::hkx {

// Requires a skeleton with one root at bone 0 and every parent before its child; each bone becomes a joint under an Armature node.
inline std::vector<std::byte> turret_animation_glb(const fo4::hkx::HkxSkeleton& skeleton, std::size_t animated_bone) {
  using nlohmann::json;
  namespace gl = gltf_import_test;
  gl::Gltf g = gl::empty_gltf();
  const std::size_t times = gl::add_accessor(g, gl::k_float, 2, "SCALAR", gl::float_bytes({0.0f, 0.2f}));
  const std::size_t turn =
      gl::add_accessor(g, gl::k_float, 2, "VEC4", gl::float_bytes({0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0871557f, 0.9961947f}));

  const std::size_t bones = skeleton.bone_names.size();
  json joints = json::array();
  for (std::size_t bone = 0; bone < bones; ++bone) {
    json children = json::array();
    for (std::size_t child = 0; child < bones; ++child) {
      if (skeleton.parent_indices[child] == static_cast<std::int16_t>(bone)) children.push_back(child);
    }
    json node = {{"name", skeleton.bone_names[bone]}};
    if (!children.empty()) node["children"] = children;
    gl::add_node(g, node);
    joints.push_back(bone);
  }
  gl::add_node(g, json{{"name", "Armature"}, {"children", json::array({0})}});
  g.json["skins"] = json::array();
  g.json["skins"].push_back(json{{"joints", joints}});

  const json sampler = {{"input", times}, {"output", turn}, {"interpolation", "LINEAR"}};
  const json channel = {{"sampler", 0}, {"target", {{"node", animated_bone}, {"path", "rotation"}}}};
  g.json["animations"] = json::array();
  g.json["animations"].push_back(
      json{{"name", "turret"}, {"samplers", json::array({sampler})}, {"channels", json::array({channel})}});
  return gl::to_glb(g);
}

}  // namespace fo4::test::hkx
