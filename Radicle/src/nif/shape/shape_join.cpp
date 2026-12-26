#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/structure.hpp"
#include "customization_remap_internal.hpp"
#include "shape_ops_internal.hpp"
#include "../nif_internal.hpp"

#include <bit>
#include <map>
#include <set>

// --- shape_join.cpp ---
namespace fo4::nif {
namespace {

using shape_detail::Layout;
using namespace write_detail;

constexpr std::size_t k_triangle_bytes = 6;
constexpr std::size_t k_bone_transform_bytes = 68;
constexpr std::size_t k_max_bones = 256;
constexpr std::string_view k_plain_type = "BSTriShape";
constexpr std::string_view k_skin_type = "BSSkin::Instance";
constexpr std::string_view k_bonedata_type = "BSSkin::BoneData";

std::uint64_t descriptor_of(const Bytes& bytes, const Layout& layout) {
  return read_int<std::uint64_t>(bytes, layout.vertices_at - 18);
}

bool same_transform(const Transform& a, const Transform& b) {
  for (std::size_t i = 0; i < 3; ++i) {
    if (std::bit_cast<std::uint32_t>(a.t[i]) != std::bit_cast<std::uint32_t>(b.t[i])) return false;
  }
  for (std::size_t i = 0; i < 9; ++i) {
    if (std::bit_cast<std::uint32_t>(a.r[i]) != std::bit_cast<std::uint32_t>(b.r[i])) return false;
  }
  return std::bit_cast<std::uint32_t>(a.s) == std::bit_cast<std::uint32_t>(b.s);
}

bool same_layout(const Bytes& a, const Layout& la, const Bytes& b, const Layout& lb) {
  return la.stride == lb.stride && la.full == lb.full && la.skinned == lb.skinned && la.has_uv == lb.has_uv &&
         la.has_normal == lb.has_normal && la.has_tangent == lb.has_tangent && la.normal_at == lb.normal_at &&
         la.skin_at == lb.skin_at && la.bitangent_x_at == lb.bitangent_x_at &&
         descriptor_of(a, la) == descriptor_of(b, lb);
}

struct SkinBlocks {
  std::uint32_t instance{0};
  std::uint32_t bonedata{0};
  std::int32_t skeleton_root{-1};
  std::vector<std::int32_t> bone_refs;
  std::vector<std::string> bone_names;
  Bytes transforms;
  Bytes scales_trailer;
};

std::optional<std::string> read_skin_blocks(const NifFile& nif, const Model& model, std::uint32_t shape,
                                            const Shape& decoded, SkinBlocks& skin) {
  if (decoded.skin_ref < 0) return std::nullopt;
  const auto instance = static_cast<std::uint32_t>(decoded.skin_ref);
  if (nif.blocks()[instance].type != k_skin_type) {
    return "block " + std::to_string(shape) + " uses " + nif.blocks()[instance].type +
           ", so its partitions cannot merge";
  }
  if (decoded.bones.empty()) return "block " + std::to_string(shape) + " has no resolvable bones";
  const Bytes& bytes = model.blocks[instance];
  if (bytes.size() < 12) return "block " + std::to_string(shape) + " has a truncated skin instance";
  skin.instance = instance;
  skin.skeleton_root = read_int<std::int32_t>(bytes, 0);
  const auto data = read_int<std::int32_t>(bytes, 4);
  if (data < 0 || static_cast<std::size_t>(data) >= model.blocks.size()) {
    return "block " + std::to_string(shape) + " has no bone data block";
  }
  if (nif.blocks()[static_cast<std::uint32_t>(data)].type != k_bonedata_type) {
    return "block " + std::to_string(shape) + " has bone data of an unexpected type";
  }
  skin.bonedata = static_cast<std::uint32_t>(data);
  const std::size_t count = read_int<std::uint32_t>(bytes, 8);
  if (count > (bytes.size() - 12) / 4) return "block " + std::to_string(shape) + " has a truncated bone list";
  skin.bone_refs.reserve(count);
  for (std::size_t i = 0; i < count; ++i) skin.bone_refs.push_back(read_int<std::int32_t>(bytes, 12 + 4 * i));
  const std::size_t trailer_at = 12 + count * 4;
  if (trailer_at + 4 > bytes.size()) return "block " + std::to_string(shape) + " has a truncated scale count";
  const std::size_t scales = read_int<std::uint32_t>(bytes, trailer_at);
  if (scales > (bytes.size() - trailer_at - 4) / 12) {
    return "block " + std::to_string(shape) + " has truncated bone scales";
  }
  skin.scales_trailer.assign(bytes.begin() + static_cast<std::ptrdiff_t>(trailer_at), bytes.end());
  const Bytes& data_bytes = model.blocks[skin.bonedata];
  if (data_bytes.size() < 4) return "block " + std::to_string(shape) + " has truncated bone data";
  if (read_int<std::uint32_t>(data_bytes, 0) != count) {
    return "block " + std::to_string(shape) + " names a different bone count than its bone data holds";
  }
  if (4 + count * k_bone_transform_bytes != data_bytes.size()) {
    return "block " + std::to_string(shape) + " has bone data of an unexpected size";
  }
  skin.transforms.assign(data_bytes.begin() + 4, data_bytes.end());
  if (decoded.bones.size() != count) {
    return "block " + std::to_string(shape) + " decoded a different bone count than its instance holds";
  }
  skin.bone_names.reserve(count);
  std::set<std::string> seen;
  for (const auto& bone : decoded.bones) {
    if (bone.name.empty()) return "block " + std::to_string(shape) + " has a bone with no name";
    if (!seen.insert(bone.name).second) {
      return "block " + std::to_string(shape) + " names bone \"" + bone.name + "\" twice";
    }
    skin.bone_names.push_back(bone.name);
  }
  return std::nullopt;
}

void write_counts(Bytes& bytes, const Layout& layout, std::uint32_t tris, std::uint32_t verts) {
  write_int(bytes, layout.vertices_at - 10, tris);
  write_int(bytes, layout.vertices_at - 6, static_cast<std::uint16_t>(verts));
  write_int(bytes, layout.vertices_at - 4,
            static_cast<std::uint32_t>(verts * layout.stride + tris * k_triangle_bytes));
}

std::vector<std::int32_t> filter_geometry(Model& model, std::uint32_t block, const Layout& layout,
                                          const std::vector<std::uint32_t>& keep_tris, bool refresh_sphere,
                                          const std::vector<float>& decoded_positions) {
  Bytes& bytes = model.blocks[block];
  std::vector<bool> used(layout.vertex_count, false);
  for (const auto tri : keep_tris) {
    for (std::size_t k = 0; k < 3; ++k) {
      used[read_int<std::uint16_t>(bytes, layout.triangles_at + (tri * 3 + k) * 2)] = true;
    }
  }
  std::vector<std::uint32_t> remap(layout.vertex_count, 0);
  Bytes out;
  out.insert(out.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(layout.vertices_at));
  std::uint32_t kept = 0;
  std::vector<std::int32_t> source_of_vertex;
  std::vector<float> kept_positions;
  kept_positions.reserve(layout.vertex_count * 3);
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    if (!used[v]) continue;
    source_of_vertex.push_back(static_cast<std::int32_t>(v));
    remap[v] = kept++;
    const auto from = bytes.begin() + static_cast<std::ptrdiff_t>(layout.vertices_at + v * layout.stride);
    out.insert(out.end(), from, from + static_cast<std::ptrdiff_t>(layout.stride));
    if (refresh_sphere) {
      kept_positions.insert(kept_positions.end(),
                            {decoded_positions[3 * v], decoded_positions[3 * v + 1], decoded_positions[3 * v + 2]});
    }
  }
  for (const auto tri : keep_tris) {
    for (std::size_t k = 0; k < 3; ++k) {
      const auto index = remap[read_int<std::uint16_t>(bytes, layout.triangles_at + (tri * 3 + k) * 2)];
      append_int(out, static_cast<std::uint16_t>(index));
    }
  }
  const auto tail_at = layout.triangles_at + layout.triangle_count * k_triangle_bytes;
  out.insert(out.end(), bytes.begin() + static_cast<std::ptrdiff_t>(tail_at), bytes.end());
  bytes = std::move(out);
  write_counts(bytes, layout, static_cast<std::uint32_t>(keep_tris.size()), kept);
  if (refresh_sphere && !kept_positions.empty()) {
    auto points = shape_detail::to_vec3(kept_positions);
    shape_detail::write_sphere(bytes, layout, import_detail::bounding_sphere(points));
  }
  return source_of_vertex;
}

}

