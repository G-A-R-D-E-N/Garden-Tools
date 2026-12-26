#include "fo4/core/constants.hpp"
#include "../nif_internal.hpp"
#include "write_blocks.hpp"
#include "fo4/nif/nif.hpp"
#include "write_edit_internal.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/nif/shader.hpp"
#include "write_refs.hpp"

#include <bit>
#include <set>

// --- write_model.cpp ---
namespace fo4::nif::write_detail {
namespace {

std::string read_short_string(binary::Cursor& cursor) {
  const auto text = cursor.read_bytes(cursor.read_u8());
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

}

Model load_model(const NifFile& nif) {
  const std::span<const std::byte> all{nif.bytes()};
  const auto header_length = static_cast<std::size_t>(std::find(all.begin(), all.end(), std::byte{'\n'}) - all.begin());
  if (header_length == all.size()) throw parse_error(0, "NIF has no header line");
  Model model;
  model.banner.assign(reinterpret_cast<const char*>(all.data()), header_length);
  binary::Cursor cursor(all.subspan(header_length + 1), header_length + 1);
  model.version = cursor.read_u32();
  cursor.read_u8();
  model.user_version = cursor.read_u32();
  const auto block_count = cursor.read_u32();
  model.bs_version = cursor.read_u32();
  for (std::size_t i = 0; i < 4; ++i) model.export_strings.push_back(read_short_string(cursor));
  const auto type_count = cursor.read_u16();
  for (std::size_t i = 0; i < type_count; ++i) model.block_types.push_back(detail::read_sized_string(cursor));
  for (std::size_t i = 0; i < block_count; ++i) model.block_type_index.push_back(cursor.read_u16());
  std::vector<std::uint32_t> sizes;
  for (std::size_t i = 0; i < block_count; ++i) sizes.push_back(cursor.read_u32());
  const auto string_count = cursor.read_u32();
  model.max_string_length = cursor.read_u32();
  for (std::size_t i = 0; i < string_count; ++i) model.strings.push_back(detail::read_sized_string(cursor));
  const auto group_count = cursor.read_u32();
  for (std::size_t i = 0; i < group_count; ++i) model.groups.push_back(cursor.read_u32());
  std::size_t offset = cursor.absolute_offset();
  for (const auto size : sizes) {
    const auto payload = all.subspan(offset, size);
    model.blocks.emplace_back(payload.begin(), payload.end());
    offset += size;
  }
  binary::Cursor footer(all.subspan(offset), offset);
  const auto root_count = footer.read_u32();
  for (std::size_t i = 0; i < root_count; ++i) model.roots.push_back(footer.read_i32());
  return model;
}

Bytes serialize(const Model& model) {
  Bytes out;
  append_text(out, model.banner);
  out.push_back(std::byte{'\n'});
  append_int(out, model.version);
  append_int(out, std::uint8_t{1});
  append_int(out, model.user_version);
  append_int(out, static_cast<std::uint32_t>(model.blocks.size()));
  append_int(out, model.bs_version);
  for (const auto& text : model.export_strings) {
    append_int(out, static_cast<std::uint8_t>(text.size()));
    append_text(out, text);
  }
  append_int(out, static_cast<std::uint16_t>(model.block_types.size()));
  for (const auto& type : model.block_types) append_sized(out, type);
  for (const auto index : model.block_type_index) append_int(out, index);
  for (const auto& block : model.blocks) append_int(out, static_cast<std::uint32_t>(block.size()));
  append_int(out, static_cast<std::uint32_t>(model.strings.size()));
  append_int(out, model.max_string_length);
  for (const auto& text : model.strings) append_sized(out, text);
  append_int(out, static_cast<std::uint32_t>(model.groups.size()));
  for (const auto group : model.groups) append_int(out, group);
  for (const auto& block : model.blocks) out.insert(out.end(), block.begin(), block.end());
  append_int(out, static_cast<std::uint32_t>(model.roots.size()));
  for (const auto root : model.roots) append_int(out, root);
  return out;
}

std::string_view block_type(const Model& model, std::uint32_t block) {
  return model.block_types[model.block_type_index[block]];
}

std::int32_t intern_string(Model& model, const std::string& text) {
  if (text.empty()) return -1;
  const auto found = std::find(model.strings.begin(), model.strings.end(), text);
  if (found != model.strings.end()) return static_cast<std::int32_t>(found - model.strings.begin());
  if (model.max_string_length != 0 && text.size() > model.max_string_length) {
    model.max_string_length = static_cast<std::uint32_t>(text.size());
  }
  model.strings.push_back(text);
  return static_cast<std::int32_t>(model.strings.size() - 1);
}

void require_fo4_version(const Model& model, std::string_view type) {
  if (model.version != k_nif_version || model.user_version != k_nif_user_version ||
      model.bs_version != k_nif_bs_version) {
    throw parse_error(0, "unsupported " + std::string(type) + " reference layout version");
  }
}
}

// --- write_blocks.cpp ---
namespace fo4::nif::write_detail {
namespace {

constexpr std::uint32_t k_node_flags = 14;
constexpr std::uint16_t k_collision_owner_flags = 0x80;

void put_float(Bytes& out, float value) {
  append_int(out, std::bit_cast<std::uint32_t>(value));
}

void append_transform(Bytes& out, const Transform& xf) {
  for (const float value : xf.t)
    put_float(out, value);
  for (const float value : xf.r)
    put_float(out, value);
  put_float(out, xf.s);
}

}  // namespace

Bytes ni_node(const Transform& xf, std::int32_t name, const std::vector<std::int32_t>& extras,
              const std::vector<std::int32_t>& children, std::int32_t collision) {
  Bytes out;
  append_int(out, name);
  append_int(out, static_cast<std::uint32_t>(extras.size()));
  for (const auto extra : extras)
    append_int(out, extra);
  append_int(out, std::int32_t{-1});
  append_int(out, k_node_flags);
  append_transform(out, xf);
  append_int(out, collision);
  append_int(out, static_cast<std::uint32_t>(children.size()));
  for (const auto child : children)
    append_int(out, child);
  return out;
}

Bytes bsx_block(std::int32_t name, std::uint32_t flags) {
  Bytes out;
  append_int(out, name);
  append_int(out, flags);
  return out;
}

Bytes collision_object_block(std::int32_t physics_block) {
  Bytes out;
  append_int(out, std::int32_t{0});
  append_int(out, k_collision_owner_flags);
  append_int(out, physics_block);
  append_int(out, std::uint32_t{0});
  return out;
}

Bytes physics_system_block(const Bytes& packfile) {
  Bytes out;
  append_int(out, static_cast<std::uint32_t>(packfile.size()));
  out.insert(out.end(), packfile.begin(), packfile.end());
  return out;
}

}  // namespace fo4::nif::write_detail

// --- block_ops.cpp ---
namespace fo4::nif {
namespace {

constexpr std::size_t k_ref_bytes = 4;

std::size_t child_count_at(const NifFile& nif, std::uint32_t node) {
  auto cursor = detail::block_cursor(nif, node);
  detail::read_av_header(cursor, nif);
  cursor.read_i32();
  return cursor.absolute_offset();
}

std::size_t child_count_local(const NifFile& nif, std::uint32_t node) {
  return child_count_at(nif, node) - nif.blocks()[node].offset;
}

std::size_t disk_child_count(const NifFile& nif, std::uint32_t node) {
  const auto count_at = child_count_at(nif, node);
  const auto& info = nif.blocks()[node];
  if (count_at + k_ref_bytes > info.offset + info.size) {
    throw parse_error(info.offset, "node block is too short for its child count");
  }
  return static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(nif.bytes(), count_at));
}

std::size_t child_array_end(const NifFile& nif, std::uint32_t node) {
  const auto count = disk_child_count(nif, node);
  const auto count_at = child_count_at(nif, node);
  const auto& info = nif.blocks()[node];
  if (count > (info.offset + info.size - count_at - k_ref_bytes) / k_ref_bytes) {
    throw parse_error(info.offset, "node child list runs past the end of its block");
  }
  return count_at + k_ref_bytes + count * k_ref_bytes;
}

void require_node_without_tail(const NifFile& nif, std::uint32_t node) {
  if (node >= nif.blocks().size()) throw parse_error(0, "block " + std::to_string(node) + " is not in the file");
  const auto& info = nif.blocks()[node];
  if (nif.node_for_block(node) < 0) throw parse_error(info.offset, "block " + std::to_string(node) + " is not a node");
  if (child_array_end(nif, node) != info.offset + info.size) {
    throw parse_error(info.offset, "node " + std::to_string(node) + " has data after its child list");
  }
}

std::vector<std::int32_t> disk_children(const NifFile& nif, std::uint32_t node) {
  const auto count = disk_child_count(nif, node);
  const auto array_at = child_count_at(nif, node) + k_ref_bytes;
  std::vector<std::int32_t> slots;
  slots.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    slots.push_back(write_detail::read_int<std::int32_t>(nif.bytes(), array_at + i * k_ref_bytes));
  }
  return slots;
}

std::string block_name(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks()[block];
  if (nif.node_for_block(block) < 0 && !edit_detail::is_shape_type(info.type)) return {};
  if (info.size < k_ref_bytes) return {};
  auto cursor = detail::block_cursor(nif, block);
  const auto index = cursor.read_i32();
  if (index < 0 || static_cast<std::size_t>(index) >= nif.strings().size()) return {};
  return nif.strings()[static_cast<std::size_t>(index)];
}

bool is_root(const NifFile& nif, std::uint32_t block) {
  return std::find(nif.roots().begin(), nif.roots().end(), block) != nif.roots().end();
}

bool has_collision_reference(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_av_header(cursor, nif);
  return cursor.read_i32() >= 0;
}

bool reaches_by_children(const NifFile& nif, std::uint32_t from, std::uint32_t target) {
  std::vector<std::uint32_t> pending{from};
  std::vector<bool> seen(nif.blocks().size(), false);
  while (!pending.empty()) {
    const auto block = pending.back();
    pending.pop_back();
    if (block == target) return true;
    if (seen[block]) continue;
    seen[block] = true;
    for (const auto child : nif.children(block)) pending.push_back(child);
  }
  return false;
}

std::vector<std::byte> serialized(const write_detail::Model& model) {
  auto out = write_detail::serialize(model);
  read_nif(out);
  return out;
}

}

