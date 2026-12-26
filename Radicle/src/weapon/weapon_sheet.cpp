#include "weapon_canvas.hpp"
#include "weapon_internal.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>

namespace fo4::weapon::detail {
namespace {

using nlohmann::json;

constexpr int k_margin = 8;
constexpr int k_gap = 8;
constexpr int k_panel_width = 480;
constexpr int k_pad = 16;
constexpr int k_max_content = 360;
constexpr int k_min_panel = 96;
constexpr int k_header = 60;
constexpr int k_row_label = 16;
constexpr int k_line = 12;
constexpr int k_columns = 3;
constexpr int k_sheet_width = 2 * k_margin + k_columns * k_panel_width + (k_columns - 1) * k_gap;
constexpr int k_part_columns = 4;
constexpr int k_marker_columns = 2;
constexpr std::size_t k_max_listed_parts = 48;
constexpr std::size_t k_max_listed_markers = 60;
constexpr std::size_t k_sides = 2;
constexpr float k_min_extent = 1.0f;
constexpr float k_max_coordinate = 1.0e6f;
constexpr float k_edge_depth_pixels = 3.0f;
constexpr float k_edge_shade = 0.45f;
constexpr float k_scale_bar_pixels = 150.0f;
constexpr float k_off_distance = 0.05f;

constexpr Rgb k_background{18, 20, 24};
constexpr Rgb k_panel{34, 37, 44};
constexpr Rgb k_origin{74, 80, 94};
constexpr Rgb k_ink{228, 231, 238};
constexpr Rgb k_dim{146, 152, 166};
constexpr Rgb k_base_mark{255, 255, 255};
constexpr Rgb k_new_mark{255, 64, 255};
constexpr Rgb k_shadow{0, 0, 0};
constexpr Rgb k_both{172, 172, 178};
constexpr Rgb k_base_only{70, 130, 230};
constexpr Rgb k_new_only{240, 140, 40};

constexpr std::array<Rgb, 16> k_palette{{{230, 85, 70}, {80, 175, 90}, {70, 135, 220}, {225, 185, 50},
                                         {150, 105, 210}, {50, 180, 185}, {235, 130, 45}, {165, 205, 60},
                                         {215, 110, 150}, {120, 140, 165}, {175, 125, 80}, {100, 205, 155},
                                         {125, 120, 235}, {195, 185, 135}, {190, 65, 110}, {115, 175, 235}}};

struct View {
  const char* name;
  const char* title;
  const char* across_axis;
  const char* up_axis;
  std::size_t across;
  float across_sign;
  std::size_t up;
  float up_sign;
  std::size_t toward;
};

// Invariant: the weapon frame is +X right, +Y to the muzzle and +Z up; the viewer is on the positive side of toward.
constexpr std::array<View, 3> k_views{{
    {"side", "SIDE   +Y RIGHT   +Z UP", "+Y", "+Z", 1, 1.0f, 2, 1.0f, 0},
    {"top", "TOP   +Y RIGHT   -X UP", "+Y", "-X", 1, 1.0f, 0, -1.0f, 2},
    {"front", "FRONT, SEEN FROM THE MUZZLE END   -X RIGHT   +Z UP", "-X", "+Z", 0, -1.0f, 2, 1.0f, 1},
}};

struct Part {
  std::string name;
  std::array<bool, k_sides> in{};
};

struct Mesh {
  int part{0};
  std::vector<Vec3> points;
  std::vector<std::uint16_t> tris;
};

struct Marker {
  std::string name;
  bool connect{false};
  std::array<std::optional<Vec3>, k_sides> at;
};

struct Window {
  float low_across{std::numeric_limits<float>::max()};
  float high_across{std::numeric_limits<float>::lowest()};
  float low_up{std::numeric_limits<float>::max()};
  float high_up{std::numeric_limits<float>::lowest()};
};

struct Projection {
  const View* view{nullptr};
  float mid_across{0.0f};
  float mid_up{0.0f};
  float scale{1.0f};
  float half_width{0.0f};
  float half_height{0.0f};