std::vector<std::byte> join_shapes(const NifFile& nif, const JoinRequest& request, JoinReport* report) {
  if (request.blocks.size() < 2) throw std::invalid_argument("join_shapes needs at least two blocks");
  for (const auto block : request.blocks) {
    if (block >= nif.blocks().size()) throw std::invalid_argument("join_shapes names a block past the file");
    if (nif.blocks()[block].type != k_plain_type) {
      throw std::invalid_argument("join_shapes supports only BSTriShape; block " + std::to_string(block) + " is " +
                                  nif.blocks()[block].type);
    }
    CustomizationRemap owned;
    try {
      owned = read_customization_remap(nif, block);
    } catch (const parse_error& error) {
      throw std::invalid_argument("join_shapes cannot read the customization remap data of block " +
                                  std::to_string(block) + ": " + error.what());
    }
    if (owned.remap_block >= 0 || owned.new_bones_block >= 0) {
      throw std::invalid_argument("join_shapes does not merge customization remap data; block " +
                                  std::to_string(block) + " owns some");
    }
  }
  {
    std::set<std::uint32_t> unique(request.blocks.begin(), request.blocks.end());
    if (unique.size() != request.blocks.size()) throw std::invalid_argument("join_shapes repeats a block");
  }
  const std::uint32_t target = request.blocks[0];
  const auto target_shape = read_shape(nif, target);
  const auto target_layout = shape_detail::read_layout(nif, target);
  if (target_shape.verts.empty()) throw std::invalid_argument("the join target has no vertex data");
  const auto target_global = shape_to_global(nif, target);
  if (target_shape.material.empty()) throw std::invalid_argument("the join target has no material");

  struct Donor {
    std::uint32_t block;
    Shape shape;
    Layout layout;
    Transform global;
    std::vector<std::uint32_t> remap;
  };
  std::vector<Donor> donors;
  const bool skinned = target_layout.skinned;
  if (skinned && target_shape.skin_ref < 0) throw std::invalid_argument("the join target is skinned without a skin");
  auto model = write_detail::load_model(nif);
  SkinBlocks target_skin;
  if (skinned) {
    if (const auto reason = read_skin_blocks(nif, model, target, target_shape, target_skin)) {
      throw std::invalid_argument(*reason);
    }
  }
  std::vector<std::string> merged_names = target_skin.bone_names;
  std::map<std::string, std::uint32_t> merged_index;
  for (std::uint32_t i = 0; i < merged_names.size(); ++i) merged_index[merged_names[i]] = i;
  Bytes merged_transforms = target_skin.transforms;
  std::vector<std::int32_t> merged_refs = target_skin.bone_refs;

  std::size_t verts_before = target_shape.verts.size() / 3;
  std::size_t tris_before = target_shape.tris.size() / 3;
  for (std::size_t i = 1; i < request.blocks.size(); ++i) {
    const auto block = request.blocks[i];
    auto shape = read_shape(nif, block);
    if (shape.verts.empty()) throw std::invalid_argument("block " + std::to_string(block) + " has no vertex data");
    const auto layout = shape_detail::read_layout(nif, block);
    const Bytes& target_bytes = model.blocks[target];
    if (!same_layout(target_bytes, target_layout, model.blocks[block], layout)) {
      throw std::invalid_argument("block " + std::to_string(block) + " has a different vertex layout");
    }
    if (!same_transform(shape_to_global(nif, block), target_global)) {
      throw std::invalid_argument("block " + std::to_string(block) +
                                  " sits in a different transform; bake it first");
    }
    if (shape.material != target_shape.material) {
      throw std::invalid_argument("block " + std::to_string(block) + " has a different material");
    }
    if (shape.textures != target_shape.textures) {
      throw std::invalid_argument("block " + std::to_string(block) + " has different textures");
    }
    if (layout.skinned != skinned) {
      throw std::invalid_argument("block " + std::to_string(block) + " mixes skinned with unskinned");
    }
    Donor donor{block, std::move(shape), layout, shape_to_global(nif, block), {}};
    if (skinned) {
      SkinBlocks donor_skin;
      if (const auto reason = read_skin_blocks(nif, model, block, donor.shape, donor_skin)) {
        throw std::invalid_argument(*reason);
      }
      donor.remap.assign(donor_skin.bone_names.size(), 0);
      for (std::size_t b = 0; b < donor_skin.bone_names.size(); ++b) {
        const auto found = merged_index.find(donor_skin.bone_names[b]);
        if (found != merged_index.end()) {
          const auto* want = merged_transforms.data() + found->second * k_bone_transform_bytes;
          const auto* have = donor_skin.transforms.data() + b * k_bone_transform_bytes;
          if (!std::equal(want, want + k_bone_transform_bytes, have)) {
            throw std::invalid_argument("bone \"" + donor_skin.bone_names[b] + "\" has a different bind transform");
          }
          donor.remap[b] = found->second;
          continue;
        }
        if (merged_names.size() >= k_max_bones) throw std::invalid_argument("the merged skin needs past 256 bones");
        donor.remap[b] = static_cast<std::uint32_t>(merged_names.size());
        merged_index[donor_skin.bone_names[b]] = static_cast<std::uint32_t>(merged_names.size());
        merged_names.push_back(donor_skin.bone_names[b]);
        merged_transforms.insert(merged_transforms.end(), donor_skin.transforms.begin() + b * k_bone_transform_bytes,
                                 donor_skin.transforms.begin() + (b + 1) * k_bone_transform_bytes);
        merged_refs.push_back(donor_skin.bone_refs[b]);
      }
    }
    verts_before += donor.shape.verts.size() / 3;
    tris_before += donor.shape.tris.size() / 3;
    donors.push_back(std::move(donor));
  }

  if (verts_before > 65535) throw std::invalid_argument("the joined shape needs past 65535 vertices");
  Bytes& target_bytes = model.blocks[target];
  std::uint32_t total_verts = static_cast<std::uint32_t>(target_layout.vertex_count);
  std::uint32_t total_tris = static_cast<std::uint32_t>(target_layout.triangle_count);
  {
    Bytes vertices(target_bytes.begin() + static_cast<std::ptrdiff_t>(target_layout.vertices_at),
                   target_bytes.begin() + static_cast<std::ptrdiff_t>(target_layout.vertices_at +
                                                                      target_layout.vertex_count *
                                                                          target_layout.stride));
    Bytes triangles(target_bytes.begin() + static_cast<std::ptrdiff_t>(target_layout.triangles_at),
                    target_bytes.begin() + static_cast<std::ptrdiff_t>(target_layout.triangles_at +
                                                                       target_layout.triangle_count *
                                                                           k_triangle_bytes));
    std::uint32_t base = static_cast<std::uint32_t>(target_layout.vertex_count);
    for (const auto& donor : donors) {
      const Bytes& donor_bytes = model.blocks[donor.block];
      for (std::size_t v = 0; v < donor.layout.vertex_count; ++v) {
        const auto from = donor_bytes.begin() +
                          static_cast<std::ptrdiff_t>(donor.layout.vertices_at + v * donor.layout.stride);
        Bytes vertex(from, from + static_cast<std::ptrdiff_t>(donor.layout.stride));
        if (skinned) {
          for (std::size_t k = 0; k < 4; ++k) {
            const auto old_index = std::to_integer<std::uint8_t>(vertex[donor.layout.skin_at + 8 + k]);
            if (old_index >= donor.remap.size()) {
              if (read_int<std::uint16_t>(vertex, donor.layout.skin_at + 2 * k) == 0) {
                vertex[donor.layout.skin_at + 8 + k] = std::byte{0};
                continue;
              }
              throw std::invalid_argument("block " + std::to_string(donor.block) + " vertex " + std::to_string(v) +
                                          " names bone " + std::to_string(old_index) + ", past its skin");
            }
            vertex[donor.layout.skin_at + 8 + k] = std::byte{static_cast<std::uint8_t>(donor.remap[old_index])};
          }
        }
        vertices.insert(vertices.end(), vertex.begin(), vertex.end());
      }
      for (std::size_t t = 0; t < donor.layout.triangle_count * 3; ++t) {
        const auto index = read_int<std::uint16_t>(donor_bytes, donor.layout.triangles_at + t * 2);
        append_int(triangles, static_cast<std::uint16_t>(base + index));
      }
      base += static_cast<std::uint32_t>(donor.layout.vertex_count);
    }
    total_verts = base;
    total_tris = static_cast<std::uint32_t>(target_layout.triangle_count);
    for (const auto& donor : donors) total_tris += static_cast<std::uint32_t>(donor.layout.triangle_count);
    Bytes rebuilt(target_bytes.begin(), target_bytes.begin() + static_cast<std::ptrdiff_t>(target_layout.vertices_at));
    rebuilt.insert(rebuilt.end(), vertices.begin(), vertices.end());
    rebuilt.insert(rebuilt.end(), triangles.begin(), triangles.end());
    const auto tail_at = target_layout.triangles_at + target_layout.triangle_count * k_triangle_bytes;
    rebuilt.insert(rebuilt.end(), target_bytes.begin() + static_cast<std::ptrdiff_t>(tail_at), target_bytes.end());
    target_bytes = std::move(rebuilt);
    write_counts(target_bytes, target_layout, total_tris, total_verts);
  }
  if (skinned) {
    Bytes instance;
    append_int(instance, target_skin.skeleton_root);
    append_int(instance, static_cast<std::int32_t>(target_skin.bonedata));
    append_int(instance, static_cast<std::uint32_t>(merged_names.size()));
    for (const auto ref : merged_refs) append_int(instance, ref);
    instance.insert(instance.end(), target_skin.scales_trailer.begin(), target_skin.scales_trailer.end());
    model.blocks[target_skin.instance] = std::move(instance);
    Bytes bonedata;
    append_int(bonedata, static_cast<std::uint32_t>(merged_names.size()));
    bonedata.insert(bonedata.end(), merged_transforms.begin(), merged_transforms.end());
    model.blocks[target_skin.bonedata] = std::move(bonedata);
  }
  {
    std::vector<float> positions = target_shape.verts;
    for (const auto& donor : donors) positions.insert(positions.end(), donor.shape.verts.begin(), donor.shape.verts.end());
    shape_detail::write_sphere(target_bytes, target_layout,
                               import_detail::bounding_sphere(shape_detail::to_vec3(positions)));
  }
  auto bytes = write_detail::serialize(model);
  std::vector<std::uint32_t> ordered;
  for (const auto& donor : donors) ordered.push_back(donor.block);
  std::sort(ordered.begin(), ordered.end(), std::greater<std::uint32_t>());
  std::uint32_t live_target = target;
  std::vector<std::uint32_t> removed;
  for (std::size_t i = 0; i < ordered.size(); ++i) {
    const auto donor = ordered[i];
    const auto live = read_nif(bytes);
    auto removal = remove_block(live, donor);
    removal.removed.push_back(donor);
    const auto shift = [&](std::uint32_t index) {
      return index - static_cast<std::uint32_t>(std::count_if(
                         removal.removed.begin(), removal.removed.end(),
                         [index](std::uint32_t removed_block) { return removed_block < index; }));
    };
    live_target = shift(live_target);
    for (std::size_t j = i + 1; j < ordered.size(); ++j) ordered[j] = shift(ordered[j]);
    bytes = std::move(removal.bytes);
  }
  for (const auto& donor : donors) removed.push_back(donor.block);
  std::sort(removed.begin(), removed.end());
  const auto live = read_nif(bytes);
  const auto check = read_shape(live, live_target);
  if (check.verts.size() / 3 != verts_before || check.tris.size() / 3 != tris_before) {
    throw std::runtime_error("internal error: the joined shape does not hold every vertex");
  }
  if (report != nullptr) {
    report->target = live_target;
    report->removed = removed;
    report->vertices_before = target_layout.vertex_count;
    report->vertices_after = verts_before;
    report->triangles_before = target_layout.triangle_count;
    report->triangles_after = tris_before;
  }
  return bytes;
}