std::vector<std::byte> sort_children_by_name(const NifFile& nif, std::uint32_t node) {
  require_node_without_tail(nif, node);
  const auto slots = disk_children(nif, node);
  std::vector<std::pair<std::string, std::uint32_t>> ordered;
  for (const auto slot : slots) {
    if (slot < 0) continue;
    if (static_cast<std::size_t>(slot) >= nif.blocks().size()) {
      throw parse_error(nif.blocks()[node].offset, "node child reference is out of range");
    }
    ordered.emplace_back(block_name(nif, static_cast<std::uint32_t>(slot)), static_cast<std::uint32_t>(slot));
  }
  if (ordered.size() < 2) {
    throw parse_error(nif.blocks()[node].offset, "node " + std::to_string(node) + " has fewer than two children");
  }
  std::sort(ordered.begin(), ordered.end(), [](const auto& left, const auto& right) {
    if (left.first != right.first) return left.first < right.first;
    return left.second < right.second;
  });
  auto model = write_detail::load_model(nif);
  const auto array_at = child_count_local(nif, node) + k_ref_bytes;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    const auto value = i < ordered.size() ? static_cast<std::int32_t>(ordered[i].second) : -1;
    write_detail::write_int(model.blocks[node], array_at + i * k_ref_bytes, value);
  }
  return serialized(model);
}