  std::array<float, 3> operator()(const Vec3& point) const {
    const float across = view->across_sign * point[view->across];
    const float up = view->up_sign * point[view->up];
    return {half_width + (across - mid_across) * scale, half_height - (up - mid_up) * scale, point[view->toward]};
  }
};

bool usable(const Vec3& point) {
  return std::all_of(point.begin(), point.end(),
                     [](float value) { return std::isfinite(value) && std::fabs(value) <= k_max_coordinate; });
}

Rgb shade(Rgb colour, float factor) {
  return {static_cast<std::uint8_t>(colour.r * factor), static_cast<std::uint8_t>(colour.g * factor),
          static_cast<std::uint8_t>(colour.b * factor)};
}

Rgb part_colour(std::size_t part) {
  const auto round = std::min<std::size_t>(part / k_palette.size(), 2);
  return shade(k_palette[part % k_palette.size()], 1.0f - 0.3f * static_cast<float>(round));
}

std::string hex(Rgb colour) {
  char out[8]{};
  std::snprintf(out, sizeof(out), "#%02x%02x%02x", colour.r, colour.g, colour.b);
  return out;
}

std::string decimal(float value, bool sign) {
  char out[64]{};
  std::snprintf(out, sizeof(out), sign ? "%+.2f" : "%.2f", static_cast<double>(value));
  return out;
}

std::string clipped(const std::string& text, std::size_t most) {
  return text.size() <= most ? text : text.substr(0, most - 2) + "..";
}

std::string part_name(const nif::NifFile& nif, std::uint32_t block) {
  const auto root = static_cast<std::int32_t>(root_block(nif));
  auto at = nif.parent(block);
  for (std::size_t steps = 0; at >= 0 && at != root && steps < nif.blocks().size(); ++steps) {
    const auto index = static_cast<std::uint32_t>(at);
    if (nif.node_for_block(index) >= 0) {
      if (auto name = block_name(nif, index); !name.empty()) return name;
    }
    at = nif.parent(index);
  }
  auto name = block_name(nif, block);
  return name.empty() ? "shape " + std::to_string(block) : name;
}

int part_index(std::vector<Part>& parts, const std::string& name) {
  const auto wanted = lower(name);
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (lower(parts[i].name) == wanted) return static_cast<int>(i);
  }
  parts.push_back({name, {}});
  return static_cast<int>(parts.size() - 1);
}

std::vector<Mesh> meshes(const nif::NifFile& nif, std::size_t side, std::vector<Part>& parts) {
  std::vector<Mesh> out;
  for (const auto block : scene_blocks(nif)) {
    if (!nif::is_shape_block_type(nif.blocks()[block].type)) continue;
    const auto shape = nif::read_shape(nif, block);
    if (shape.hidden) continue;
    Mesh mesh;
    if (shape.skin_ref >= 0) {
      mesh.points = skinned_points(nif, block, Rig{}, {}, "Weapon");
    } else {
      const auto world = nif::shape_to_world(nif, block);
      for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
        mesh.points.push_back(transform_point(world, {shape.verts[v], shape.verts[v + 1], shape.verts[v + 2]}));
      }
    }
    if (mesh.points.empty() || shape.tris.size() < 3) continue;
    mesh.tris = shape.tris;
    mesh.part = part_index(parts, part_name(nif, block));
    parts[static_cast<std::size_t>(mesh.part)].in[side] = true;
    out.push_back(std::move(mesh));
  }
  return out;
}

void add_marker(std::vector<Marker>& markers, const std::string& name, bool connect, std::size_t side, const Vec3& at) {
  if (name.empty() || !usable(at)) return;
  const auto wanted = lower(name);
  for (auto& marker : markers) {
    if (marker.connect != connect || lower(marker.name) != wanted) continue;
    if (!marker.at[side]) marker.at[side] = at;
    return;
  }
  Marker marker{name, connect, {}};
  marker.at[side] = at;
  markers.push_back(std::move(marker));
}

void add_points(std::vector<Marker>& markers, const nif::NifFile& nif, const nif::Transform& change, std::size_t side) {
  for (const auto& point : placed_points(nif)) {
    add_marker(markers, point.name, true, side,
               transform_point(change, {point.world.t[0], point.world.t[1], point.world.t[2]}));
  }
}

void add_nodes(std::vector<Marker>& markers, const nif::NifFile& nif, const nif::Transform& change, std::size_t side) {
  for (const auto block : scene_blocks(nif)) {
    if (nif.node_for_block(block) < 0) continue;
    const auto world = nif::shape_to_world(nif, block);
    add_marker(markers, block_name(nif, block), false, side,
               transform_point(change, {world.t[0], world.t[1], world.t[2]}));
  }
}