std::vector<std::byte> separate_shape(const NifFile& nif, const SeparateRequest& request, SeparateReport* report) {
  if (request.groups.size() < 2) throw std::invalid_argument("separate_shape needs at least two groups");
  if (request.block >= nif.blocks().size()) throw std::invalid_argument("separate_shape names a block past the file");
  if (nif.blocks()[request.block].type != k_plain_type) {
    throw std::invalid_argument("separate_shape supports only BSTriShape");
  }
  const auto shape = read_shape(nif, request.block);
  const auto layout = shape_detail::read_layout(nif, request.block);
  const std::size_t faces = layout.triangle_count;
  std::vector<bool> covered(faces, false);
  for (std::size_t g = 0; g < request.groups.size(); ++g) {
    if (request.groups[g].empty()) throw std::invalid_argument("separate_shape group " + std::to_string(g) + " is empty");
    for (const auto tri : request.groups[g]) {
      if (tri >= faces) throw std::invalid_argument("separate_shape names triangle " + std::to_string(tri));
      if (covered[tri]) throw std::invalid_argument("separate_shape names triangle " + std::to_string(tri) + " twice");
      covered[tri] = true;
    }
  }
  if (!std::all_of(covered.begin(), covered.end(), [](bool v) { return v; })) {
    throw std::invalid_argument("separate_shape groups leave triangles uncovered");
  }
  CustomizationRemap remap;
  if (const auto reason = remap_detail::load_for_op(nif, request.block, remap)) {
    throw std::invalid_argument("separate_shape cannot follow the remap data: " + *reason);
  }
  const auto parent = nif.parent(request.block);
  if (parent < 0) throw std::invalid_argument("separate_shape needs a parented shape");
  const auto parent_block = static_cast<std::uint32_t>(parent);

  auto bytes = nif.bytes();
  const std::uint32_t copies = static_cast<std::uint32_t>(request.groups.size() - 1);
  for (std::uint32_t i = 0; i < copies; ++i) {
    const auto live = read_nif(bytes);
    bytes = duplicate_block(live, request.block);
  }
  for (std::uint32_t i = 0; i < copies; ++i) {
    const auto live = read_nif(bytes);
    bytes = append_child(live, parent_block, static_cast<std::uint32_t>(live.blocks().size() - copies + i));
  }
  const auto live = read_nif(bytes);
  auto model = write_detail::load_model(live);
  std::vector<std::uint32_t> blocks{request.block};
  for (std::uint32_t i = 0; i < copies; ++i) blocks.push_back(static_cast<std::uint32_t>(live.blocks().size() - copies + i));
  for (std::size_t g = 0; g < request.groups.size(); ++g) {
    auto group = request.groups[g];
    std::sort(group.begin(), group.end());
    const auto source_of_vertex = filter_geometry(model, blocks[g], layout, group, layout.full, shape.verts);
    if (remap.remap_block >= 0) {
      const auto records = reindex_remap_records(remap.records, source_of_vertex);
      const auto owned_block = g == 0 ? remap.remap_block : remap_detail::clone_extra(model, blocks[g], remap.remap_block);
      remap_detail::store_records(model, owned_block, records);
    }
  }
  bytes = write_detail::serialize(model);
  const auto check = read_nif(bytes);
  for (std::size_t g = 0; g < request.groups.size(); ++g) {
    if (read_shape(check, blocks[g]).tris.size() / 3 != request.groups[g].size()) {
      throw std::runtime_error("internal error: a separated shape lost triangles");
    }
  }
  if (report != nullptr) report->blocks = blocks;
  return bytes;
}

