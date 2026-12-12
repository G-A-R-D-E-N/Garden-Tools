#include "fo4/nif/shape/slider_studio.hpp"

#include "fo4/avm2/xml.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shape/shape_ops.hpp"
#include "mesh_tools.hpp"
#include "shape_ops_internal.hpp"
#include "../write/write_model.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fo4::nif {
namespace {

using fo4::avm2::XmlNode;

constexpr float k_tri_match_tolerance = 1e-3f;
constexpr std::size_t k_osd_vertex_limit = std::size_t{1} << 16;
constexpr std::size_t k_triangle_bytes = 6;
constexpr std::size_t k_corners = 3;
constexpr std::string_view k_plain_type = "BSTriShape";
constexpr float k_percent = 100.0f;
constexpr float k_preset_rounding = 1000.0f;

enum class Kind : std::uint8_t { morph, uv, zap };

struct Resolved {
  const OspSlider* osp{nullptr};
  const TriMorph* morph{nullptr};
};

struct Planned {
  std::string name;
  Resolved slider;
  float weight{0.0f};
  OsdDataSet morph_diff;
};

std::vector<std::uint32_t> shape_blocks(const NifFile& nif) {
  std::vector<std::uint32_t> blocks;
  for (std::size_t i = 0; i < nif.blocks().size(); ++i) {
    if (is_shape_block_type(nif.blocks()[i].type)) blocks.push_back(static_cast<std::uint32_t>(i));
  }
  return blocks;
}

Kind kind_of(const OspSlider* slider) {
  if (slider == nullptr) return Kind::morph;
  if (slider->zap) return Kind::zap;
  if (slider->uv) return Kind::uv;
  return Kind::morph;
}

std::string kind_name(Kind kind) {
  if (kind == Kind::zap) return "zap";
  if (kind == Kind::uv) return "uv";
  return "morph";
}

bool tri_matches(const TriFile& tri, const Shape& shape) {
  if (shape.verts.size() != tri.positions.size()) return false;
  for (std::size_t i = 0; i < shape.verts.size(); ++i) {
    if (!(std::fabs(shape.verts[i] - tri.positions[i]) <= k_tri_match_tolerance)) return false;
  }
  return true;
}

OsdDataSet tri_diff(const TriMorph& morph) {
  const auto deltas = tri_morph_deltas(morph);
  if (deltas.size() / 3 > k_osd_vertex_limit) throw std::invalid_argument("the tri morph has more vertices than a slider diff holds");
  OsdDataSet diff;
  diff.name = morph.name;
  for (std::size_t v = 0; v < deltas.size() / 3; ++v) {
    const std::array<float, 3> delta{deltas[3 * v], deltas[3 * v + 1], deltas[3 * v + 2]};
    if (delta[0] == 0.0f && delta[1] == 0.0f && delta[2] == 0.0f) continue;
    diff.offsets.push_back({static_cast<std::uint16_t>(v), delta});
  }
  return diff;
}

bool has_osd(const SliderSources& sources) {
  if (sources.osd != nullptr) return true;
  return std::any_of(sources.more_osd.begin(), sources.more_osd.end(), [](const NamedOsd& osd) { return osd.file != nullptr; });
}

const OsdDataSet* osp_diff(const SliderSources& sources, const OspSlider& slider, std::string_view shape_name) {
  if (sources.osp == nullptr) return nullptr;
  if (sources.osd != nullptr) {
    if (const auto* diff = find_osd_diff(*sources.osd, sources.osd_name, *sources.osp, slider.name, shape_name)) return diff;
  }
  for (const auto& more : sources.more_osd) {
    if (more.file == nullptr) continue;
    if (const auto* diff = find_osd_diff(*more.file, more.name, *sources.osp, slider.name, shape_name)) return diff;
  }
  return nullptr;
}

Resolved resolve(const SliderSources& sources, const std::string& name) {
  if (sources.osp != nullptr) {
    if (const auto* slider = sources.osp->find_slider(name)) return {slider, nullptr};
  }
  if (sources.tri != nullptr) {
    if (const auto* morph = sources.tri->find(name)) return {nullptr, morph};
  }
  throw std::invalid_argument("unknown slider " + name);
}

const OsdDataSet* diff_for(const SliderSources& sources, const Planned& entry, const Shape& shape) {
  if (entry.slider.osp != nullptr) return osp_diff(sources, *entry.slider.osp, shape.name);
  return tri_matches(*sources.tri, shape) ? &entry.morph_diff : nullptr;
}

std::vector<float> moved_uvs(const Shape& shape, const OsdDataSet& diff, float weight) {
  if (shape.uvs.empty()) throw std::invalid_argument("shape " + shape.name + " has no UVs for a uv slider");
  auto uvs = shape.uvs;
  const std::size_t vertices = uvs.size() / 2;
  for (const auto& offset : diff.offsets) {
    if (offset.vertex >= vertices) {
      throw std::invalid_argument("uv slider data names vertex " + std::to_string(offset.vertex) + " past the " +
                                  std::to_string(vertices) + " UVs of shape " + shape.name);
    }
    for (std::size_t axis = 0; axis < 2; ++axis) {
      auto& value = uvs[std::size_t{offset.vertex} * 2 + axis];
      value += offset.delta[axis] * weight;
      if (!std::isfinite(value)) throw std::invalid_argument("a weighted UV of shape " + shape.name + " is not finite");
    }
  }
  return uvs;
}

void bounds_of(const std::vector<float>& verts, std::array<float, 3>& low, std::array<float, 3>& high) {
  const auto inf = std::numeric_limits<float>::infinity();
  low = {inf, inf, inf};
  high = {-inf, -inf, -inf};
  for (std::size_t v = 0; v + 2 < verts.size(); v += 3) {
    for (std::size_t k = 0; k < 3; ++k) {
      low[k] = std::min(low[k], verts[v + k]);
      high[k] = std::max(high[k], verts[v + k]);
    }
  }
  if (verts.empty()) low = high = {0.0f, 0.0f, 0.0f};
}

ShapeChange measure(const NifFile& before, const NifFile& after, std::uint32_t block) {
  const auto a = read_shape(before, block);
  const auto b = read_shape(after, block);
  ShapeChange change;
  change.block = block;
  change.name = a.name;
  if (a.verts.size() != b.verts.size()) throw std::runtime_error("a slider write changed the vertex count");
  bounds_of(a.verts, change.before_min, change.before_max);
  bounds_of(b.verts, change.after_min, change.after_max);
  change.vertices_after = b.verts.size() / 3;
  for (std::size_t v = 0; v + 2 < a.verts.size(); v += 3) {
    float square = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) square += (b.verts[v + k] - a.verts[v + k]) * (b.verts[v + k] - a.verts[v + k]);
    if (square > 0.0f) ++change.moved;
    change.max_move = std::max(change.max_move, std::sqrt(square));
  }
  if (a.uvs.size() == b.uvs.size()) {
    for (std::size_t v = 0; v + 1 < a.uvs.size(); v += 2) {
      if (a.uvs[v] != b.uvs[v] || a.uvs[v + 1] != b.uvs[v + 1]) ++change.uv_moved;
    }
  }
  return change;
}

