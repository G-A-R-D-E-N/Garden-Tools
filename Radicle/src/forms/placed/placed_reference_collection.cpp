#include "fo4/forms/cell_edit.hpp"

#include "fo4/binary/raw.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/placed_reference_batch.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include "fo4/forms/placed_reference_authoring.hpp"

namespace fo4::forms {
namespace {

bool is_static_base(const std::string& type) { return type == "STAT" || type == "MSTT"; }

bool refused_for_pack_in(const std::string& type) { return type == "NPC_" || type == "PKIN"; }

std::vector<std::byte> u32_data(std::uint32_t value) {
  std::vector<std::byte> data(4);
  binary::raw::write_u32(data, 0, value);
  return data;
}

std::int16_t clamp_i16(float value) {
  const auto rounded = std::floor(value);
  return static_cast<std::int16_t>(std::clamp(rounded, -32768.0f, 32767.0f));
}

float base_radius(const Record& base) {
  for (const auto& sub : base.subrecords) {
    if (sub.signature != Signature::from_string("OBND") || sub.data.size() != 12) continue;
    float reach = 0.0f;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const auto low = binary::raw::read_i16(sub.data, axis * 2);
      const auto high = binary::raw::read_i16(sub.data, 6 + axis * 2);
      const auto extent = static_cast<float>(std::max(std::abs(static_cast<int>(low)), std::abs(static_cast<int>(high))));
      reach += extent * extent;
    }
    return std::sqrt(reach);
  }
  return 0.0f;
}

std::vector<std::byte> bounds_data(const fo4::env::Environment& env, const CollectionPlan& plan) {
  float low[3] = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
  float high[3] = {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
  for (const auto& member : plan.members) {
    const auto* base = env.winner(member.base);
    const float radius = base != nullptr && base->record != nullptr ? base_radius(*base->record) * std::abs(member.scale) : 0.0f;
    const float at[3] = {member.transform.x - plan.pivot[0], member.transform.y - plan.pivot[1], member.transform.z - plan.pivot[2]};
    for (int axis = 0; axis < 3; ++axis) {
      low[axis] = std::min(low[axis], at[axis] - radius);
      high[axis] = std::max(high[axis], at[axis] + radius);
    }
  }
  std::vector<std::byte> data(12);
  for (int axis = 0; axis < 3; ++axis) {
    binary::raw::write_i16(data, axis * 2, clamp_i16(low[axis]));
    binary::raw::write_i16(data, 6 + axis * 2, clamp_i16(std::ceil(high[axis])));
  }
  return data;
}

Subrecord sub(const char* signature, std::vector<std::byte> data) {
  return Subrecord{Signature::from_string(signature), std::move(data), false};
}

PositionRotation relative(const CollectionMember& member, const std::array<float, 3>& pivot) {
  auto out = member.transform;
  out.x -= pivot[0];
  out.y -= pivot[1];
  out.z -= pivot[2];
  return out;
}

}  // namespace

CollectionPlan plan_collection(const fo4::env::Environment& env,
                               CollectionKind kind,
                               std::span<const FormKey> references,
                               const std::optional<std::array<float, 3>>& pivot) {
  if (references.size() > k_batch_target_limit) throw PlacedReferenceError("too many references for one collection");
  CollectionPlan plan;
  plan.kind = kind;
  std::unordered_set<FormKey> seen;
  std::optional<FormKey> cell;
  for (const auto& key : references) {
    if (!seen.insert(key).second) continue;
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record == nullptr || winner->record->header.flags.is_deleted() ||
        !is_placed_reference_signature(winner->record->header.signature)) {
      plan.skipped.push_back(key.to_string() + ": not a live placed reference");
      continue;
    }
    if (winner->record->header.signature != Signature::from_string("REFR")) {
      plan.refused.push_back(key.to_string() + ": only plain object references can be collected");
      continue;
    }
    fo4::env::PlacedReferenceData data;
    try {
      data = fo4::env::decode_placed_reference(env, *winner);
    } catch (const std::exception&) {
      plan.skipped.push_back(key.to_string() + ": the reference could not be read");
      continue;
    }
    if (!data.base || !data.position || !data.rotation) {
      plan.skipped.push_back(key.to_string() + ": the reference has no base or position");
      continue;
    }
    const auto* base = env.winner(*data.base);
    const std::string type = base != nullptr && base->record != nullptr ? base->record->header.signature.to_string() : "";
    if (type.empty()) {
      plan.refused.push_back(key.to_string() + ": base " + data.base->to_string() + " is not in the load order");
      continue;
    }
    if (kind == CollectionKind::static_collection ? !is_static_base(type) : refused_for_pack_in(type)) {
      plan.refused.push_back(key.to_string() + ": a " + type + " base cannot go in " +
                             (kind == CollectionKind::static_collection ? "a static collection" : "a pack-in"));
      continue;
    }
    const auto owner = env.cell_of(*winner);
    if (!owner) {
      plan.skipped.push_back(key.to_string() + ": the reference is not in a cell");
      continue;
    }
    if (cell && *cell != *owner) throw PlacedReferenceError("the chosen references are in more than one cell");
    cell = *owner;
    CollectionMember member;
    member.reference = key;
    member.base = *data.base;
    member.base_type = type;
    member.transform = PositionRotation{(*data.position)[0], (*data.position)[1], (*data.position)[2],
                                        (*data.rotation)[0], (*data.rotation)[1], (*data.rotation)[2]};
    member.scale = data.scale.value_or(1.0f);
    plan.members.push_back(std::move(member));
  }
  if (cell) plan.cell = *cell;
  if (pivot) {
    plan.pivot = *pivot;
  } else if (!plan.members.empty()) {
    float sum_x = 0.0f;
    float sum_y = 0.0f;
    float low_z = std::numeric_limits<float>::max();
    for (const auto& member : plan.members) {
      sum_x += member.transform.x;
      sum_y += member.transform.y;
      low_z = std::min(low_z, member.transform.z);
    }
    const auto count = static_cast<float>(plan.members.size());
    plan.pivot = {sum_x / count, sum_y / count, low_z};
  }
  return plan;
}