std::vector<std::byte> separate_by_bone(const NifFile& nif, std::uint32_t block, SeparateReport* report) {
  if (block >= nif.blocks().size()) throw std::invalid_argument("separate_by_bone names a block past the file");
  const auto shape = read_shape(nif, block);
  if (!shape_detail::read_layout(nif, block).skinned || shape.skin_ref < 0) {
    throw std::invalid_argument("separate_by_bone needs a skinned shape");
  }
  if (shape.bone_indices.size() != shape.verts.size() / 3 * 4) {
    throw std::invalid_argument("separate_by_bone needs per-vertex bone indices");
  }
  std::map<std::uint32_t, std::vector<std::uint32_t>> groups;
  const std::size_t faces = shape.tris.size() / 3;
  for (std::size_t t = 0; t < faces; ++t) {
    std::map<std::uint32_t, float> total;
    for (std::size_t k = 0; k < 3; ++k) {
      const auto v = shape.tris[3 * t + k];
      for (std::size_t s = 0; s < 4; ++s) {
        total[shape.bone_indices[4 * v + s]] += shape.weights[4 * v + s];
      }
    }
    std::uint32_t best = 0;
    float best_weight = 0.0f;
    for (const auto& [bone, weight] : total) {
      if (weight > best_weight) {
        best_weight = weight;
        best = bone;
      }
    }
    if (!(best_weight > 0.0f)) {
      throw std::invalid_argument("triangle " + std::to_string(t) + " has no positive bone weight");
    }
    groups[best].push_back(static_cast<std::uint32_t>(t));
  }
  if (groups.size() < 2) throw std::invalid_argument("separate_by_bone needs triangles on two bones at least");
  SeparateRequest request{block, {}};
  for (auto& [bone, tris] : groups) request.groups.push_back(std::move(tris));
  return separate_shape(nif, request, report);
}

}