void include(Window& window, const View& view, const Vec3& point) {
  if (!usable(point)) return;
  const float across = view.across_sign * point[view.across];
  const float up = view.up_sign * point[view.up];
  window.low_across = std::min(window.low_across, across);
  window.high_across = std::max(window.high_across, across);
  window.low_up = std::min(window.low_up, up);
  window.high_up = std::max(window.high_up, up);
}

Layer rasterise(const std::vector<Mesh>& model, const Projection& projection, int width, int height) {
  Layer out(width, height);
  for (const auto& mesh : model) {
    for (std::size_t i = 0; i + 2 < mesh.tris.size(); i += 3) {
      const std::size_t a = mesh.tris[i];
      const std::size_t b = mesh.tris[i + 1];
      const std::size_t c = mesh.tris[i + 2];
      if (a >= mesh.points.size() || b >= mesh.points.size() || c >= mesh.points.size()) continue;
      if (!usable(mesh.points[a]) || !usable(mesh.points[b]) || !usable(mesh.points[c])) continue;
      out.triangle({{projection(mesh.points[a]), projection(mesh.points[b]), projection(mesh.points[c])}}, mesh.part);
    }
  }
  return out;
}

bool on_edge(const Layer& layer, int x, int y, float depth_step) {
  const auto differs = [&](int other_x, int other_y) {
    return layer.part(other_x, other_y) != layer.part(x, y) ||
           std::fabs(layer.depth(other_x, other_y) - layer.depth(x, y)) > depth_step;
  };
  return (x > 0 && differs(x - 1, y)) || (y > 0 && differs(x, y - 1));
}

struct Panel {
  int x{0};
  int y{0};
  int width{0};
  int height{0};
};

void paint_parts(Canvas& canvas, const Panel& panel, const Layer& layer, float depth_step) {
  for (int y = 0; y < panel.height; ++y) {
    for (int x = 0; x < panel.width; ++x) {
      const int part = layer.part(x, y);
      if (part < 0) continue;
      const auto colour = part_colour(static_cast<std::size_t>(part));
      canvas.set(panel.x + x, panel.y + y, on_edge(layer, x, y, depth_step) ? shade(colour, k_edge_shade) : colour);
    }
  }
}

void paint_overlay(Canvas& canvas, const Panel& panel, const Layer& base, const Layer& fresh, float depth_step) {
  for (int y = 0; y < panel.height; ++y) {
    for (int x = 0; x < panel.width; ++x) {
      const bool under = base.part(x, y) >= 0;
      const bool over = fresh.part(x, y) >= 0;
      if (!under && !over) continue;
      const auto colour = under && over ? k_both : (under ? k_base_only : k_new_only);
      const bool edge = on_edge(over ? fresh : base, x, y, depth_step);
      canvas.set(panel.x + x, panel.y + y, edge ? shade(colour, k_edge_shade) : colour);
    }
  }
}

void outline_marker(Canvas& canvas, int x, int y, bool connect, Rgb colour) {
  if (connect) {
    canvas.line(x - 4, y, x, y - 4, colour);
    canvas.line(x, y - 4, x + 4, y, colour);
    canvas.line(x + 4, y, x, y + 4, colour);
    canvas.line(x, y + 4, x - 4, y, colour);
  } else {
    canvas.line(x - 3, y - 3, x + 3, y - 3, colour);
    canvas.line(x + 3, y - 3, x + 3, y + 3, colour);
    canvas.line(x + 3, y + 3, x - 3, y + 3, colour);
    canvas.line(x - 3, y + 3, x - 3, y - 3, colour);
  }
  canvas.set(x, y, colour);
}

std::array<int, 2> marker_pixel(const Panel& panel, const Projection& projection, const Vec3& at) {
  const auto placed = projection(at);
  return {panel.x + static_cast<int>(std::floor(placed[0])), panel.y + static_cast<int>(std::floor(placed[1]))};
}