std::vector<ShapeChange> measure_all(const NifFile& before, const NifFile& after, const std::vector<std::uint32_t>& blocks) {
  std::vector<ShapeChange> changes;
  for (const auto block : blocks) {
    auto change = measure(before, after, block);
    if (change.moved != 0 || change.uv_moved != 0) changes.push_back(std::move(change));
  }
  return changes;
}

std::size_t collapse_zapped_faces(write_detail::Model& model, std::uint32_t block, const shape_detail::Layout& layout,
                                  const std::vector<bool>& zapped) {
  auto& bytes = model.blocks[block];
  std::size_t collapsed = 0;
  for (std::size_t t = 0; t < layout.triangle_count; ++t) {
    const auto at = layout.triangles_at + t * k_triangle_bytes;
    if (at > bytes.size() || k_triangle_bytes > bytes.size() - at) throw std::runtime_error("a triangle runs past the end of its block");
    std::array<std::uint16_t, k_corners> corner{};
    bool hit = false;
    for (std::size_t k = 0; k < k_corners; ++k) {
      corner[k] = write_detail::read_int<std::uint16_t>(bytes, at + 2 * k);
      hit = hit || (corner[k] < zapped.size() && zapped[corner[k]]);
    }
    if (!hit || (corner[0] == corner[1] && corner[1] == corner[2])) continue;
    ++collapsed;
    for (std::size_t k = 0; k < k_corners; ++k) write_detail::write_int<std::uint16_t>(bytes, at + 2 * k, corner[0]);
  }
  return collapsed;
}