// --- shape_ops_layout.cpp ---
namespace fo4::nif::shape_detail {
namespace {

using namespace write_detail;

constexpr std::uint32_t k_has_uv = 1U << 1;
constexpr std::uint32_t k_has_uv2 = 1U << 2;
constexpr std::uint32_t k_has_normal = 1U << 3;
constexpr std::uint32_t k_has_tangent = 1U << 4;
constexpr std::uint32_t k_has_colour = 1U << 5;
constexpr std::uint32_t k_has_skin = 1U << 6;
constexpr std::uint32_t k_full_precision = 1U << 10;
constexpr std::size_t k_transform_bytes = 52;
constexpr std::size_t k_sphere_bytes = 16;
constexpr std::size_t k_reference_bytes = 12;
constexpr std::size_t k_triangle_bytes = 6;
constexpr std::size_t k_full_head = 16;
constexpr std::size_t k_half_head = 8;
constexpr std::size_t k_full_bitangent_x = 12;
constexpr std::size_t k_half_bitangent_x = 6;
constexpr std::size_t k_uv_bytes = 4;
constexpr std::size_t k_component_bytes = 4;
constexpr std::size_t k_axes = 3;
constexpr std::size_t k_sphere_terms = 4;
constexpr std::size_t k_transform_terms = 13;

constexpr std::array<float, k_transform_terms> k_identity_transform{0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
                                                                    1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};

void put_float_at(Bytes& bytes, std::size_t offset, float value) {
  write_int(bytes, offset, std::bit_cast<std::uint32_t>(value));
}

void put_unit_bytes(Bytes& bytes, std::size_t offset, const Vec3& value) {
  for (std::size_t k = 0; k < k_axes; ++k) bytes[offset + k] = std::byte{unit_byte(value[k])};
}

}

std::vector<Vec3> to_vec3(const std::vector<float>& flat) {
  std::vector<Vec3> out;
  out.reserve(flat.size() / k_axes);
  for (std::size_t i = 0; i + k_axes <= flat.size(); i += k_axes) out.push_back({flat[i], flat[i + 1], flat[i + 2]});
  return out;
}

Mesh shape_mesh(const Shape& shape) {
  Mesh mesh;
  mesh.positions = to_vec3(shape.verts);
  mesh.normals = to_vec3(shape.normals);
  for (std::size_t i = 0; i + 1 < shape.uvs.size(); i += 2) mesh.uvs.push_back({shape.uvs[i], shape.uvs[i + 1]});
  mesh.tris.assign(shape.tris.begin(), shape.tris.end());
  return mesh;
}

Layout read_layout(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_av_header(cursor, nif);
  Layout layout;
  layout.transform_at = cursor.position() - k_transform_bytes;
  cursor.read_i32();
  layout.sphere_at = cursor.position();
  cursor.read_bytes(k_sphere_bytes);
  cursor.read_bytes(k_reference_bytes);
  const auto low = cursor.read_u32();
  const auto high = cursor.read_u32();
  const auto descriptor = static_cast<std::uint64_t>(low) | (static_cast<std::uint64_t>(high) << 32U);
  layout.triangle_count = static_cast<std::size_t>(cursor.read_u32());
  layout.vertex_count = static_cast<std::size_t>(cursor.read_u16());
  cursor.read_u32();
  layout.vertices_at = cursor.position();
  layout.stride = static_cast<std::size_t>(descriptor & 0xFU) * 4;
  const auto flags = static_cast<std::uint32_t>(descriptor >> 44U);
  const bool has_uv2 = (flags & k_has_uv2) != 0;
  layout.full = (flags & k_full_precision) != 0;
  layout.skinned = (flags & k_has_skin) != 0;
  layout.has_uv = (flags & k_has_uv) != 0;
  layout.has_normal = (flags & k_has_normal) != 0;
  layout.has_tangent = (flags & k_has_tangent) != 0;
  layout.bitangent_x_at = layout.full ? k_full_bitangent_x : k_half_bitangent_x;
  layout.normal_at = (layout.full ? k_full_head : k_half_head) + (layout.has_uv ? k_uv_bytes : 0) +
                     (has_uv2 ? k_uv_bytes : 0);
  layout.skin_at = layout.normal_at + (layout.has_normal ? k_component_bytes : 0) +
                   (layout.has_tangent ? k_component_bytes : 0) +
                   ((flags & k_has_colour) != 0 ? k_component_bytes : 0);
  layout.triangles_at = layout.vertices_at + layout.vertex_count * layout.stride;
  return layout;
}

Frame read_frame(const Shape& shape, const Layout& layout) {
  Frame frame;
  if (layout.has_normal) frame.normals = to_vec3(shape.normals);
  if (layout.has_tangent) frame.tangents = to_vec3(shape.tangents);
  if (layout.has_normal && layout.has_tangent) frame.bitangents = to_vec3(shape.bitangents);
  return frame;
}

void write_frame(Bytes& bytes, const Layout& layout, const Frame& frame) {
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    const auto vertex = layout.vertices_at + v * layout.stride;
    const auto attribute = vertex + layout.normal_at;
    if (layout.has_normal) put_unit_bytes(bytes, attribute, frame.normals[v]);
    if (layout.has_tangent) {
      put_unit_bytes(bytes, attribute + (layout.has_normal ? k_component_bytes : 0), frame.tangents[v]);
    }
    if (!layout.has_normal || !layout.has_tangent) continue;
    bytes[attribute + 3] = std::byte{unit_byte(frame.bitangents[v][1])};
    bytes[attribute + 7] = std::byte{unit_byte(frame.bitangents[v][2])};
    if (layout.full) {
      put_float_at(bytes, vertex + layout.bitangent_x_at, frame.bitangents[v][0]);
    } else {
      write_int(bytes, vertex + layout.bitangent_x_at, half_bits(frame.bitangents[v][0]));
    }
  }
}