void paint_markers(Canvas& canvas, const Panel& panel, const Projection& projection, const std::vector<Marker>& markers,
                   std::size_t column) {
  const bool overlay = column >= k_sides;
  for (std::size_t i = 0; i < markers.size(); ++i) {
    const auto& marker = markers[i];
    std::optional<std::array<int, 2>> label;
    for (std::size_t side = 0; side < k_sides; ++side) {
      if (!marker.at[side] || (!overlay && side != column)) continue;
      const auto [x, y] = marker_pixel(panel, projection, *marker.at[side]);
      outline_marker(canvas, x + 1, y + 1, marker.connect, k_shadow);
      outline_marker(canvas, x, y, marker.connect, side == 0 ? k_base_mark : k_new_mark);
      label = std::array<int, 2>{x, y};
    }
    if (!overlay || !label) continue;
    if (marker.at[0] && marker.at[1]) {
      const auto from = marker_pixel(panel, projection, *marker.at[0]);
      const auto to = marker_pixel(panel, projection, *marker.at[1]);
      canvas.line(from[0], from[1], to[0], to[1], k_new_mark);
    }
    const auto number = std::to_string(i + 1);
    canvas.text((*label)[0] + 7, (*label)[1] - 9, number, k_shadow);
    canvas.text((*label)[0] + 6, (*label)[1] - 10, number, k_ink);
  }
}

float scale_bar(float scale) {
  float out = 0.001f;
  for (float decade = 0.001f; decade <= 1.0e6f; decade *= 10.0f) {
    for (const float step : {1.0f, 2.0f, 5.0f}) {
      if (decade * step * scale <= k_scale_bar_pixels) out = decade * step;
    }
  }
  return out;
}

int listed_lines(std::size_t count, std::size_t most, int columns) {
  const auto shown = static_cast<int>(std::min(count, most));
  return (shown + columns - 1) / columns + (count > most ? 1 : 0);
}

void paint_header(Canvas& canvas, const SheetInput& input, float scale) {
  const auto title = input.base_name + "  VS  " + input.new_name;
  canvas.text(k_margin, 8, clipped(title, (k_sheet_width - 2 * k_margin) / (2 * k_glyph_advance)), k_ink, 2);

  const float units = scale_bar(scale);
  const int length = std::max(1, static_cast<int>(std::lround(units * scale)));
  canvas.line(k_margin, 31, k_margin + length, 31, k_ink);
  canvas.line(k_margin, 28, k_margin, 34, k_ink);
  canvas.line(k_margin + length, 28, k_margin + length, 34, k_ink);
  char label[64]{};
  std::snprintf(label, sizeof(label), "%g UNITS", static_cast<double>(units));
  canvas.text(k_margin + length + 8, 28, label, k_ink);
  canvas.text(k_margin + 280, 28, "REST POSE. ONE FRAME AND SCALE IN EVERY PANEL. GREY LINES CROSS AT THE WEAPON ORIGIN.",
              k_dim);

  const std::array<std::string, k_columns> columns{
      "BASE: " + input.base_name, "NEW: " + input.new_name,
      "OVERLAY: BLUE BASE ONLY, ORANGE NEW ONLY, GREY BOTH"};
  for (std::size_t column = 0; column < columns.size(); ++column) {
    canvas.text(k_margin + static_cast<int>(column) * (k_panel_width + k_gap), 46,
                clipped(columns[column], k_panel_width / k_glyph_advance), k_ink);
  }
}

int paint_parts_legend(Canvas& canvas, int top, const std::vector<Part>& parts) {
  constexpr int column_width = (k_sheet_width - 2 * k_margin) / k_part_columns;
  canvas.text(k_margin, top, "PARTS", k_ink);
  const auto shown = std::min(parts.size(), k_max_listed_parts);
  for (std::size_t i = 0; i < shown; ++i) {
    const int x = k_margin + static_cast<int>(i % k_part_columns) * column_width;
    const int y = top + k_line * (1 + static_cast<int>(i / k_part_columns));
    canvas.rect(x, y, 9, 9, part_colour(i));
    const char* only = parts[i].in[0] && parts[i].in[1] ? "" : (parts[i].in[0] ? " (BASE ONLY)" : " (NEW ONLY)");
    canvas.text(x + 14, y + 1, clipped(parts[i].name, 42) + only, k_ink);
  }
  const int lines = listed_lines(parts.size(), k_max_listed_parts, k_part_columns);
  if (parts.size() > shown) {
    canvas.text(k_margin, top + k_line * lines, "+" + std::to_string(parts.size() - shown) + " MORE PARTS", k_dim);
  }
  return top + k_line * (1 + lines) + k_gap;
}