std::vector<std::byte> zap_shape(const NifFile& nif, std::uint32_t block, const std::vector<bool>& zapped,
                                 std::size_t* removed_triangles) {
  const auto layout = shape_detail::read_layout(nif, block);
  auto model = write_detail::load_model(nif);
  *removed_triangles = collapse_zapped_faces(model, block, layout, zapped);
  if (*removed_triangles == 0) return nif.bytes();
  const bool compact = write_detail::block_type(model, block) == k_plain_type && *removed_triangles < layout.triangle_count;
  if (!compact) return write_detail::serialize(model);
  auto faces_only = layout;
  faces_only.full = false;
  if (const auto reason = mesh_detail::apply_mesh_op(model, block, ShapeOp::remove_degenerate_triangles, faces_only, 0.5f, nullptr)) {
    throw std::runtime_error("the zapped faces could not be dropped: " + *reason);
  }
  ShapeOpRequest request;
  request.op = ShapeOp::remove_unused_vertices;
  request.blocks = {block};
  return apply_shape_op(read_nif(write_detail::serialize(model)), request, nullptr);
}

std::vector<Planned> plan_weights(const SliderSources& sources, std::span<const SliderWeight> weights) {
  std::vector<Planned> planned;
  for (const auto& entry : weights) {
    if (!std::isfinite(entry.weight) || entry.weight < 0.0f || entry.weight > 1.0f) {
      throw std::invalid_argument("the weight of slider " + entry.name + " must be from 0 to 1");
    }
    Planned plan;
    plan.name = entry.name;
    plan.slider = resolve(sources, entry.name);
    plan.weight = plan.slider.osp != nullptr && plan.slider.osp->invert ? 1.0f - entry.weight : entry.weight;
    if (plan.slider.morph != nullptr) plan.morph_diff = tri_diff(*plan.slider.morph);
    planned.push_back(std::move(plan));
  }
  return planned;
}

void require_touched(std::size_t touched, const std::string& name) {
  if (touched == 0) throw std::invalid_argument("slider " + name + " moves no shape of this NIF");
}

NifFile apply_morphs(const NifFile& nif, NifFile current, const SliderSources& sources, const std::vector<Planned>& planned,
                     const std::vector<std::uint32_t>& blocks) {
  for (const auto& entry : planned) {
    if (kind_of(entry.slider.osp) != Kind::morph || entry.weight == 0.0f) continue;
    std::size_t touched = 0;
    for (const auto block : blocks) {
      const auto* diff = diff_for(sources, entry, read_shape(nif, block));
      if (diff == nullptr) continue;
      std::size_t moved = 0;
      auto bytes = apply_osd_to_shape(current, block, *diff, entry.weight, &moved);
      ++touched;
      if (moved != 0) current = read_nif(bytes);
    }
    require_touched(touched, entry.name);
  }
  return current;
}