std::vector<std::byte> append_child(const NifFile& nif, std::uint32_t node, std::uint32_t child) {
  require_node_without_tail(nif, node);
  if (child >= nif.blocks().size()) throw parse_error(0, "block " + std::to_string(child) + " is not in the file");
  const auto& child_info = nif.blocks()[child];
  if (child == node) throw parse_error(nif.blocks()[node].offset, "a node cannot be its own child");
  if (!edit_detail::is_shape_type(child_info.type) && nif.node_for_block(child) < 0) {
    throw parse_error(child_info.offset, "block " + std::to_string(child) + " is not a node or a shape");
  }
  if (nif.parent(child) >= 0) {
    throw parse_error(child_info.offset, "block " + std::to_string(child) + " already has a parent");
  }
  if (is_root(nif, child)) {
    throw parse_error(child_info.offset, "block " + std::to_string(child) + " is already a file root");
  }
  if (reaches_by_children(nif, child, node)) {
    throw parse_error(child_info.offset, "appending block " + std::to_string(child) + " would create a cycle");
  }
  auto model = write_detail::load_model(nif);
  const auto count_local = child_count_local(nif, node);
  const auto count = static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(model.blocks[node], count_local));
  auto grown = model.blocks[node];
  grown.resize(grown.size() + k_ref_bytes);
  write_detail::write_int(grown, grown.size() - k_ref_bytes, static_cast<std::int32_t>(child));
  write_detail::write_int(grown, count_local, static_cast<std::uint32_t>(count + 1));
  model.blocks[node] = std::move(grown);
  return serialized(model);
}

