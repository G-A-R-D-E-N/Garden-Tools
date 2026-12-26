#pragma once

#include "support_test_common.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "hkx_animation_fixture.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_test_fixture.hpp"
#include <cmath>
#include <limits>
#include <sstream>

// --- hknp_test_support.hpp ---
namespace fo4::test::hknp {

inline fo4::nif::HknpPackObject make_object(std::string class_name, std::size_t size) {
  fo4::nif::HknpPackObject object;
  object.class_name = std::move(class_name);
  object.bytes.assign(size, std::byte{0});
  return object;
}

inline void put_le(fo4::nif::HknpPackObject& object, std::size_t offset, std::uint32_t value, std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    object.bytes.at(offset + i) = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
  }
}

inline void put_u8(fo4::nif::HknpPackObject& object, std::size_t offset, std::uint8_t value) {
  object.bytes.at(offset) = std::byte{value};
}

inline void put_u16(fo4::nif::HknpPackObject& object, std::size_t offset, std::uint16_t value) {
  put_le(object, offset, value, 2);
}

inline void put_u32(fo4::nif::HknpPackObject& object, std::size_t offset, std::uint32_t value) {
  put_le(object, offset, value, 4);
}

inline void put_f32(fo4::nif::HknpPackObject& object, std::size_t offset, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  put_u32(object, offset, bits);
}

inline void put_vec3(fo4::nif::HknpPackObject& object, std::size_t offset, float x, float y, float z) {
  put_f32(object, offset, x);
  put_f32(object, offset + 4, y);
  put_f32(object, offset + 8, z);
}

inline void put_array(fo4::nif::HknpPackObject& object, std::size_t field, std::uint16_t count, std::size_t payload) {
  put_u16(object, field, count);
  put_u16(object, field + 2, static_cast<std::uint16_t>(payload - field));
}

inline void put_local(fo4::nif::HknpPackObject& object, std::size_t source, std::size_t target) {
  object.local.push_back(fo4::nif::HknpLocalFixup{static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target)});
}

inline void put_global(fo4::nif::HknpPackObject& object, std::size_t source, std::size_t target) {
  object.global.push_back(fo4::nif::HknpGlobalFixup{static_cast<std::uint32_t>(source), static_cast<std::uint32_t>(target)});
}

inline fo4::nif::HknpPackfile system_with_body(std::vector<fo4::nif::HknpPackObject> shapes) {
  fo4::nif::HknpPackObject root = make_object("hknpPhysicsSystemData", 0x200);
  put_local(root, 0x40, 0x80);
  put_u32(root, 0x48, 1);
  put_global(root, 0x80, 1);
  put_u32(root, 0x8c, 0x7fffffffU);
  fo4::nif::HknpPackfile pack;
  pack.objects.push_back(std::move(root));
  for (auto& shape : shapes) {
    pack.objects.push_back(std::move(shape));
  }
  return pack;
}

inline fo4::nif::HknpPackObject make_sphere(float radius, float x = 0.0f, float y = 0.0f, float z = 0.0f) {
  fo4::nif::HknpPackObject shape = make_object("hknpSphereShape", 0xA0);
  put_f32(shape, 0x14, radius);
  put_array(shape, 0x30, 4, 0x60);
  for (std::size_t v = 0; v < 4; ++v) {
    put_vec3(shape, 0x60 + 16 * v, x, y, z);
  }
  return shape;
}

inline std::uint32_t u32_in_object(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(object.bytes.at(offset + i))) << (8 * i);
  }
  return value;
}

inline float f32_in_object(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  const std::uint32_t bits = u32_in_object(object, offset);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

inline fo4::nif::HknpVec3 vec3_in_object(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  return {f32_in_object(object, offset), f32_in_object(object, offset + 4), f32_in_object(object, offset + 8)};
}

}

// --- hknp_mesh_walk.hpp ---
namespace hknp_mesh_walk {

struct Triangle {
  std::vector<fo4::nif::HknpVec3> corners;
  std::uint32_t material{0};
};

struct Walk {
  std::vector<std::size_t> leaves;
  bool in_range{true};
};

inline std::uint32_t u32_at(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(object.bytes.at(offset + i))) << (8 * i);
  }
  return value;
}

inline std::uint32_t local_target(const fo4::nif::HknpPackObject& object, std::size_t source) {
  for (const auto& fixup : object.local) {
    if (fixup.source == source) return fixup.target;
  }
  return 0xFFFFFFFFU;
}