NifFile apply_uv_sliders(const NifFile& nif, NifFile current, const SliderSources& sources,
                         const std::vector<Planned>& planned, const std::vector<std::uint32_t>& blocks) {
  for (const auto& entry : planned) {
    if (kind_of(entry.slider.osp) != Kind::uv || entry.weight == 0.0f) continue;
    std::size_t touched = 0;
    for (const auto block : blocks) {
      const auto* diff = diff_for(sources, entry, read_shape(nif, block));
      if (diff == nullptr) continue;
      ++touched;
      const Edit edit{block, "uvs", moved_uvs(read_shape(current, block), *diff, entry.weight)};
      current = read_nif(apply_edits(current, std::span<const Edit>(&edit, 1)));
    }
    require_touched(touched, entry.name);
  }
  return current;
}

std::vector<std::vector<bool>> zapped_vertices(const NifFile& nif, const SliderSources& sources,
                                               const std::vector<Planned>& planned, const std::vector<std::uint32_t>& blocks) {
  std::vector<std::vector<bool>> zapped(blocks.size());
  for (const auto& entry : planned) {
    if (kind_of(entry.slider.osp) != Kind::zap || entry.weight <= 0.5f) continue;
    std::size_t touched = 0;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
      const auto shape = read_shape(nif, blocks[i]);
      const auto* diff = diff_for(sources, entry, shape);
      if (diff == nullptr) continue;
      ++touched;
      zapped[i].resize(shape.verts.size() / 3, false);
      for (const auto& offset : diff->offsets) {
        if (offset.vertex < zapped[i].size()) zapped[i][offset.vertex] = true;
      }
    }
    require_touched(touched, entry.name);
  }
  return zapped;
}

NifFile apply_zaps(const NifFile& nif, NifFile current, const SliderSources& sources, const std::vector<Planned>& planned,
                   const std::vector<std::uint32_t>& blocks, std::vector<ShapeChange>& changes) {
  const auto zapped = zapped_vertices(nif, sources, planned, blocks);
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    const auto count = static_cast<std::size_t>(std::count(zapped[i].begin(), zapped[i].end(), true));
    if (count == 0) continue;
    std::size_t removed = 0;
    current = read_nif(zap_shape(current, blocks[i], zapped[i], &removed));
    auto found = std::find_if(changes.begin(), changes.end(), [&](const ShapeChange& c) { return c.block == blocks[i]; });
    if (found == changes.end()) {
      ShapeChange change;
      change.block = blocks[i];
      change.name = read_shape(nif, blocks[i]).name;
      bounds_of(read_shape(nif, blocks[i]).verts, change.before_min, change.before_max);
      changes.push_back(std::move(change));
      found = changes.end() - 1;
    }
    const auto after = read_shape(current, blocks[i]);
    found->zapped_vertices = count;
    found->removed_triangles = removed;
    found->vertices_after = after.verts.size() / 3;
    bounds_of(after.verts, found->after_min, found->after_max);
  }
  std::sort(changes.begin(), changes.end(), [](const ShapeChange& a, const ShapeChange& b) { return a.block < b.block; });
  return current;
}

[[noreturn]] void preset_fail(const std::string& message) { throw parse_error(0, "slider presets: " + message); }

const std::string* attribute(const XmlNode& node, std::string_view name) {
  for (const auto& attr : node.attributes) {
    if (attr->name == name) return &attr->text;
  }
  return nullptr;
}

float percent_value(const XmlNode& node) {
  const auto* value = attribute(node, "value");
  if (value == nullptr || value->empty()) preset_fail("SetSlider needs a value");
  errno = 0;
  char* end = nullptr;
  const double parsed = std::strtod(value->c_str(), &end);
  if (end != value->c_str() + value->size() || errno != 0 || !std::isfinite(parsed) ||
      std::fabs(parsed) > static_cast<double>(std::numeric_limits<float>::max())) {
    preset_fail("SetSlider value " + *value + " is not a finite number");
  }
  return static_cast<float>(parsed);
}