std::vector<std::byte> duplicate_block(const NifFile& nif, std::uint32_t block) {
  if (block >= nif.blocks().size()) throw parse_error(0, "block " + std::to_string(block) + " is not in the file");
  const auto& info = nif.blocks()[block];
  const auto node_index = nif.node_for_block(block);
  if (node_index >= 0 && !nif.children(block).empty()) {
    throw parse_error(info.offset, "node " + std::to_string(block) + " has children, so a copy would share them");
  }
  if (node_index < 0 && !edit_detail::is_shape_type(info.type)) {
    throw parse_error(info.offset, "block " + std::to_string(block) + " is not a node or a shape");
  }
  if (has_collision_reference(nif, block)) {
    throw parse_error(info.offset, "block " + std::to_string(block) +
                                       " has a collision object, so a copy would target the original");
  }
  auto model = write_detail::load_model(nif);
  model.blocks.push_back(model.blocks[block]);
  model.block_type_index.push_back(model.block_type_index[block]);
  return serialized(model);
}

}

// --- structure.cpp ---
namespace fo4::nif {
namespace {

using namespace edit_detail;
using namespace write_detail;

constexpr std::string_view k_tri_shape = "BSTriShape";
constexpr std::string_view k_mesh_lod_tri_shape = "BSMeshLODTriShape";
constexpr std::size_t k_shape_shader_at = 92;
constexpr std::size_t k_shape_alpha_at = 96;

struct Referrer {
  std::uint32_t holder{0};
  std::size_t offset{0};
  bool child{false};
};

std::string named(const Model& model, std::uint32_t block) {
  return "block " + std::to_string(block) + " (" + std::string(write_detail::block_type(model, block)) + ")";
}

void require_block(const Model& model, std::uint32_t block) {
  if (block >= model.blocks.size()) throw parse_error(0, "block " + std::to_string(block) + " is not in the file");
}

bool is_root(const Model& model, std::uint32_t block) {
  return std::find(model.roots.begin(), model.roots.end(), static_cast<std::int32_t>(block)) != model.roots.end();
}

ChildList require_child_list(const Model& model, std::uint32_t block) {
  ref_offsets(model, block);
  const auto list = child_list(model, block);
  if (!list) throw parse_error(0, named(model, block) + " has no child list, so it cannot hold children");
  return *list;
}

std::vector<Referrer> referrers(const Model& model, std::uint32_t target) {
  std::vector<Referrer> found;
  for (std::uint32_t holder = 0; holder < model.blocks.size(); ++holder) {
    const auto list = child_list(model, holder);
    for (const auto offset : ref_offsets(model, holder)) {
      if (int_at(model.blocks[holder], offset) != static_cast<std::int32_t>(target)) continue;
      const bool child = list && offset >= list->first && offset < list->first + 4 * list->count;
      found.push_back(Referrer{holder, offset, child});
    }
  }
  return found;
}

void unlink_child(Model& model, std::uint32_t holder, std::size_t offset) {
  const auto list = *child_list(model, holder);
  auto& bytes = model.blocks[holder];
  bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
              bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4));
  write_int(bytes, list.count_at, static_cast<std::uint32_t>(list.count - 1));
}