CollectionResult apply_collection(Plugin& patch,
                                  const fo4::env::Environment& env,
                                  const CollectionPlan& plan,
                                  const CollectionOptions& options) {
  if (!plan.refused.empty()) throw PlacedReferenceError("the collection has members that cannot be used: " + plan.refused.front());
  if (plan.members.empty()) throw PlacedReferenceError("the collection has no members");
  if (options.editor_id.empty()) throw PlacedReferenceError("the collection needs an editor ID");

  auto next = patch;
  assign_record_form_keys(next);
  CollectionResult result;
  result.members = plan.members.size();
  const bool scol = plan.kind == CollectionKind::static_collection;

  std::optional<FormKey> content_cell;
  if (scol) {
    result.record = create_local_record(next, Signature::from_string("SCOL"),
                                        {sub("EDID", encode_zstring(options.editor_id)), sub("OBND", bounds_data(env, plan))});
    std::vector<FormKey> order;
    for (const auto& member : plan.members) {
      if (std::find(order.begin(), order.end(), member.base) == order.end()) order.push_back(member.base);
    }
    const StaticPartTargetResolver resolver = [&](const FormKey& key) -> const Record* {
      const auto* winner = env.winner(key);
      return winner == nullptr ? nullptr : winner->record;
    };
    for (const auto& base : order) {
      std::vector<StaticPlacementView> placements;
      for (const auto& member : plan.members) {
        if (member.base != base) continue;
        const auto at = relative(member, plan.pivot);
        placements.push_back(StaticPlacementView{at.x, at.y, at.z, at.rx, at.ry, at.rz, member.scale});
      }
      add_static_collection_part(next, result.record, base, placements, resolver);
    }
  } else {
    content_cell = create_interior_cell(next, options.editor_id + "Cell");
    if (auto* cell_record = fo4::detail::find_mutable_record(next, *content_cell)) {
      for (auto& data : cell_record->subrecords) {
        if (data.signature == Signature::from_string("DATA")) data.data = {std::byte{0x01}, std::byte{0x04}};
      }
    }
    for (const auto& member : plan.members) {
      PlacedReferenceCreation creation;
      creation.cell = *content_cell;
      creation.base = member.base;
      creation.transform = relative(member, plan.pivot);
      creation.persistent = false;
      const auto key = create_placed_reference(next, creation);
      if (member.scale != 1.0f) set_placed_reference_scale(next, key, member.scale);
    }
    const auto cell_id = encode_plugin_form_id(*content_cell, plugin_form_id_context(next));
    result.record = create_local_record(next, Signature::from_string("PKIN"),
                                        {sub("EDID", encode_zstring(options.editor_id)), sub("OBND", bounds_data(env, plan)),
                                         sub("CNAM", u32_data(cell_id.value())), sub("VNAM", u32_data(0))});
    result.pack_in_cell = content_cell;
  }

  if (options.replace_members) {
    if (find_record(next, plan.cell) == nullptr) {
      const auto* cell = env.winner(plan.cell);
      if (cell == nullptr || copy_cell_as_override(next, env.plugin(cell->plugin), plan.cell) != CellOverrideStatus::inserted) {
        throw PlacedReferenceError("the cell " + plan.cell.to_string() + " could not be overridden");
      }
    }
    PlacedReferenceCreation creation;
    creation.cell = plan.cell;
    creation.base = result.record;
    creation.transform = PositionRotation{plan.pivot[0], plan.pivot[1], plan.pivot[2], 0.0f, 0.0f, 0.0f};
    creation.persistent = false;
    creation.cell_is_override = true;
    result.replacement = create_placed_reference(next, creation);
    for (const auto& member : plan.members) {
      const auto deleted = delete_placed_reference(next, env, member.reference);
      if (deleted.status == DeleteStatus::referenced || deleted.status == DeleteStatus::reference_missing) {
        result.skipped.push_back(member.reference.to_string() + ": could not be deleted, so it stays beside the new reference");
      }
    }
  }
  next.original_range.clear();
  patch = std::move(next);
  return result;
}

}  // namespace fo4::forms