SliderPreset read_preset(const XmlNode& node) {
  SliderPreset preset;
  const auto* name = attribute(node, "name");
  if (name == nullptr || name->empty()) preset_fail("a Preset has no name");
  preset.name = *name;
  if (const auto* set = attribute(node, "set")) preset.set = *set;
  for (const auto& child : node.children) {
    if (child->kind != XmlNode::Kind::Element) continue;
    if (child->name == "Group") {
      if (const auto* group = attribute(*child, "name"); group != nullptr && !group->empty()) preset.groups.push_back(*group);
      continue;
    }
    if (child->name != "SetSlider") continue;
    const auto* slider = attribute(*child, "name");
    if (slider == nullptr || slider->empty()) preset_fail("preset " + preset.name + " has a SetSlider with no name");
    const auto* size = attribute(*child, "size");
    const bool small = size != nullptr && *size == "small";
    if (size != nullptr && !small && *size != "big") preset_fail("SetSlider size must be big or small, not " + *size);
    auto found = std::find_if(preset.values.begin(), preset.values.end(), [&](const PresetValue& v) { return v.name == *slider; });
    if (found == preset.values.end()) {
      preset.values.push_back({*slider, std::nullopt, std::nullopt});
      found = preset.values.end() - 1;
    }
    (small ? found->small_value : found->big_value) = percent_value(*child);
  }
  return preset;
}

std::string escaped(std::string_view text) {
  std::string out;
  for (const char ch : text) {
    switch (ch) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&apos;"; break;
      default: out += ch; break;
    }
  }
  return out;
}

std::string number_text(float value) {
  std::array<char, 32> buffer{};
  const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  if (error != std::errc{}) throw std::runtime_error("a preset value does not print");
  return std::string(buffer.data(), end);
}

void put_slider(std::string& out, const std::string& name, const char* size, float value) {
  out += "        <SetSlider name=\"" + escaped(name) + "\" size=\"" + size + "\" value=\"" + number_text(value) + "\"/>\n";
}

std::string relative_path(std::string_view text, const std::string& what) {
  if (text.empty()) throw std::invalid_argument(what + " is empty");
  if (text.front() == '/' || text.front() == '\\' || text.find(':') != std::string_view::npos) {
    throw std::invalid_argument(what + " " + std::string(text) + " is not a relative path");
  }
  std::string out;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto stop = std::min(text.find_first_of("/\\", start), text.size());
    const auto part = text.substr(start, stop - start);
    if (part == "..") throw std::invalid_argument(what + " " + std::string(text) + " climbs out of its folder");
    if (!part.empty() && part != ".") {
      if (!out.empty()) out += '/';
      out += part;
    }
    start = stop + 1;
  }
  if (out.empty()) throw std::invalid_argument(what + " " + std::string(text) + " names no file");
  return out;
}

std::string joined(const std::string& folder, const std::string& file) { return folder.empty() ? file : folder + "/" + file; }

std::string lowered(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

const OspShape* shape_for_target(const OspSet& set, std::string_view target) {
  for (const auto& shape : set.shapes) {
    if (shape.target == target) return &shape;
  }
  return nullptr;
}

}

std::vector<SliderInfo> list_sliders(const NifFile& nif, const SliderSources& sources) {
  const auto shapes = read_shapes(nif);
  std::vector<SliderInfo> out;
  if (sources.osp != nullptr) {
    for (const auto& slider : sources.osp->sliders) {
      SliderInfo info;
      info.name = slider.name;
      info.source = "osp";
      info.small_value = slider.small_value;
      info.big_value = slider.big_value;
      info.kind = kind_name(kind_of(&slider));
      info.invert = slider.invert;
      info.hidden = slider.hidden;
      for (const auto& shape : shapes) {
        if (kind_of(&slider) == Kind::uv && shape.uvs.empty()) continue;
        if (osp_diff(sources, slider, shape.name) != nullptr) info.shapes.push_back(shape.name);
      }
      if (!has_osd(sources)) {
        info.refusal = "no .osd data is chosen";
      } else if (info.shapes.empty()) {
        info.refusal = kind_of(&slider) == Kind::uv ? "no shape of this NIF with UVs has data for it in the chosen .osd"
                                                    : "no shape of this NIF has data for it in the chosen .osd";
      }
      out.push_back(std::move(info));
    }
  }
  if (sources.tri != nullptr) {
    for (const auto& morph : sources.tri->morphs) {
      if (sources.osp != nullptr && sources.osp->find_slider(morph.name) != nullptr) continue;
      SliderInfo info;
      info.name = morph.name;
      info.source = "tri";
      for (const auto& shape : shapes) {
        if (tri_matches(*sources.tri, shape)) info.shapes.push_back(shape.name);
      }
      if (info.shapes.empty()) info.refusal = "no shape of this NIF has the vertices of the .tri";
      out.push_back(std::move(info));
    }
  }
  return out;
}