inline Walk mesh_tree_leaves(const fo4::nif::HknpPackObject& data, std::uint32_t at, std::size_t nodes) {
  Walk walk;
  std::vector<std::size_t> pending{0};
  while (!pending.empty()) {
    const std::size_t index = pending.back();
    pending.pop_back();
    if (index >= nodes) {
      walk.in_range = false;
      continue;
    }
    const auto link = std::to_integer<std::uint8_t>(data.bytes.at(at + 4 * index + 3));
    if ((link & 1U) == 0) {
      walk.leaves.push_back(link / 2U);
      continue;
    }
    const std::size_t left = link / 2U;
    pending.push_back(index + 1);
    pending.push_back(index + 2 * left);
  }
  return walk;
}

inline Walk section_tree_leaves(const fo4::nif::HknpPackObject& data, std::uint32_t at, std::size_t nodes) {
  Walk walk;
  std::vector<std::size_t> pending{0};
  while (!pending.empty()) {
    const std::size_t index = pending.back();
    pending.pop_back();
    if (index >= nodes) {
      walk.in_range = false;
      continue;
    }
    const std::size_t node = at + 5 * index;
    const auto hi = std::to_integer<std::uint8_t>(data.bytes.at(node + 3));
    const auto lo = std::to_integer<std::uint8_t>(data.bytes.at(node + 4));
    const std::size_t value = (static_cast<std::size_t>(hi & 0x7FU) << 8) | lo;
    if ((hi & 0x80U) == 0) {
      walk.leaves.push_back(value);
      continue;
    }
    pending.push_back(index + 1);
    pending.push_back(index + 2 * value);
  }
  return walk;
}