void paint_marker_table(Canvas& canvas, int top, const std::vector<Marker>& markers) {
  constexpr int column_width = (k_sheet_width - 2 * k_margin) / k_marker_columns;
  canvas.text(k_margin, top,
              "MARKERS: DIAMOND = CONNECT POINT, SQUARE = ATTACH NODE, WHITE = BASE, MAGENTA = NEW. OFFSETS ARE NEW MINUS BASE.",
              k_ink);
  const auto shown = std::min(markers.size(), k_max_listed_markers);
  for (std::size_t i = 0; i < shown; ++i) {
    const auto& marker = markers[i];
    auto row = std::to_string(i + 1) + (i < 9 ? "  " : " ") + clipped(marker.name, 28);
    row.resize(34, ' ');
    row += marker.connect ? "CONNECT  " : "NODE     ";
    auto colour = k_dim;
    if (marker.at[0] && marker.at[1]) {
      const auto& base = *marker.at[0];
      const auto& fresh = *marker.at[1];
      const float distance = std::hypot(fresh[0] - base[0], fresh[1] - base[1], fresh[2] - base[2]);
      row += "D " + decimal(distance, false) + "  X " + decimal(fresh[0] - base[0], true) + " Y " +
             decimal(fresh[1] - base[1], true) + " Z " + decimal(fresh[2] - base[2], true);
      colour = distance > k_off_distance ? k_new_only : k_ink;
    } else {
      row += marker.at[0] ? "BASE ONLY" : "NEW ONLY";
    }
    canvas.text(k_margin + static_cast<int>(i % k_marker_columns) * column_width,
                top + k_line * (1 + static_cast<int>(i / k_marker_columns)), row, colour);
  }
  if (markers.size() > shown) {
    canvas.text(k_margin, top + k_line * listed_lines(markers.size(), k_max_listed_markers, k_marker_columns),
                "+" + std::to_string(markers.size() - shown) + " MORE, SEE THE REPORT", k_dim);
  }
}

json bounds_json(const std::vector<Mesh>& model) {
  Vec3 low{};
  Vec3 high{};
  bool any = false;
  for (const auto& mesh : model) {
    for (const auto& point : mesh.points) {
      if (!usable(point)) continue;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        low[axis] = any ? std::min(low[axis], point[axis]) : point[axis];
        high[axis] = any ? std::max(high[axis], point[axis]) : point[axis];
      }
      any = true;
    }
  }
  if (!any) return nullptr;
  return {{"low", low}, {"high", high}};
}

json markers_json(const std::vector<Marker>& markers) {
  auto out = json::array();
  for (std::size_t i = 0; i < markers.size(); ++i) {
    const auto& marker = markers[i];
    json entry{{"number", i + 1},
               {"name", marker.name},
               {"kind", marker.connect ? "connect point" : "attach node"},
               {"base", nullptr},
               {"new", nullptr},
               {"delta", nullptr},
               {"distance", nullptr}};
    if (marker.at[0]) entry["base"] = *marker.at[0];
    if (marker.at[1]) entry["new"] = *marker.at[1];
    if (marker.at[0] && marker.at[1]) {
      const auto& base = *marker.at[0];
      const auto& fresh = *marker.at[1];
      const Vec3 delta{fresh[0] - base[0], fresh[1] - base[1], fresh[2] - base[2]};
      entry["delta"] = delta;
      entry["distance"] = std::hypot(delta[0], delta[1], delta[2]);
    }
    out.push_back(std::move(entry));
  }
  return out;
}

}  // namespace