SliderResult apply_sliders(const NifFile& nif, const SliderSources& sources, std::span<const SliderWeight> weights) {
  const auto blocks = shape_blocks(nif);
  const auto planned = plan_weights(sources, weights);
  auto current = apply_morphs(nif, read_nif(nif.bytes()), sources, planned, blocks);
  current = apply_uv_sliders(nif, std::move(current), sources, planned, blocks);
  auto changes = measure_all(nif, current, blocks);
  current = apply_zaps(nif, std::move(current), sources, planned, blocks, changes);
  return {current.bytes(), std::move(changes)};
}

SliderResult conform_outfit(std::span<const std::byte> reference_nif, std::uint32_t reference_block,
                            std::span<const std::byte> outfit_nif, std::span<const std::uint32_t> blocks,
                            const ConformOptions& options) {
  const auto reference = read_nif(reference_nif);
  const auto original = read_nif(outfit_nif);
  if (reference_block >= reference.blocks().size() || !is_shape_block_type(reference.blocks()[reference_block].type)) {
    throw std::invalid_argument("reference block " + std::to_string(reference_block) + " is not a tri-shape");
  }
  auto targets = std::vector<std::uint32_t>(blocks.begin(), blocks.end());
  if (targets.empty()) targets = shape_blocks(original);
  for (const auto block : targets) {
    if (block >= original.blocks().size() || !is_shape_block_type(original.blocks()[block].type)) {
      throw std::invalid_argument("block " + std::to_string(block) + " is not a tri-shape");
    }
  }
  auto current = read_nif(outfit_nif);
  for (const auto block : targets) {
    try {
      current = read_nif(conform_shape_to_surface(reference_nif, reference_block, current.bytes(), block, options));
    } catch (const std::exception& error) {
      throw std::invalid_argument("shape " + read_shape(original, block).name + ": " + error.what());
    }
  }
  return {current.bytes(), measure_all(original, current, targets)};
}

std::vector<SliderPreset> parse_slider_presets(std::string_view xml) {
  constexpr std::string_view bom = "\xEF\xBB\xBF";
  if (xml.substr(0, bom.size()) == bom) xml.remove_prefix(bom.size());
  std::vector<std::shared_ptr<XmlNode>> roots;
  std::string message;
  if (!fo4::avm2::parse_xml(xml, false, roots, message)) preset_fail(message);
  if (roots.size() != 1 || roots[0]->kind != XmlNode::Kind::Element) preset_fail("no root element");
  if (roots[0]->name != "SliderPresets") preset_fail("the root element is " + roots[0]->name + ", not SliderPresets");
  std::vector<SliderPreset> presets;
  for (const auto& child : roots[0]->children) {
    if (child->kind == XmlNode::Kind::Element && child->name == "Preset") put_slider_preset(presets, read_preset(*child));
  }
  return presets;
}