inline float f32_at(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  const std::uint32_t bits = u32_at(object, offset);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

inline std::uint8_t u8_at(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  return std::to_integer<std::uint8_t>(object.bytes.at(offset));
}

struct BvhQueryResult {
  std::size_t visited_sections{0};
  std::size_t visited_prims{0};
  bool shared_vertices_split_valid{true};
  bool bounds_contain_prims{true};
  bool all_vertices_packed{true};
};

inline BvhQueryResult query_compressed_mesh_bvh(const fo4::nif::HknpPackObject& data,
                                                const fo4::nif::HknpVec3& query_min,
                                                const fo4::nif::HknpVec3& query_max) {
  BvhQueryResult out;
  struct Box {
    fo4::nif::HknpVec3 lo;
    fo4::nif::HknpVec3 hi;
  };
  const auto overlaps = [](const Box& a, const Box& b) {
    for (std::size_t k = 0; k < 3; ++k) {
      if (a.hi[k] < b.lo[k] || b.hi[k] < a.lo[k]) return false;
    }
    return true;
  };
  const auto child_box = [&data](const Box& parent, std::size_t node_offset) {
    Box child = parent;
    for (std::size_t a = 0; a < 3; ++a) {
      const auto byte = u8_at(data, node_offset + a);
      const float span = parent.hi[a] - parent.lo[a];
      const auto lo = static_cast<float>((byte >> 4) * (byte >> 4)) / 226.0f;
      const auto hi = static_cast<float>((byte & 0x0FU) * (byte & 0x0FU)) / 226.0f;
      child.lo[a] = parent.lo[a] + lo * span;
      child.hi[a] = parent.hi[a] - hi * span;
    }
    return child;
  };

  const Box query{query_min, query_max};
  const Box domain{{f32_at(data, 0x20), f32_at(data, 0x24), f32_at(data, 0x28)},
                   {f32_at(data, 0x30), f32_at(data, 0x34), f32_at(data, 0x38)}};
  const std::uint32_t st_at = local_target(data, 0x10);
  const std::size_t st_nodes = u32_at(data, 0x18);
  const std::uint32_t sec_base = local_target(data, 0x50);
  const std::uint32_t prim_base = local_target(data, 0x60);
  const std::uint32_t packed_base = local_target(data, 0x80);
  const std::size_t packed_total = u32_at(data, 0x88);

  std::vector<std::pair<std::size_t, Box>> sec_stack{{0, domain}};
  while (!sec_stack.empty()) {
    const auto [idx, parent_box] = sec_stack.back();
    sec_stack.pop_back();
    if (idx >= st_nodes) {
      out.bounds_contain_prims = false;
      continue;
    }
    const std::size_t node = st_at + 5 * idx;
    const Box own = child_box(parent_box, node);
    if (!overlaps(own, query)) continue;
    const auto hi = u8_at(data, node + 3);
    const auto lo = u8_at(data, node + 4);
    const std::size_t value = (static_cast<std::size_t>(hi & 0x7FU) << 8) | lo;
    if ((hi & 0x80U) != 0) {
      sec_stack.push_back({idx + 1, own});
      sec_stack.push_back({idx + 2 * value, own});
      continue;
    }

    ++out.visited_sections;
    const std::size_t rec = sec_base + 0x60 * value;
    const std::uint32_t mt_at = local_target(data, rec);
    const std::size_t mt_nodes = u32_at(data, rec + 0x08);
    const Box sec_box{{f32_at(data, rec + 0x10), f32_at(data, rec + 0x14), f32_at(data, rec + 0x18)},
                      {f32_at(data, rec + 0x20), f32_at(data, rec + 0x24), f32_at(data, rec + 0x28)}};
    const fo4::nif::HknpVec3 cmin{f32_at(data, rec + 0x30), f32_at(data, rec + 0x34), f32_at(data, rec + 0x38)};
    const fo4::nif::HknpVec3 step{f32_at(data, rec + 0x3c), f32_at(data, rec + 0x40), f32_at(data, rec + 0x44)};
    const std::uint32_t first_packed = u32_at(data, rec + 0x48);
    const std::uint32_t shared_word = u32_at(data, rec + 0x4c);
    const std::uint32_t packed_limit = shared_word & 0xFFU;
    const std::uint32_t num_packed = u8_at(data, rec + 0x58);
    const std::uint32_t first_prim = u32_at(data, rec + 0x50) >> 8;
    if (packed_limit != num_packed) out.shared_vertices_split_valid = false;

    std::vector<std::pair<std::size_t, Box>> prim_stack{{0, sec_box}};
    while (!prim_stack.empty()) {
      const auto [pidx, pparent] = prim_stack.back();
      prim_stack.pop_back();
      if (pidx >= mt_nodes) {
        out.bounds_contain_prims = false;
        continue;
      }
      const std::size_t pnode = mt_at + 4 * pidx;
      const Box pown = child_box(pparent, pnode);
      if (!overlaps(pown, query)) continue;
      const auto link = u8_at(data, pnode + 3);
      if ((link & 1U) != 0) {
        prim_stack.push_back({pidx + 1, pown});
        prim_stack.push_back({pidx + (link & ~1U), pown});
        continue;
      }
      ++out.visited_prims;
      const std::size_t prim = first_prim + (link >> 1);
      const std::size_t pat = prim_base + 4 * prim;
      for (std::size_t corner = 0; corner < 4; ++corner) {
        const std::uint32_t local_v = u8_at(data, pat + corner);
        if (local_v >= packed_limit || first_packed + local_v >= packed_total) {
          out.all_vertices_packed = false;
          continue;
        }
        const std::uint32_t word = u32_at(data, packed_base + 4 * (first_packed + local_v));
        const fo4::nif::HknpVec3 pos{
            cmin[0] + static_cast<float>(word & 0x7FFU) * step[0],
            cmin[1] + static_cast<float>((word >> 11) & 0x7FFU) * step[1],
            cmin[2] + static_cast<float>((word >> 22) & 0x3FFU) * step[2],
        };
        for (std::size_t a = 0; a < 3; ++a) {
          const float eps = std::max(1.0e-4f, std::fabs(sec_box.hi[a] - sec_box.lo[a]) * 1.0e-4f);
          if (pos[a] < pown.lo[a] - eps || pos[a] > pown.hi[a] + eps) out.bounds_contain_prims = false;
        }
      }
    }
  }
  return out;
}

inline std::vector<Triangle> triangles_of(const fo4::nif::HknpShape& shape) {
  std::vector<Triangle> out;
  out.reserve(shape.mesh_triangles.size());
  for (const auto& tri : shape.mesh_triangles) {
    Triangle t;
    const std::size_t used = tri.quad ? 4 : 3;
    for (std::size_t k = 0; k < used; ++k) t.corners.push_back(shape.mesh_vertices.at(tri.indices[k]));
    t.material = tri.material_crc;
    out.push_back(std::move(t));
  }
  return out;
}

inline float distance(const fo4::nif::HknpVec3& a, const fo4::nif::HknpVec3& b) {
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

struct MatchResult {
  std::size_t matched{0};
  std::size_t unmatched{0};
  float worst{0.0f};
  std::string first_unmatched;
};

inline std::string describe_triangle(const Triangle& triangle) {
  std::ostringstream out;
  for (const auto& corner : triangle.corners) out << " (" << corner[0] << ' ' << corner[1] << ' ' << corner[2] << ')';
  out << " material " << triangle.material;
  return out.str();
}

inline std::string describe_unmatched(const Triangle& in, const std::vector<Triangle>& output, float tol) {
  float best = std::numeric_limits<float>::max();
  const Triangle* nearest = nullptr;
  for (const auto& candidate : output) {
    float worst_corner = 0.0f;
    for (const auto& corner : in.corners) {
      float closest = std::numeric_limits<float>::max();
      for (const auto& other : candidate.corners) closest = std::min(closest, distance(corner, other));
      worst_corner = std::max(worst_corner, closest);
    }
    if (worst_corner < best) {
      best = worst_corner;
      nearest = &candidate;
    }
  }
  std::ostringstream out;
  out << "tolerance " << tol << ", input" << describe_triangle(in);
  if (nearest != nullptr) out << ", nearest output off by " << best << ":" << describe_triangle(*nearest);
  return out.str();
}

inline float min_x(const Triangle& triangle) {
  float lowest = std::numeric_limits<float>::max();
  for (const auto& corner : triangle.corners) lowest = std::min(lowest, corner[0]);
  return lowest;
}

inline MatchResult match_triangles(const std::vector<Triangle>& input, std::vector<Triangle> output, float tol) {
  std::sort(output.begin(), output.end(), [](const Triangle& a, const Triangle& b) {
    return min_x(a) < min_x(b);
  });
  std::vector<bool> used(output.size(), false);
  MatchResult result;
  for (const auto& in : input) {
    const float lo = min_x(in) - tol;
    const auto first = std::lower_bound(output.begin(), output.end(), lo, [](const Triangle& t, float value) {
      return min_x(t) < value;
    });
    bool found = false;
    float best = std::numeric_limits<float>::max();
    std::size_t best_index = 0;
    for (auto it = first; it != output.end() && min_x(*it) <= min_x(in) + tol; ++it) {
      const std::size_t index = static_cast<std::size_t>(it - output.begin());
      if (used[index] || it->material != in.material || it->corners.size() != in.corners.size()) continue;
      float worst_corner = 0.0f;
      bool all = true;
      for (const auto& corner : in.corners) {
        float nearest = std::numeric_limits<float>::max();
        for (const auto& other : it->corners) nearest = std::min(nearest, distance(corner, other));
        if (nearest > tol) {
          all = false;
          break;
        }
        worst_corner = std::max(worst_corner, nearest);
      }
      if (all && worst_corner < best) {
        best = worst_corner;
        best_index = index;
        found = true;
      }
    }
    if (found) {
      used[best_index] = true;
      ++result.matched;
      result.worst = std::max(result.worst, best);
    } else {
      ++result.unmatched;
      if (result.first_unmatched.empty()) result.first_unmatched = describe_unmatched(in, output, tol);
    }
  }
  return result;
}

}

// --- hkx_motion_fixture.hpp ---
namespace fo4::test::hkx {

enum class SampleLink : std::uint8_t { Linked, NoPointer, Truncated };

struct MotionSpec {
  std::string frame_class{"hkaDefaultAnimatedReferenceFrame"};
  std::array<float, 3> up{0.0f, 0.0f, 1.0f};
  std::array<float, 3> forward{0.0f, 1.0f, 0.0f};
  float duration{2.0f};
  std::vector<std::array<float, 4>> samples;
  std::uint8_t frame_type{0};
  // Invariant: NoPointer drops the sample fixup and Truncated counts four samples too many.
  SampleLink sample_link{SampleLink::Linked};
  bool second_clip{false};
  bool link_frame{true};
};

// Constraint: read_extracted_motion selects the clip first, so the clip must be a supported class.
inline std::vector<std::byte> motion_packfile(const std::optional<MotionSpec>& spec) {
  std::vector<std::byte> names;
  const auto clip_name = add_class_name(names, signature_of("hkaInterleavedUncompressedAnimation"),
                                        "hkaInterleavedUncompressedAnimation");
  std::vector<std::byte> data(fo4::hkx::find_layout("hkaInterleavedUncompressedAnimation")->size, std::byte{0});
  std::vector<std::uint32_t> local;
  std::vector<std::uint32_t> virtuals{0, 0, clip_name};

  if (spec) {
    const auto frame_name = add_class_name(names, signature_of(spec->frame_class.c_str()), spec->frame_class);
    const std::size_t frame_at = data.size();
    data.resize(frame_at + fo4::hkx::find_layout(spec->frame_class.c_str())->size, std::byte{0});
    if (spec->link_frame) link(local, member_at("hkaAnimation", "extractedMotion"), frame_at);
    virtuals.insert(virtuals.end(), {static_cast<std::uint32_t>(frame_at), 0u, frame_name});
    data[frame_at + member_at("hkaAnimatedReferenceFrame", "frameType")] = std::byte{spec->frame_type};

    if (spec->frame_class == "hkaDefaultAnimatedReferenceFrame") {
      const char* default_frame = "hkaDefaultAnimatedReferenceFrame";
      for (std::size_t axis = 0; axis < 3; ++axis) {
        patch_float(data, frame_at + member_at(default_frame, "up") + 4 * axis, spec->up[axis]);
        patch_float(data, frame_at + member_at(default_frame, "forward") + 4 * axis, spec->forward[axis]);
      }
      patch_float(data, frame_at + member_at(default_frame, "duration"), spec->duration);

      const std::size_t samples_at = data.size();
      for (const auto& sample : spec->samples) {
        for (const float value : sample) put_float(data, value);
      }
      const std::size_t samples_field = frame_at + member_at(default_frame, "referenceFrameSamples");
      if (spec->sample_link != SampleLink::NoPointer) link(local, samples_field, samples_at);
      set_count(data, samples_field, spec->samples.size() + (spec->sample_link == SampleLink::Truncated ? 4u : 0u));
    }
    if (spec->second_clip) {
      const std::size_t second_at = data.size();
      data.resize(second_at + fo4::hkx::find_layout("hkaInterleavedUncompressedAnimation")->size, std::byte{0});
      virtuals.insert(virtuals.end(), {static_cast<std::uint32_t>(second_at), 0u, clip_name});
    }
  }

  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, std::move(virtuals)},
  });
}

}  // namespace fo4::test::hkx