std::vector<std::uint8_t> render_sheet(const SheetInput& input, nlohmann::json& report,
                                       std::vector<std::string>& warnings) {
  std::vector<Part> parts;
  const std::array<std::vector<Mesh>, k_sides> models{meshes(input.base, 0, parts), meshes(input.fitted, 1, parts)};
  if (models[0].empty()) warnings.emplace_back("the reference weapon has no shape to draw");
  if (models[1].empty()) warnings.emplace_back("the new weapon has no shape to draw");

  // Constraint: the new weapon's markers come from its own file, since the fitted one carries copies of the reference's.
  std::vector<Marker> markers;
  add_points(markers, input.base, nif::Transform{}, 0);
  add_points(markers, input.attachment, input.change, 1);
  add_nodes(markers, input.base, nif::Transform{}, 0);
  add_nodes(markers, input.attachment, input.change, 1);

  std::array<Window, k_views.size()> windows{};
  float scale = std::numeric_limits<float>::max();
  for (std::size_t row = 0; row < k_views.size(); ++row) {
    auto& window = windows[row];
    for (const auto& model : models) {
      for (const auto& mesh : model) {
        for (const auto& point : mesh.points) include(window, k_views[row], point);
      }
    }
    if (window.low_across > window.high_across) {
      throw std::invalid_argument("neither weapon has a shape to draw");
    }
    for (const auto& marker : markers) {
      for (const auto& at : marker.at) {
        if (at) include(window, k_views[row], *at);
      }
    }
    const float across = std::max(window.high_across - window.low_across, k_min_extent);
    const float up = std::max(window.high_up - window.low_up, k_min_extent);
    scale = std::min({scale, static_cast<float>(k_panel_width - 2 * k_pad) / across,
                      static_cast<float>(k_max_content) / up});
  }

  std::array<int, k_views.size()> heights{};
  int height = k_header;
  for (std::size_t row = 0; row < k_views.size(); ++row) {
    const auto content = static_cast<int>(std::ceil((windows[row].high_up - windows[row].low_up) * scale));
    heights[row] = std::max(k_min_panel, content + 2 * k_pad);
    height += k_row_label + heights[row] + k_gap;
  }
  height += k_line * (1 + listed_lines(parts.size(), k_max_listed_parts, k_part_columns)) + k_gap;
  height += k_line * (1 + listed_lines(markers.size(), k_max_listed_markers, k_marker_columns)) + k_margin;

  Canvas canvas(k_sheet_width, height, k_background);
  paint_header(canvas, input, scale);
  auto views = json::array();
  int top = k_header;
  for (std::size_t row = 0; row < k_views.size(); ++row) {
    const auto& view = k_views[row];
    const auto& window = windows[row];
    canvas.text(k_margin, top + 4, view.title, k_ink);
    top += k_row_label;
    const Projection projection{&view,
                                (window.low_across + window.high_across) * 0.5f,
                                (window.low_up + window.high_up) * 0.5f,
                                scale,
                                k_panel_width * 0.5f,
                                static_cast<float>(heights[row]) * 0.5f};
    const std::array<Layer, k_sides> layers{rasterise(models[0], projection, k_panel_width, heights[row]),
                                            rasterise(models[1], projection, k_panel_width, heights[row])};
    const float depth_step = k_edge_depth_pixels / scale;
    for (std::size_t column = 0; column < std::size_t{k_columns}; ++column) {
      const Panel panel{k_margin + static_cast<int>(column) * (k_panel_width + k_gap), top, k_panel_width,
                        heights[row]};
      canvas.clip(panel.x, panel.y, panel.width, panel.height);
      canvas.rect(panel.x, panel.y, panel.width, panel.height, k_panel);
      const auto origin = marker_pixel(panel, projection, Vec3{});
      canvas.line(origin[0], panel.y, origin[0], panel.y + panel.height - 1, k_origin);
      canvas.line(panel.x, origin[1], panel.x + panel.width - 1, origin[1], k_origin);
      if (column < k_sides) {
        paint_parts(canvas, panel, layers[column], depth_step);
      } else {
        paint_overlay(canvas, panel, layers[0], layers[1], depth_step);
      }
      paint_markers(canvas, panel, projection, markers, column);
      canvas.unclip();
    }
    top += heights[row] + k_gap;
    views.push_back({{"name", view.name}, {"right", view.across_axis}, {"up", view.up_axis}});
  }
  top = paint_parts_legend(canvas, top, parts);
  paint_marker_table(canvas, top, markers);

  auto listed = json::array();
  for (std::size_t i = 0; i < parts.size(); ++i) {
    listed.push_back(
        {{"name", parts[i].name}, {"color", hex(part_colour(i))}, {"base", parts[i].in[0]}, {"new", parts[i].in[1]}});
  }
  report["width"] = canvas.width();
  report["height"] = canvas.height();
  report["pixels_per_unit"] = scale;
  report["base_name"] = input.base_name;
  report["new_name"] = input.new_name;
  report["views"] = std::move(views);
  report["parts"] = std::move(listed);
  report["markers"] = markers_json(markers);
  report["bounds"] = {{"base", bounds_json(models[0])}, {"new", bounds_json(models[1])}};
  return canvas.png();
}

}  // namespace fo4::weapon::detail