std::vector<SliderCategory> parse_slider_categories(std::string_view xml) {
  constexpr std::string_view bom = "\xEF\xBB\xBF";
  if (xml.substr(0, bom.size()) == bom) xml.remove_prefix(bom.size());
  const auto fail = [](const std::string& message) { throw parse_error(0, "slider categories: " + message); };
  std::vector<std::shared_ptr<XmlNode>> roots;
  std::string message;
  if (!fo4::avm2::parse_xml(xml, false, roots, message)) fail(message);
  if (roots.size() != 1 || roots[0]->kind != XmlNode::Kind::Element) fail("no root element");
  if (roots[0]->name != "SliderCategories") fail("the root element is " + roots[0]->name + ", not SliderCategories");
  std::vector<SliderCategory> categories;
  for (const auto& child : roots[0]->children) {
    if (child->kind != XmlNode::Kind::Element || child->name != "Category") continue;
    const auto* name = attribute(*child, "name");
    if (name == nullptr || name->empty()) fail("a Category has no name");
    SliderCategory category;
    category.name = *name;
    if (const auto* hidden = attribute(*child, "defaultHidden")) category.hidden = *hidden == "true" || *hidden == "1";
    for (const auto& slider : child->children) {
      if (slider->kind != XmlNode::Kind::Element || slider->name != "Slider") continue;
      const auto* slider_name = attribute(*slider, "name");
      if (slider_name == nullptr || slider_name->empty()) continue;
      const auto* display = attribute(*slider, "displayname");
      category.sliders.push_back({*slider_name, display == nullptr ? std::string{} : *display});
    }
    merge_slider_categories(categories, {std::move(category)});
  }
  return categories;
}

void merge_slider_categories(std::vector<SliderCategory>& into, std::vector<SliderCategory> more) {
  for (auto& category : more) {
    auto found = std::find_if(into.begin(), into.end(), [&](const SliderCategory& c) { return c.name == category.name; });
    if (found == into.end()) {
      into.push_back(std::move(category));
      continue;
    }
    for (auto& slider : category.sliders) {
      auto known = std::find_if(found->sliders.begin(), found->sliders.end(),
                                [&](const CategorySlider& s) { return s.name == slider.name; });
      if (known == found->sliders.end()) {
        found->sliders.push_back(std::move(slider));
      } else if (known->display_name.empty()) {
        known->display_name = std::move(slider.display_name);
      }
    }
  }
}

std::string write_slider_presets(std::span<const SliderPreset> presets) {
  std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<SliderPresets>\n";
  for (const auto& preset : presets) {
    out += "    <Preset name=\"" + escaped(preset.name) + "\" set=\"" + escaped(preset.set) + "\">\n";
    for (const auto& group : preset.groups) out += "        <Group name=\"" + escaped(group) + "\"/>\n";
    for (const auto& value : preset.values) {
      if (value.small_value) put_slider(out, value.name, "small", *value.small_value);
      if (value.big_value) put_slider(out, value.name, "big", *value.big_value);
    }
    out += "    </Preset>\n";
  }
  out += "</SliderPresets>\n";
  return out;
}

void put_slider_preset(std::vector<SliderPreset>& presets, SliderPreset preset) {
  for (auto& existing : presets) {
    if (existing.name == preset.name) {
      existing = std::move(preset);
      return;
    }
  }
  presets.push_back(std::move(preset));
}

SliderPreset preset_from_weights(std::string name, std::string set, std::span<const SliderWeight> weights,
                                 PresetSize size) {
  if (name.empty()) throw std::invalid_argument("a preset needs a name");
  SliderPreset preset;
  preset.name = std::move(name);
  preset.set = std::move(set);
  for (const auto& entry : weights) {
    if (!std::isfinite(entry.weight) || entry.weight < 0.0f || entry.weight > 1.0f) {
      throw std::invalid_argument("the weight of slider " + entry.name + " must be from 0 to 1");
    }
    const float percent = std::round(entry.weight * k_percent * k_preset_rounding) / k_preset_rounding;
    PresetValue value{entry.name, std::nullopt, std::nullopt};
    (size == PresetSize::small ? value.small_value : value.big_value) = percent;
    preset.values.push_back(std::move(value));
  }
  return preset;
}