void link_child(Model& model, std::uint32_t holder, std::uint32_t child) {
  const auto list = *child_list(model, holder);
  auto& bytes = model.blocks[holder];
  Bytes ref;
  append_int(ref, static_cast<std::int32_t>(child));
  const auto at = list.first + 4 * list.count;
  bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(at), ref.begin(), ref.end());
  write_int(bytes, list.count_at, static_cast<std::uint32_t>(list.count + 1));
}

std::uint16_t type_index(Model& model, std::string_view type) {
  auto found = std::find(model.block_types.begin(), model.block_types.end(), std::string(type));
  if (found == model.block_types.end()) {
    model.block_types.emplace_back(type);
    found = model.block_types.end() - 1;
  }
  return static_cast<std::uint16_t>(found - model.block_types.begin());
}

std::uint32_t append_block(Model& model, std::string_view type, Bytes bytes) {
  model.blocks.push_back(std::move(bytes));
  model.block_type_index.push_back(type_index(model, type));
  return static_cast<std::uint32_t>(model.blocks.size() - 1);
}

void erase_blocks(Model& model, const std::vector<std::uint32_t>& doomed) {
  const auto count = model.blocks.size();
  std::vector<std::int32_t> remap(count, -1);
  std::vector<bool> removed(count, false);
  for (const auto index : doomed) removed[index] = true;
  std::int32_t next = 0;
  for (std::size_t i = 0; i < count; ++i) {
    if (!removed[i]) remap[i] = next++;
  }
  const auto renumber = [&](std::int32_t value) {
    if (value < 0) return value;
    if (static_cast<std::size_t>(value) >= count) throw parse_error(0, "reference lies outside the block table");
    if (remap[static_cast<std::size_t>(value)] < 0) throw parse_error(0, "a block still references the removed block");
    return remap[static_cast<std::size_t>(value)];
  };
  for (std::uint32_t holder = 0; holder < count; ++holder) {
    if (removed[holder]) continue;
    for (const auto offset : ref_offsets(model, holder)) {
      auto& bytes = model.blocks[holder];
      write_int(bytes, offset, renumber(int_at(bytes, offset)));
    }
  }
  for (auto& root : model.roots) root = renumber(root);
  std::size_t write = 0;
  for (std::size_t read = 0; read < count; ++read) {
    if (removed[read]) continue;
    if (write != read) model.blocks[write] = std::move(model.blocks[read]);
    model.block_type_index[write++] = model.block_type_index[read];
  }
  model.blocks.resize(write);
  model.block_type_index.resize(write);
}

bool reaches(const Model& model, std::uint32_t from, std::uint32_t target) {
  std::vector<std::uint32_t> pending{from};
  std::vector<bool> seen(model.blocks.size(), false);
  while (!pending.empty()) {
    const auto block = pending.back();
    pending.pop_back();
    if (block == target) return true;
    if (seen[block]) continue;
    seen[block] = true;
    const auto list = child_list(model, block);
    if (!list) continue;
    for (std::size_t i = 0; i < list->count; ++i) {
      const auto child = int_at(model.blocks[block], list->first + 4 * i);
      if (child >= 0 && static_cast<std::size_t>(child) < model.blocks.size()) {
        pending.push_back(static_cast<std::uint32_t>(child));
      }
    }
  }
  return false;
}

