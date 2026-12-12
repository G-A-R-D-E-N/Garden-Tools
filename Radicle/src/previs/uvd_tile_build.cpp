#include "fo4/previs/uvd_tile_build.hpp"

#include "fo4/core/error.hpp"
#include "fo4/previs/uvd.hpp"
#include "fo4/previs/uvd_hiz.hpp"
#include "fo4/previs/uvd_tile_body.hpp"
#include "fo4/previs/uvd_tile_check.hpp"
#include "fo4/previs/uvd_tile_header.hpp"
#include "uvd_tile_internal.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>
#include <unordered_set>

namespace fo4::previs {

using namespace detail;

namespace {

constexpr std::array<std::uint16_t, 2> k_full{0, 0xffff};
constexpr float k_flt_max = std::numeric_limits<float>::max();
constexpr std::uint32_t k_expand_min = 16;
constexpr std::uint32_t k_expand_max = 128;

bool finite_box(const std::array<float, 6>& box) {
  return std::all_of(box.begin(), box.end(), [](float v) { return std::isfinite(v); });
}

void require_box(const std::array<float, 6>& box, const std::string& label) {
  if (!finite_box(box)) {
    fail("build: " + label + " has a non-finite coordinate");
  }
  for (std::size_t a = 0; a < 3; ++a) {
    if (!(box[a] <= box[3 + a])) {
      fail("build: " + label + " has min above max");
    }
  }
}

UvdTileBody open_tile(const std::array<float, 6>& box, std::uint32_t object_count, float expand) {
  UvdTileBody tile;
  tile.box = box;
  tile.leaf = true;
  tile.expand = expand;
  tile.cluster_count = 1;
  UvdCell cell;
  cell.portal_count = k_uvd_build_faces;
  cell.list_count = object_count;
  cell.x = k_full;
  cell.y = k_full;
  cell.z = k_full;
  tile.cells.push_back(cell);
  for (std::uint32_t face = 0; face < k_uvd_build_faces; ++face) {
    UvdPortal portal;
    portal.target = k_uvd_outside_target;
    portal.outside = 1;
    portal.face = face;
    portal.plane = (face & 1u) != 0 ? 0xffffu : 0u;
    portal.rect0 = k_full;
    portal.rect1 = k_full;
    tile.portals.push_back(portal);
  }
  UvdKd kd;
  kd.node_count = 1;
  kd.map_width = 1;
  kd.symbols = {3};
  kd.entries = {0};
  tile.kd = kd;
  return tile;
}

UvdHeader open_header(const UvdBuildInput& input, const std::array<float, 6>& world, float lod) {
  UvdHeader h;
  h.banner = input.banner.empty() ? std::string(k_uvd_default_banner) : input.banner;
  h.lod_base = k_uvd_lod_base;
  h.world_min = {world[0], world[1], world[2]};
  h.world_max = {world[3], world[4], world[5]};
  h.top_symbols = {3};
  h.top_splits = {k_flt_max};
  h.lod = {lod};
  const std::uint32_t count = static_cast<std::uint32_t>(input.objects.size());
  for (const UvdBuildObject& object : input.objects) {
    h.objects.boxes.push_back(object.box);
    h.objects.ids.push_back(object.id);
  }
  const std::uint32_t second_width = static_cast<std::uint32_t>(std::bit_width(count));
  h.widths = {count != 0 ? 1u : 0u, second_width, 0, 0};
  if (count != 0) {
    h.run_a = {{0, count}};
  }
  UvdCluster cluster;
  cluster.x = k_full;
  cluster.y = k_full;
  cluster.z = k_full;
  h.clusters = {cluster};
  UvdKd trivial;
  trivial.node_count = 1;
  trivial.map_width = 1;
  trivial.symbols = {3};
  trivial.entries = {0};
  h.child_trees.assign(k_uvd_build_faces, trivial);
  UvdLeafRowBytes row;
  row.words = {k_uvd_build_faces, 0, 0};
  h.child_rows = {row};
  return h;
}

// Constraint: the eyes cover the cell box when there is one, otherwise the extent of the objects and occluders padded by one view margin; nothing finite gives an empty volume.
std::array<float, 6> view_volume(const UvdBuildInput& input) {
  if (input.cell_box) return *input.cell_box;
  constexpr float k_inf = std::numeric_limits<float>::infinity();
  std::array<float, 6> volume{k_inf, k_inf, k_inf, -k_inf, -k_inf, -k_inf};
  const auto grow = [&volume](float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    const std::array<float, 3> p{x, y, z};
    for (std::size_t a = 0; a < 3; ++a) {
      volume[a] = std::min(volume[a], p[a]);
      volume[3 + a] = std::max(volume[3 + a], p[a]);
    }
  };
  for (const UvdBuildObject& object : input.objects) {
    grow(object.box[0], object.box[1], object.box[2]);
    grow(object.box[3], object.box[4], object.box[5]);
  }
  for (const std::array<float, 9>& t : input.occluders) {
    for (std::size_t v = 0; v < 3; ++v) grow(t[3 * v], t[3 * v + 1], t[3 * v + 2]);
  }
  for (std::size_t a = 0; a < 3; ++a) {
    volume[a] -= k_hiz_view_margin;
    volume[3 + a] += k_hiz_view_margin;
  }
  return volume;
}

}  // namespace

std::optional<std::array<float, 6>> uvd_positions_box(std::span<const float> xyz) {
  if (xyz.empty() || xyz.size() % 3 != 0) {
    return std::nullopt;
  }
  std::array<float, 6> box{xyz[0], xyz[1], xyz[2], xyz[0], xyz[1], xyz[2]};
  for (std::size_t i = 0; i < xyz.size(); i += 3) {
    for (std::size_t a = 0; a < 3; ++a) {
      const float v = xyz[i + a];
      if (!std::isfinite(v)) {
        return std::nullopt;
      }
      box[a] = std::min(box[a], v);
      box[3 + a] = std::max(box[3 + a], v);
    }
  }
  return box;
}

float uvd_tile_lod(const std::array<float, 6>& box, float lod_base) {
  const double volume = (static_cast<double>(box[3]) - static_cast<double>(box[0])) * (static_cast<double>(box[4]) - static_cast<double>(box[1])) *
                        (static_cast<double>(box[5]) - static_cast<double>(box[2]));
  return static_cast<float>(std::cbrt(volume) / static_cast<double>(lod_base));
}

float uvd_default_expand(const std::array<float, 6>& box) {
  const double longest = std::max({static_cast<double>(box[3]) - static_cast<double>(box[0]), static_cast<double>(box[4]) - static_cast<double>(box[1]),
                                   static_cast<double>(box[5]) - static_cast<double>(box[2])});
  std::uint32_t expand = k_expand_min;
  while (expand < k_expand_max && static_cast<double>(expand) * 2.0 <= longest / 64.0) {
    expand *= 2;
  }
  return static_cast<float>(expand);
}

std::array<float, 6> uvd_build_world_box(const UvdBuildInput& input) {
  std::optional<std::array<float, 6>> world = input.cell_box;
  if (world) {
    require_box(*world, "cell box");
  }
  for (std::size_t i = 0; i < input.objects.size(); ++i) {
    const std::array<float, 6>& box = input.objects[i].box;
    require_box(box, "object " + std::to_string(i) + " box");
    if (!world) {
      world = box;
      continue;
    }
    for (std::size_t a = 0; a < 3; ++a) {
      (*world)[a] = std::min((*world)[a], box[a]);
      (*world)[3 + a] = std::max((*world)[3 + a], box[3 + a]);
    }
  }
  if (!world) {
    fail("build: no cell box and no objects");
  }
  for (std::size_t a = 0; a < 3; ++a) {
    if (!((*world)[3 + a] > (*world)[a])) {
      (*world)[3 + a] = (*world)[a] + k_uvd_lod_base;
    }
  }
  if (!finite_box(*world)) {
    fail("build: world box is not finite");
  }
  return *world;
}

std::vector<UvdBuildObject> uvd_cull_occluded(const UvdBuildInput& input) {
  if (input.occluders.empty() || input.objects.empty()) return input.objects;
  std::vector<std::array<float, 6>> boxes;
  boxes.reserve(input.objects.size());
  for (const UvdBuildObject& object : input.objects) boxes.push_back(object.box);
  const std::vector<std::uint8_t> hidden = uvd_hiz_hidden(input.occluders, boxes, uvd_hiz_sample_points(view_volume(input)));
  std::vector<UvdBuildObject> visible;
  visible.reserve(input.objects.size());
  for (std::size_t i = 0; i < input.objects.size(); ++i) {
    if (hidden[i] == 0) visible.push_back(input.objects[i]);
  }
  return visible;
}

UvdTileModel build_conservative_uvd_model(const UvdBuildInput& input) {
  UvdBuildInput visible = input;
  visible.objects = uvd_cull_occluded(input);
  const std::array<float, 6> world = uvd_build_world_box(visible);
  std::unordered_set<std::uint32_t> ids;
  for (const UvdBuildObject& object : visible.objects) {
    if (!ids.insert(object.id).second) {
      fail("build: object id " + hex(object.id) + " is repeated");
    }
  }
  if (visible.objects.size() >= (std::size_t{1} << 31)) {
    fail("build: too many objects");
  }
  UvdBodies bodies;
  bodies.slots.push_back(open_tile(world, static_cast<std::uint32_t>(visible.objects.size()), visible.expand.value_or(uvd_default_expand(world))));
  const UvdHeader header = open_header(visible, world, uvd_tile_lod(world, k_uvd_lod_base));
  return encode_uvd_header(header, encode_uvd_bodies(bodies, UvdTileModel{}));
}

UvdBytes write_uvd_tome_tiled(const UvdBuildInput& input) {
  UvdBytes bytes = write_uvd_tiles(build_conservative_uvd_model(input));
  const std::vector<std::string> issues = validate_uvd_tome_tiled(bytes);
  if (!issues.empty()) {
    fail("build: the written tome is invalid: " + issues.front());
  }
  return bytes;
}

std::filesystem::path uvd_tome_path(const std::filesystem::path& data_dir, std::string_view plugin_folder,
                                    std::uint32_t cell_low24) {
  char name[16]{};
  std::snprintf(name, sizeof(name), "%08X.uvd", cell_low24 & 0xFFFFFFu);
  return data_dir / "Vis" / std::string(plugin_folder) / name;
}

std::filesystem::path write_visi_tome(const std::filesystem::path& data_dir, std::string_view plugin_folder,
                                      std::uint32_t cell_low24, std::span<const std::byte> tome) {
  const std::vector<std::string> issues = validate_uvd_tome_tiled(tome);
  if (!issues.empty()) {
    throw parse_error(0, "the generated tome is invalid: " + issues.front());
  }
  const std::filesystem::path path = uvd_tome_path(data_dir, plugin_folder, cell_low24);
  std::error_code status;
  std::filesystem::create_directories(path.parent_path(), status);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    throw parse_error(0, "the generated tome could not be opened for writing");
  }
  out.write(reinterpret_cast<const char*>(tome.data()), static_cast<std::streamsize>(tome.size()));
  out.close();
  if (!out) {
    throw parse_error(0, "the generated tome could not be written");
  }
  return path;
}

std::vector<std::string> validate_uvd_tome_tiled(std::span<const std::byte> bytes) {
  std::vector<std::string> issues = validate_uvd(bytes);
  if (!issues.empty()) {
    return issues;
  }
  try {
    for (const UvdTileViolation& v : validate_uvd_tiles(parse_uvd_tiles(bytes))) {
      issues.push_back(v.claim + ": " + std::to_string(v.failed) + "/" + std::to_string(v.of));
    }
  } catch (const UvdTileLayoutError& e) {
    issues.push_back(e.reason());
  }
  return issues;
}

}  // namespace fo4::previs