SliderPreset preset_from_sizes(std::string name, std::string set, std::span<const SliderWeight> small,
                               std::span<const SliderWeight> big) {
  auto preset = preset_from_weights(std::move(name), std::move(set), big, PresetSize::big);
  const auto smalls = preset_from_weights(preset.name, preset.set, small, PresetSize::small);
  for (const auto& value : smalls.values) {
    auto found = std::find_if(preset.values.begin(), preset.values.end(), [&](const PresetValue& v) { return v.name == value.name; });
    if (found == preset.values.end()) {
      preset.values.push_back(value);
    } else {
      found->small_value = value.small_value;
    }
  }
  return preset;
}

PresetWeights preset_weights(const NifFile& nif, const SliderSources& sources, const SliderPreset* preset,
                             PresetSize size) {
  PresetWeights out;
  const auto listed = list_sliders(nif, sources);
  const auto named = [&](const std::string& name) -> std::optional<float> {
    if (preset == nullptr) return std::nullopt;
    for (const auto& value : preset->values) {
      if (value.name != name) continue;
      const auto& first = size == PresetSize::small ? value.small_value : value.big_value;
      return first ? first : (size == PresetSize::small ? value.big_value : value.small_value);
    }
    return std::nullopt;
  };
  for (const auto& info : listed) {
    const auto chosen = named(info.name);
    if (!info.refusal.empty()) {
      if (chosen) out.skipped.push_back(info.name);
      continue;
    }
    const float percent = chosen ? *chosen : (size == PresetSize::small ? info.small_value : info.big_value);
    if (!(percent >= 0.0f && percent <= k_percent)) {
      throw std::invalid_argument(std::string(chosen ? "the preset value" : "the .osp default") + " of slider " +
                                  info.name + " is " + number_text(percent) + ", outside 0 to 100");
    }
    out.weights.push_back({info.name, percent / k_percent});
  }
  if (preset != nullptr) {
    for (const auto& value : preset->values) {
      const bool known = std::any_of(listed.begin(), listed.end(), [&](const SliderInfo& info) { return info.name == value.name; });
      if (!known) out.unknown.push_back(value.name);
    }
  }
  return out;
}

SetBuildPlan plan_set_build(const OspSet& set) {
  SetBuildPlan plan;
  plan.set = set.name;
  const auto folder = set.data_folder.empty() ? std::string{} : relative_path(set.data_folder, "the DataFolder of set " + set.name);
  plan.source_nif = joined(folder, relative_path(set.source_file, "the SourceFile of set " + set.name));
  auto file = set.output_file;
  if (file.size() < 4 || lowered(std::string_view(file).substr(file.size() - 4)) != ".nif") file += ".nif";
  const auto output = relative_path(file, "the OutputFile of set " + set.name);
  plan.output_nif = set.output_path.empty() ? output : joined(relative_path(set.output_path, "the OutputPath of set " + set.name), output);
  std::vector<std::string> names;
  for (const auto& slider : set.sliders) {
    for (const auto& data : slider.data) {
      if (data.legacy_bsd) continue;
      const auto* shape = shape_for_target(set, data.target);
      const auto& shape_folder = shape != nullptr && !shape->data_folder.empty() ? shape->data_folder : set.data_folder;
      const auto base = shape_folder.empty() ? std::string{} : relative_path(shape_folder, "a shape DataFolder of set " + set.name);
      const auto path = joined(base, relative_path(data.file, "slider data of " + slider.name));
      if (std::find(plan.osd_files.begin(), plan.osd_files.end(), path) != plan.osd_files.end()) continue;
      const auto name = lowered(path.substr(path.find_last_of('/') + 1));
      if (std::find(names.begin(), names.end(), name) != names.end()) {
        throw std::invalid_argument("set " + set.name + " reads two .osd files named " + name + " from different folders");
      }
      names.push_back(name);
      plan.osd_files.push_back(path);
    }
  }
  return plan;
}

}