std::vector<std::uint32_t> outgoing(const Model& model, std::uint32_t block) {
  std::vector<std::uint32_t> targets;
  for (const auto offset : ref_offsets(model, block)) {
    const auto value = int_at(model.blocks[block], offset);
    if (value >= 0 && static_cast<std::size_t>(value) < model.blocks.size()) {
      targets.push_back(static_cast<std::uint32_t>(value));
    }
  }
  return targets;
}

bool has_children(const Model& model, std::uint32_t block) {
  const auto list = child_list(model, block);
  return list && list->count != 0;
}

void collect_dependents(const Model& model, std::uint32_t block, BlockRemoval& result) {
  std::vector<std::vector<std::uint32_t>> edges(model.blocks.size());
  std::vector<std::size_t> incoming(model.blocks.size(), 0);
  for (std::uint32_t holder = 0; holder < model.blocks.size(); ++holder) {
    edges[holder] = outgoing(model, holder);
    for (const auto target : edges[holder]) ++incoming[target];
  }
  std::vector<std::uint32_t> reached;
  std::vector<bool> seen(model.blocks.size(), false);
  std::vector<std::uint32_t> pending = edges[block];
  while (!pending.empty()) {
    const auto next = pending.back();
    pending.pop_back();
    if (next == block || seen[next]) continue;
    seen[next] = true;
    reached.push_back(next);
    for (const auto after : edges[next]) pending.push_back(after);
  }
  std::vector<bool> doomed(model.blocks.size(), false);
  doomed[block] = true;
  pending = {block};
  while (!pending.empty()) {
    const auto holder = pending.back();
    pending.pop_back();
    for (const auto candidate : edges[holder]) {
      --incoming[candidate];
      if (incoming[candidate] == 0 && seen[candidate] && !doomed[candidate] &&
          !is_root(model, candidate) && !has_children(model, candidate)) {
        doomed[candidate] = true;
        pending.push_back(candidate);
      }
    }
  }
  for (const auto candidate : reached) {
    if (doomed[candidate]) {
      result.removed.push_back(candidate);
    } else {
      result.kept.push_back(candidate);
    }
  }
  std::sort(result.removed.begin(), result.removed.end());
  std::sort(result.kept.begin(), result.kept.end());
}

void clear_references(Model& model, std::uint32_t block) {
  for (const auto offset : ref_offsets(model, block)) write_int(model.blocks[block], offset, std::int32_t{-1});
}

void normalize_type_order(Model& model) {
  std::vector<std::string> ordered;
  for (auto& index : model.block_type_index) {
    const auto& name = model.block_types[index];
    const auto found = std::find(ordered.begin(), ordered.end(), name);
    if (found == ordered.end()) {
      index = static_cast<std::uint16_t>(ordered.size());
      ordered.push_back(name);
    } else {
      index = static_cast<std::uint16_t>(found - ordered.begin());
    }
  }
  model.block_types = std::move(ordered);
}

std::vector<bool> string_hits(const Model& model, const std::vector<std::uint32_t>& blocks) {
  std::vector<bool> hit(model.strings.size(), false);
  for (const auto block : blocks) mark_string_hits(model.blocks[block], hit);
  return hit;
}

void free_orphaned_strings(Model& model, const std::vector<bool>& named_by_removed) {
  std::vector<bool> used(model.strings.size(), false);
  for (const auto& bytes : model.blocks) mark_string_hits(bytes, used);
  for (std::size_t index = 0; index < used.size(); ++index) {
    if (named_by_removed[index] && !used[index]) model.strings[index].clear();
  }
}

std::vector<std::byte> finish(const Model& model) {
  auto bytes = write_detail::serialize(model);
  read_nif(bytes);
  return bytes;
}

}

