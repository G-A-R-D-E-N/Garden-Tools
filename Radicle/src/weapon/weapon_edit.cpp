#include "weapon_internal.hpp"

#include "../nif/write/write_edit_internal.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/structure.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <set>
#include <stdexcept>

namespace fo4::weapon::detail {
namespace {

using nif::write_detail::Bytes;

constexpr float k_unchanged = 1.0e-5f;
constexpr std::size_t k_av_transform_at = 16;
constexpr std::size_t k_av_transform_floats = 13;
constexpr std::uint32_t k_no_ref = 0xFFFFFFFFU;
constexpr std::uint32_t k_node_flags = 0xEU;

struct Placement {
  std::map<std::uint32_t, nif::Transform> blocks;
  std::vector<PlacedPoint> points;
  std::set<std::uint32_t> kept{};
};

std::array<float, k_av_transform_floats> floats(const nif::Transform& value) {
  std::array<float, k_av_transform_floats> out{};
  std::copy(std::begin(value.t), std::end(value.t), out.begin());
  std::copy(std::begin(value.r), std::end(value.r), out.begin() + 3);
  out[12] = value.s;
  return out;
}

bool same(const nif::Transform& a, const nif::Transform& b) {
  const auto left = floats(a);
  const auto right = floats(b);
  return std::equal(left.begin(), left.end(), right.begin(),
                    [](float x, float y) { return std::fabs(x - y) <= k_unchanged; });
}

// Invariant: placement holds a world transform for the root and every scene block of nif.
Bytes place(const nif::NifFile& nif, const Placement& placement) {
  auto model = nif::write_detail::load_model(nif);
  for (const auto block : scene_blocks(nif)) {
    const auto parent = static_cast<std::uint32_t>(nif.parent(block));
    const auto local = compose(inverse(placement.blocks.at(parent)), placement.blocks.at(block));
    if (placement.kept.contains(block) || same(local, nif::block_transform(nif, block))) continue;
    const auto at = nif::edit_detail::extra_offset(nif, model, block, 4, k_av_transform_at);
    nif::edit_detail::check_field(nif, model, block, at, k_av_transform_floats * 4);
    const auto values = floats(local);
    for (std::size_t i = 0; i < values.size(); ++i) {
      nif::write_detail::write_int(model.blocks[block], at + i * 4, std::bit_cast<std::uint32_t>(values[i]));
    }
  }
  auto bytes = nif::write_detail::serialize(model);
  const auto placed = nif::read_nif(bytes);

  auto ops = nlohmann::json::array();
  for (const auto& point : placement.points) {
    const auto node = find_node(placed, point.parent);
    const auto parent = placement.blocks.at(node ? *node : root_block(placed));
    const auto local = compose(inverse(parent), point.world);
    const auto stored = nif::read_connect_parents(placed, point.block).points.at(point.index);
    const auto before = quat_transform(stored.rotation[0], stored.rotation[1], stored.rotation[2], stored.rotation[3],
                                       stored.translation, stored.scale);
    if (same(local, before)) continue;
    const auto rotation = rotation_wxyz(local.r);
    const auto set = [&](const char* field, nlohmann::json value) {
      ops.push_back({{"op", "set"}, {"block", point.block}, {"index", point.index}, {"field", field},
                     {"value", std::move(value)}});
    };
    set("translation", {local.t[0], local.t[1], local.t[2]});
    set("rotation", {rotation[0], rotation[1], rotation[2], rotation[3]});
    set("scale", local.s);
  }
  if (ops.empty()) return bytes;
  return nif::apply_connect_point_edits_json(placed, ops.dump());
}

std::map<std::uint32_t, nif::Transform> world_transforms(const nif::NifFile& nif) {
  std::map<std::uint32_t, nif::Transform> out;
  const auto root = root_block(nif);
  out.emplace(root, nif::shape_to_world(nif, root));
  for (const auto block : scene_blocks(nif)) out.emplace(block, nif::shape_to_world(nif, block));
  return out;
}

std::set<std::uint32_t> skinned_shapes(const nif::NifFile& nif, const std::set<std::uint32_t>& blocks) {
  std::set<std::uint32_t> out;
  for (const auto block : blocks) {
    if (nif::is_shape_block_type(nif.blocks()[block].type) && nif::read_shape(nif, block).skin_ref >= 0) {
      out.insert(block);
    }
  }
  return out;
}

Bytes add_node(const nif::NifFile& nif, std::uint32_t parent, const std::string& name, std::uint32_t* added) {
  auto model = nif::write_detail::load_model(nif);
  const auto name_index = nif::write_detail::intern_string(model, name);
  const auto strung = nif::read_nif(nif::write_detail::serialize(model));
  Bytes payload;
  const auto put = [&payload](std::uint32_t value) { nif::write_detail::append_int(payload, value); };
  put(static_cast<std::uint32_t>(name_index));
  put(0);
  put(k_no_ref);
  put(k_node_flags);
  for (const float value : floats(nif::Transform{})) put(std::bit_cast<std::uint32_t>(value));
  put(k_no_ref);
  put(0);
  *added = static_cast<std::uint32_t>(strung.blocks().size());
  return nif::add_block(strung, parent, "NiNode", payload);
}

std::string point_parent(const nif::NifFile& reference, const std::string& parent) {
  const auto root = block_name(reference, root_block(reference));
  return parent == root ? std::string() : parent;
}

std::vector<PlacedPoint> missing_points(const nif::NifFile& reference, const nif::NifFile& attachment) {
  std::set<std::string> present;
  for (const auto& point : placed_points(attachment)) present.insert(lower(point.name));
  std::vector<PlacedPoint> out;
  for (auto& point : placed_points(reference)) {
    if (present.insert(lower(point.name)).second) out.push_back(std::move(point));
  }
  return out;
}

std::optional<std::uint32_t> first_block(const nif::NifFile& nif, std::string_view type) {
  for (const auto block : nif::connect_point_blocks(nif)) {
    if (nif.blocks()[block].type == type) return block;
  }
  return std::nullopt;
}

Bytes append_points(const nif::NifFile& fitted, const nif::NifFile& reference, const std::vector<PlacedPoint>& points) {
  if (points.empty()) return fitted.bytes();
  const auto root = root_block(fitted);
  auto bytes = fitted.bytes();
  if (!first_block(fitted, nif::k_connect_parents_type)) {
    const auto name = nif::read_connect_parents(reference, points.front().block).name;
    auto model = nif::write_detail::load_model(fitted);
    const auto index = nif::write_detail::intern_string(model, name);
    const auto strung = nif::read_nif(nif::write_detail::serialize(model));
    Bytes payload;
    nif::write_detail::append_int(payload, static_cast<std::uint32_t>(index));
    nif::write_detail::append_int(payload, std::uint32_t{0});
    bytes = nif::add_extra_data(strung, root, nif::k_connect_parents_type, payload);
  }
  const auto holder = nif::read_nif(bytes);
  const auto target = first_block(holder, nif::k_connect_parents_type).value();
  auto ops = nlohmann::json::array();
  for (const auto& point : points) {
    const auto wanted = point_parent(reference, point.parent);
    const auto node = wanted.empty() ? std::optional<std::uint32_t>(root) : find_node(holder, wanted);
    if (!node) throw std::invalid_argument("connect point '" + point.name + "' has no parent node '" + wanted + "'");
    const auto local = compose(inverse(nif::shape_to_world(holder, *node)), point.world);
    const auto rotation = rotation_wxyz(local.r);
    ops.push_back({{"op", "add"},
                   {"block", target},
                   {"value",
                    {{"parent", block_name(holder, *node)},
                     {"name", point.name},
                     {"rotation", {rotation[0], rotation[1], rotation[2], rotation[3]}},
                     {"translation", {local.t[0], local.t[1], local.t[2]}},
                     {"scale", local.s}}}});
  }
  return nif::apply_connect_point_edits_json(holder, ops.dump());
}

Bytes append_child_names(const nif::NifFile& fitted, const nif::NifFile& reference) {
  std::set<std::string> present;
  for (const auto block : nif::connect_point_blocks(fitted)) {
    if (fitted.blocks()[block].type != nif::k_connect_children_type) continue;
    for (const auto& name : nif::read_connect_children(fitted, block).names) present.insert(lower(name));
  }
  std::optional<nif::ConnectChildren> wanted;
  for (const auto block : nif::connect_point_blocks(reference)) {
    if (reference.blocks()[block].type != nif::k_connect_children_type) continue;
    const auto stored = nif::read_connect_children(reference, block);
    if (!wanted) wanted = nif::ConnectChildren{stored.name, stored.skinned, {}};
    for (const auto& name : stored.names) {
      if (present.insert(lower(name)).second) wanted->names.push_back(name);
    }
  }
  if (!wanted || wanted->names.empty()) return fitted.bytes();
  auto bytes = fitted.bytes();
  if (!first_block(fitted, nif::k_connect_children_type)) {
    auto model = nif::write_detail::load_model(fitted);
    const auto index = nif::write_detail::intern_string(model, wanted->name);
    const auto strung = nif::read_nif(nif::write_detail::serialize(model));
    Bytes payload;
    nif::write_detail::append_int(payload, static_cast<std::uint32_t>(index));
    payload.push_back(wanted->skinned ? std::byte{1} : std::byte{0});
    nif::write_detail::append_int(payload, std::uint32_t{0});
    bytes = nif::add_extra_data(strung, root_block(fitted), nif::k_connect_children_type, payload);
  }
  const auto holder = nif::read_nif(bytes);
  const auto target = first_block(holder, nif::k_connect_children_type).value();
  auto ops = nlohmann::json::array();
  for (const auto& name : wanted->names) ops.push_back({{"op", "add"}, {"block", target}, {"value", name}});
  return nif::apply_connect_point_edits_json(holder, ops.dump());
}

}  // namespace

std::vector<std::byte> move_attachment(const nif::NifFile& attachment, const Offset& offset, const std::string& target,
                                       std::vector<std::string>& warnings) {
  const auto blocks = scene_blocks(attachment);
  std::set<std::uint32_t> moved;
  if (target.empty()) {
    moved.insert(blocks.begin(), blocks.end());
  } else {
    const auto node = find_node(attachment, target);
    if (!node) throw std::invalid_argument("the attachment has no node named '" + target + "'");
    moved.insert(*node);
    for (const auto block : blocks) {
      const auto parent = attachment.parent(block);
      if (parent >= 0 && moved.contains(static_cast<std::uint32_t>(parent))) moved.insert(block);
    }
  }
  const auto change = offset_transform(offset);
  Placement placement{world_transforms(attachment), placed_points(attachment)};
  for (const auto block : moved) placement.blocks[block] = compose(change, placement.blocks[block]);
  for (auto& point : placement.points) {
    const auto node = find_node(attachment, point.parent);
    if (target.empty() || (node && moved.contains(*node))) point.world = compose(change, point.world);
  }
  placement.kept = skinned_shapes(attachment, moved);
  const auto placed = nif::read_nif(place(attachment, placement));
  return move_skins(placed, placement.kept, change, world_transforms(attachment), placement.blocks, warnings);
}

std::vector<std::byte> fit_weapon(const nif::NifFile& weapon, const nif::NifFile& attachment, const Offset& offset,
                                  const std::vector<PartChoice>& parts, bool copy_points,
                                  std::vector<std::string>& warnings) {
  const auto base_root = root_block(weapon);
  std::set<std::uint32_t> needed;
  const auto need = [&](const std::string& name) {
    const auto node = find_node(weapon, name);
    if (!node) throw std::invalid_argument("the reference weapon has no node named '" + name + "'");
    for (auto at = static_cast<std::int32_t>(*node); at >= 0 && static_cast<std::uint32_t>(at) != base_root;
         at = weapon.parent(static_cast<std::uint32_t>(at))) {
      if (!needed.insert(static_cast<std::uint32_t>(at)).second) break;
    }
  };
  for (const auto& part : parts) {
    if (!part.node.empty()) {
      need(part.node);
    } else if (part.skinned) {
      for (const auto& bone : nif::read_shape(attachment, part.block).bones) {
        if (!bone.name.empty() && find_node(weapon, bone.name)) {
          need(bone.name);
        }
      }
    }
  }
  const auto copied = copy_points ? missing_points(weapon, attachment) : std::vector<PlacedPoint>{};
  for (const auto& point : copied) {
    const auto parent = point_parent(weapon, point.parent);
    if (!parent.empty()) need(parent);
  }

  const auto change = offset_transform(offset);
  const auto before = world_transforms(attachment);
  const auto root = root_block(attachment);
  auto bytes = attachment.bytes();
  std::map<std::uint32_t, std::uint32_t> node_of;
  std::map<std::uint32_t, nif::Transform> pivots;
  for (const auto block : scene_blocks(weapon)) {
    if (!needed.contains(block)) continue;
    const auto base_parent = static_cast<std::uint32_t>(weapon.parent(block));
    const auto parent = base_parent == base_root ? root : node_of.at(base_parent);
    const auto name = block_name(weapon, block);
    if (name.empty()) {
      node_of[block] = parent;
      continue;
    }
    const auto current = nif::read_nif(bytes);
    if (const auto existing = find_node(current, name)) {
      node_of[block] = *existing;
      if (current.parent(*existing) != static_cast<std::int32_t>(parent)) {
        bytes = nif::reparent_block(current, *existing, parent);
      }
    } else {
      std::uint32_t added = 0;
      bytes = add_node(current, parent, name, &added);
      node_of[block] = added;
    }
    pivots[node_of[block]] = nif::shape_to_world(weapon, block);
  }

  for (const auto& part : parts) {
    const auto current = nif::read_nif(bytes);
    const auto parent = current.parent(part.block);
    if (parent < 0) continue;
    auto target = static_cast<std::uint32_t>(parent);
    if (!part.node.empty()) {
      target = node_of.at(*find_node(weapon, part.node));
    } else if (pivots.contains(target)) {
      target = root;
    }
    if (target != static_cast<std::uint32_t>(parent)) bytes = nif::reparent_block(current, part.block, target);
  }

  const auto arranged = nif::read_nif(bytes);
  Placement placement;
  placement.points = placed_points(attachment);
  for (auto& point : placement.points) point.world = compose(change, point.world);
  placement.blocks.emplace(root, before.at(root));
  std::set<std::uint32_t> all;
  for (const auto block : scene_blocks(arranged)) {
    all.insert(block);
    if (const auto pivot = pivots.find(block); pivot != pivots.end()) {
      placement.blocks[block] = pivot->second;
    } else {
      placement.blocks[block] = compose(change, before.at(block));
    }
  }
  placement.kept = skinned_shapes(arranged, all);
  const auto placed = nif::read_nif(place(arranged, placement));
  const auto bound = nif::read_nif(move_skins(placed, placement.kept, change, before, placement.blocks, warnings));
  auto pointed = append_points(bound, weapon, copied);
  if (!copy_points) return pointed;
  return append_child_names(nif::read_nif(pointed), weapon);
}

}  // namespace fo4::weapon::detail