// --- merged from placed/placed_reference_occlusion_box.cpp ---
namespace fo4::forms {
namespace {

using Vec = std::array<float, 3>;
using Mat = std::array<std::array<float, 3>, 3>;

Mat euler_matrix(float rx, float ry, float rz) {
  const float cx = std::cos(rx), sx = std::sin(rx), cy = std::cos(ry), sy = std::sin(ry), cz = std::cos(rz), sz = std::sin(rz);
  return {{{cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
           {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
           {-sy, cy * sx, cy * cx}}};
}

Mat multiply(const Mat& a, const Mat& b) {
  Mat out{};
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) {
      for (std::size_t k = 0; k < 3; ++k) out[r][c] += a[r][k] * b[k][c];
    }
  }
  return out;
}

Vec rotate(const Mat& m, const Vec& v) {
  return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2], m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
          m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

Vec euler_of(const Mat& m) {
  const float sy = std::clamp(-m[2][0], -1.0f, 1.0f);
  const float ry = std::asin(sy);
  if (std::abs(sy) < 0.99999f) return {std::atan2(m[2][1], m[2][2]), ry, std::atan2(m[1][0], m[0][0])};
  return {std::atan2(-m[1][2], m[1][1]), ry, 0.0f};
}

// Requires: columns are the plane width axis, plane normal axis and plane height axis in box space; each is one box axis.
Mat face_basis(std::size_t axis) {
  if (axis == 0) return {{{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
  if (axis == 2) return {{{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}}};
  return {{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
}

float extent_along(const Mat& basis, std::size_t column, const Vec& half) {
  float out = 0.0f;
  for (std::size_t row = 0; row < 3; ++row) out += std::abs(basis[row][column]) * half[row];
  return out;
}

// Requires: the vector has exactly one non-zero component; the result indexes faces ordered +X, -X, +Y, -Y, +Z, -Z.
std::size_t face_index(const Vec& direction) {
  std::size_t axis = 0;
  for (std::size_t i = 1; i < 3; ++i) {
    if (std::abs(direction[i]) > std::abs(direction[axis])) axis = i;
  }
  return axis * 2 + (direction[axis] < 0.0f ? 1 : 0);
}

}  // namespace

std::vector<FormKey> create_occlusion_box(Plugin& patch, const fo4::env::Environment& env, const OcclusionBoxSpec& spec) {
  for (const auto extent : spec.half_extents) {
    if (!std::isfinite(extent) || !(extent > 0.0f)) throw PlacedReferenceError("an occlusion box needs a positive size on every axis");
  }
  const auto rotation = euler_matrix(spec.transform.rx, spec.transform.ry, spec.transform.rz);
  struct Face {
    PlaneEdit plane;
    std::array<std::optional<FormKey>, 4> neighbours;
  };
  std::array<Face, 6> faces{};
  std::array<AuthoredSpec, 6> specs{};
  for (std::size_t index = 0; index < 6; ++index) {
    const std::size_t axis = index / 2;
    const float sign = index % 2 == 0 ? 1.0f : -1.0f;
    const auto basis = face_basis(axis);
    Vec centre{};
    centre[axis] = sign * spec.half_extents[axis];
    const auto world_centre = rotate(rotation, centre);
    const auto euler = euler_of(multiply(rotation, basis));
    auto& authored = specs[index];
    authored.kind = AuthoredKind::occlusion_plane;
    authored.cell = spec.cell;
    authored.base = spec.base;
    authored.transform = {spec.transform.x + world_centre[0], spec.transform.y + world_centre[1], spec.transform.z + world_centre[2],
                          euler[0], euler[1], euler[2]};
    authored.width = 2.0f * extent_along(basis, 0, spec.half_extents);
    authored.height = 2.0f * extent_along(basis, 2, spec.half_extents);
    faces[index].plane.width = authored.width;
    faces[index].plane.height = authored.height;
    faces[index].plane.position = {authored.transform.x, authored.transform.y, authored.transform.z};
    faces[index].plane.rotation = axis_angle_from_euler(euler[0], euler[1], euler[2]);
  }

  auto next = patch;
  std::vector<FormKey> keys;
  keys.reserve(6);
  for (const auto& authored : specs) keys.push_back(create_authored_reference(next, env, authored));
  for (std::size_t index = 0; index < 6; ++index) {
    const auto basis = face_basis(index / 2);
    const Vec right{basis[0][0], basis[1][0], basis[2][0]};
    const Vec top{basis[0][2], basis[1][2], basis[2][2]};
    const Vec left{-right[0], -right[1], -right[2]};
    const Vec bottom{-top[0], -top[1], -top[2]};
    auto& links = faces[index].neighbours;
    links[0] = keys[face_index(right)];
    links[1] = keys[face_index(left)];
    links[2] = keys[face_index(bottom)];
    links[3] = keys[face_index(top)];
    set_placed_reference_occlusion_plane(next, keys[index], faces[index].plane, links);
  }
  patch = std::move(next);
  return keys;
}

}  // namespace fo4::forms