std::vector<std::byte> add_block(const NifFile& nif, std::uint32_t parent, std::string_view type,
                                 std::span<const std::byte> payload) {
  if (!is_node_type(type) && !edit_detail::is_shape_type(type)) {
    throw parse_error(0, "new " + std::string(type) + " block is not a node or a shape, so it cannot be a child");
  }
  auto model = write_detail::load_model(nif);
  require_block(model, parent);
  require_child_list(model, parent);
  const auto added = static_cast<std::uint32_t>(model.blocks.size());
  append_block(model, type, Bytes(payload.begin(), payload.end()));
  for (const auto offset : ref_offsets(model, added)) {
    const auto value = int_at(model.blocks[added], offset);
    if (value < -1 || value >= static_cast<std::int32_t>(added)) {
      throw parse_error(0, "new " + std::string(type) + " block names block " + std::to_string(value) +
                               ", which is not an earlier block");
    }
  }
  if (reaches(model, added, parent)) {
    throw parse_error(0, "new " + std::string(type) + " block would reach " + named(model, parent) +
                             " and make a cycle");
  }
  link_child(model, parent, added);
  return finish(model);
}

std::vector<std::byte> add_extra_data(const NifFile& nif, std::uint32_t holder, std::string_view type,
                                      std::span<const std::byte> payload) {
  auto model = write_detail::load_model(nif);
  require_block(model, holder);
  require_child_list(model, holder);
  const auto added = static_cast<std::uint32_t>(model.blocks.size());
  append_block(model, type, Bytes(payload.begin(), payload.end()));
  auto& bytes = model.blocks[holder];
  const auto count = int_at(bytes, 4);
  Bytes ref;
  append_int(ref, static_cast<std::int32_t>(added));
  bytes.insert(bytes.begin() + 8 + static_cast<std::ptrdiff_t>(4 * count), ref.begin(), ref.end());
  write_int(bytes, 4, static_cast<std::uint32_t>(count + 1));
  return finish(model);
}

BlockRemoval remove_block(const NifFile& nif, std::uint32_t block) {
  auto model = write_detail::load_model(nif);
  require_block(model, block);
  if (is_root(model, block)) throw parse_error(0, named(model, block) + " is a root, so it cannot be removed");
  if (const auto list = child_list(model, block); list && list->count != 0) {
    throw parse_error(0, named(model, block) + " still has " + std::to_string(list->count) +
                             " children; reparent or remove them first");
  }
  auto refs = referrers(model, block);
  for (const auto& ref : refs) {
    if (!ref.child) {
      throw parse_error(0, named(model, block) + " is still referenced by " + named(model, ref.holder) +
                               ", so it cannot be removed");
    }
  }
  BlockRemoval result;
  collect_dependents(model, block, result);
  std::sort(refs.begin(), refs.end(), [](const Referrer& a, const Referrer& b) {
    return a.holder != b.holder ? a.holder > b.holder : a.offset > b.offset;
  });
  for (const auto& ref : refs) unlink_child(model, ref.holder, ref.offset);
  auto doomed = result.removed;
  doomed.push_back(block);
  for (const auto index : doomed) clear_references(model, index);
  const auto named_by_removed = string_hits(model, doomed);
  erase_blocks(model, doomed);
  normalize_type_order(model);
  free_orphaned_strings(model, named_by_removed);
  result.bytes = finish(model);
  return result;
}

std::vector<std::byte> reparent_block(const NifFile& nif, std::uint32_t block, std::uint32_t parent) {
  auto model = write_detail::load_model(nif);
  require_block(model, block);
  require_block(model, parent);
  if (is_root(model, block)) throw parse_error(0, named(model, block) + " is a root, so it has no parent to leave");
  const auto refs = referrers(model, block);
  for (const auto& ref : refs) {
    if (!ref.child) {
      throw parse_error(0, named(model, block) + " is still referenced by " + named(model, ref.holder) +
                               ", so it cannot be reparented");
    }
  }
  if (refs.size() != 1) {
    throw parse_error(0, named(model, block) + " has " + std::to_string(refs.size()) +
                             " parents, so it cannot be reparented");
  }
  require_child_list(model, parent);
  if (reaches(model, block, parent)) {
    throw parse_error(0, named(model, parent) + " lies inside " + named(model, block) +
                             ", so the move would make a cycle");
  }
  unlink_child(model, refs.front().holder, refs.front().offset);
  link_child(model, parent, block);
  return finish(model);
}