// --- hkx_behavior_edit_support.hpp ---
namespace fo4::test::hkx {

using namespace fo4::hkx;

inline HkxStatus decode(const std::vector<std::byte>& bytes, HkxGraphModel& model) {
  HkxPackfile packfile;
  const HkxStatus status = read_packfile(bytes, packfile);
  if (status != HkxStatus::Ok) return status;
  return read_behavior_model(packfile, model);
}

inline HkxGraphModel decode_ok(const BehaviorFixtureOptions& options = {}) {
  HkxGraphModel model;
  EXPECT_EQ(decode(behavior_graph_packfile(options), model), HkxStatus::Ok);
  return model;
}

struct EditRun {
  fo4::hkx::HkxBehaviorEditReport report;
  std::vector<std::byte> out;
  HkxGraphModel model;
};

inline EditRun run_edits(const std::vector<std::byte>& bytes, const std::vector<HkxBehaviorEdit>& edits) {
  EditRun run;
  run.report = apply_behavior_edits(bytes, edits, run.out);
  if (run.report.ok) { EXPECT_EQ(decode(run.out, run.model), HkxStatus::Ok); }
  return run;
}

inline HkxGraphTransition row(std::int32_t event, std::int32_t to) {
  HkxGraphTransition transition;
  transition.event_id = event;
  transition.to_state_id = to;
  transition.priority = 4;
  transition.flags = 0x0800;
  return transition;
}

inline HkxBehaviorEdit transition_edit(HkxBehaviorEditKind kind, std::int32_t state, std::size_t index,
                                const HkxGraphTransition& transition = {}) {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.state = state;
  edit.index = index;
  edit.transition = transition;
  return edit;
}

inline HkxBehaviorEdit event_edit(HkxBehaviorEditKind kind, std::size_t index, const std::string& name, std::uint32_t flags = 0) {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.index = index;
  edit.name = name;
  edit.flags = flags;
  return edit;
}

inline constexpr std::uint32_t kBlenderOwner = static_cast<std::uint32_t>(fo4::hkx::HkxGraphOwnerKind::Blender);

inline HkxBehaviorEdit binding_row_edit(HkxBehaviorEditKind kind, std::size_t index, std::int32_t value = 0,
                                 std::uint32_t owner_kind = 0, const std::string& path = "") {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.index = index;
  edit.value = value;
  edit.flags = owner_kind;
  edit.name = path;
  return edit;
}

inline HkxBehaviorEdit child_edit(HkxBehaviorEditKind kind, std::size_t index, std::int32_t node = -1, float real = std::numeric_limits<float>::quiet_NaN(), std::int32_t value = 0) {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.index = index;
  edit.node = node;
  edit.real = real;
  edit.value = value;
  return edit;
}

inline std::int32_t node_named(const HkxGraphModel& model, const std::string& name) {
  for (std::size_t i = 0; i < model.nodes.size(); ++i) {
    if (model.nodes[i].name == name) return static_cast<std::int32_t>(i);
  }
  return -1;
}
}