void write_positions(Bytes& bytes, const Layout& layout, const std::vector<Vec3>& positions) {
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    const auto vertex = layout.vertices_at + v * layout.stride;
    for (std::size_t k = 0; k < k_axes; ++k) put_float_at(bytes, vertex + k * k_component_bytes, positions[v][k]);
  }
}

void swap_winding(Bytes& bytes, const Layout& layout) {
  for (std::size_t t = 0; t < layout.triangle_count; ++t) {
    const auto at = layout.triangles_at + t * k_triangle_bytes;
    const auto second = read_int<std::uint16_t>(bytes, at + 2);
    write_int(bytes, at + 2, read_int<std::uint16_t>(bytes, at + 4));
    write_int(bytes, at + 4, second);
  }
}

void write_sphere(Bytes& bytes, const Layout& layout, const std::array<float, 4>& sphere) {
  for (std::size_t k = 0; k < k_sphere_terms; ++k) {
    put_float_at(bytes, layout.sphere_at + k * k_component_bytes, sphere[k]);
  }
}

void write_identity_transform(Bytes& bytes, const Layout& layout) {
  for (std::size_t k = 0; k < k_transform_terms; ++k) {
    put_float_at(bytes, layout.transform_at + k * k_component_bytes, k_identity_transform[k]);
  }
}

}