std::vector<std::byte> attach_alpha_property(const NifFile& nif, std::uint32_t shape, std::uint16_t flags,
                                             std::uint8_t threshold) {
  auto model = write_detail::load_model(nif);
  require_block(model, shape);
  ref_offsets(model, shape);
  const auto type = write_detail::block_type(model, shape);
  if (type != k_tri_shape && type != k_mesh_lod_tri_shape) {
    throw parse_error(0, named(model, shape) + " has no alpha slot, so it cannot take an alpha property");
  }
  const auto alpha_at = k_shape_alpha_at + 4 * std::size_t{uint_at(model.blocks[shape], 4)};
  if (int_at(model.blocks[shape], alpha_at) >= 0) {
    throw parse_error(0, named(model, shape) + " already has an alpha property");
  }
  Bytes bytes;
  append_int(bytes, std::int32_t{-1});
  append_int(bytes, std::uint32_t{0});
  append_int(bytes, std::int32_t{-1});
  append_int(bytes, flags);
  append_int(bytes, threshold);
  const auto alpha = append_block(model, k_alpha_type, std::move(bytes));
  write_int(model.blocks[shape], alpha_at, static_cast<std::int32_t>(alpha));
  return finish(model);
}

std::vector<std::byte> create_texture_set(const NifFile& nif, std::uint32_t shape,
                                          const std::vector<std::string>& textures) {
  if (textures.empty()) throw parse_error(0, "a texture set needs at least one texture path");
  auto model = write_detail::load_model(nif);
  require_block(model, shape);
  ref_offsets(model, shape);
  const auto type = write_detail::block_type(model, shape);
  if (type != k_tri_shape && type != k_mesh_lod_tri_shape) {
    throw parse_error(0, named(model, shape) + " has no shader slot, so it cannot take a texture set");
  }
  const auto shader_at = k_shape_shader_at + 4 * std::size_t{uint_at(model.blocks[shape], 4)};
  const auto shader = int_at(model.blocks[shape], shader_at);
  if (shader < 0 || static_cast<std::size_t>(shader) >= model.blocks.size()) {
    throw parse_error(0, named(model, shape) + " has no shader property");
  }
  const auto shader_index = static_cast<std::uint32_t>(shader);
  if (write_detail::block_type(model, shader_index) != k_lighting_type) {
    throw parse_error(0, "shape's shader is " + std::string(write_detail::block_type(model, shader_index)) +
                             ", which has no texture set slot");
  }
  const auto lighting = read_lighting_shader(nif, shader_index);
  if (lighting.texture_set_ref >= 0) throw parse_error(0, "shape's shader already has a texture set");
  const auto target = share_or_copy(nif, model, shape, shader_at, referrers(model, shader_index).size());
  const auto set = append_block(model, k_texture_set_type, texture_set_bytes(textures));
  write_int(model.blocks[target], lighting.offsets.texture_set, static_cast<std::int32_t>(set));
  return finish(model);
}

std::vector<std::byte> demote_env_map_shaders(const NifFile& nif, std::span<const std::uint32_t> shaders) {
  auto model = write_detail::load_model(nif);
  std::set<std::uint32_t> done;
  for (const auto block : shaders) {
    if (!done.insert(block).second) continue;
    require_block(model, block);
    const auto lighting = read_lighting_shader(nif, block);
    if (lighting.shader_type != static_cast<std::uint32_t>(LightingMaterialType::EnvMap)) continue;
    auto& bytes = model.blocks[block];
    const auto tail = lighting.offsets.tail;
    if (tail == 0 || tail > bytes.size() || lighting.tail_bytes > bytes.size() - tail) {
      throw parse_error(0, named(model, block) + " is too short for its environment map tail");
    }
    const auto first = bytes.begin() + static_cast<std::ptrdiff_t>(tail);
    bytes.erase(first, first + static_cast<std::ptrdiff_t>(lighting.tail_bytes));
    write_int(bytes, lighting.offsets.shader_type, static_cast<std::uint32_t>(LightingMaterialType::Default));
  }
  return finish(model);
}

}
