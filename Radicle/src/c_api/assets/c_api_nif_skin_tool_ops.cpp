#include "c_api_nif_studio.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/skin/segment_paint.hpp"
#include "fo4/nif/skin/skin.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace {

using namespace nif_studio;
namespace nif = fo4::nif;

std::string hex_text(std::span<const std::byte> bytes) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (const auto byte : bytes) {
    out.push_back(digits[std::to_integer<unsigned>(byte) >> 4]);
    out.push_back(digits[std::to_integer<unsigned>(byte) & 15U]);
  }
  return out;
}

int nibble(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

nif::RemapNewBone new_bone(const json& value) {
  nif::RemapNewBone bone;
  if (!value.is_string() || value.get_ref<const std::string&>().size() != 2 * bone.raw.size()) {
    throw std::invalid_argument("a new bone is 208 bytes (416 hex characters)");
  }
  const auto& text = value.get_ref<const std::string&>();
  for (std::size_t i = 0; i < bone.raw.size(); ++i) {
    const int high = nibble(text[2 * i]);
    const int low = nibble(text[2 * i + 1]);
    if (high < 0 || low < 0) throw std::invalid_argument("a new bone must be hex digits only");
    bone.raw[i] = static_cast<std::byte>(high * 16 + low);
  }
  return bone;
}

nif::RemapRecord remap_record(const json& item) {
  if (!item.is_object() || !item.contains("bones") || !item.contains("weights") || !item.at("bones").is_array() ||
      !item.at("weights").is_array() || item.at("bones").size() != 4 || item.at("weights").size() != 4) {
    throw std::invalid_argument("a remap record holds four bones and four weights");
  }
  nif::RemapRecord record;
  for (std::size_t slot = 0; slot < 4; ++slot) {
    const auto bone = whole_value(item.at("bones")[slot], "record bone");
    const auto& weight = item.at("weights")[slot];
    if (bone > 255) throw std::invalid_argument("record bone must be 0 to 255");
    if (!weight.is_number() || !(weight.get<double>() >= 0.0 && weight.get<double>() <= 1.0)) {
      throw std::invalid_argument("a remap weight must be from 0 to 1");
    }
    record.bone[slot] = static_cast<std::uint8_t>(bone);
    record.weight[slot] = weight.get<float>();
  }
  return record;
}

// Constraint: replaces only what the request names.
void apply_request(const json& request, nif::CustomizationRemap& remap) {
  if (const auto* records = field(request, "records")) {
    if (!records->is_array()) throw std::invalid_argument("records must be an array");
    remap.records.clear();
    for (const auto& item : *records) remap.records.push_back(remap_record(item));
  }
  if (const auto* bones = field(request, "new_bones")) {
    if (!bones->is_array()) throw std::invalid_argument("new_bones must be an array");
    remap.new_bones.clear();
    for (const auto& item : *bones) remap.new_bones.push_back(new_bone(item));
  }
}

std::vector<nif::RemapRecord> skin_records(const nif::NifFile& file, std::uint32_t block) {
  std::vector<nif::RemapRecord> records;
  for (const auto& vertex : nif::read_shape_weights(file, block)) records.push_back({vertex.weight, vertex.bone});
  return records;
}

json remap_counts(const nif::CustomizationRemap& remap) {
  return {{"records", remap.records.size()}, {"new_bones", remap.new_bones.size()}};
}

json remap_read(const nif::NifFile& file, const json& request, std::vector<std::byte>&) {
  const auto remap = nif::read_customization_remap(file, required_whole(request, "block"));
  auto records = json::array();
  for (const auto& record : remap.records) records.push_back({{"bones", record.bone}, {"weights", record.weight}});
  auto bones = json::array();
  for (const auto& bone : remap.new_bones) {
    bones.push_back({{"name", nif::remap_new_bone_name(bone)}, {"raw", hex_text(bone.raw)}});
  }
  return {{"remap_block", remap.remap_block}, {"new_bones_block", remap.new_bones_block},
          {"records", std::move(records)}, {"new_bones", std::move(bones)}};
}

json remap_validate(const nif::NifFile& file, const json& request, std::vector<std::byte>&) {
  const auto block = required_whole(request, "block");
  auto remap = nif::read_customization_remap(file, block);
  apply_request(request, remap);
  const auto shape = nif::read_shape(file, block);
  return {{"messages", nif::validate_customization_remap(remap, shape.bones.size(), shape.verts.size() / 3)}};
}

json remap_create(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  nif::CustomizationRemap remap;
  if (field(request, "records") == nullptr) remap.records = skin_records(file, block);
  apply_request(request, remap);
  bytes = nif::create_customization_remap(file, block, remap);
  return remap_counts(remap);
}

void require_skin_replaceable(const nif::CustomizationRemap& remap, std::size_t skin_bones, bool confirmed) {
  const bool past_skin = std::any_of(remap.records.begin(), remap.records.end(), [&](const nif::RemapRecord& record) {
    return std::any_of(record.bone.begin(), record.bone.end(), [&](std::uint8_t bone) { return bone >= skin_bones; });
  });
  if (!remap.new_bones.empty() || past_skin) throw std::invalid_argument("this remap uses new bones; edit records instead");
  if (!confirmed) {
    throw std::invalid_argument("from_skin replaces every remap record with the skin weights; send replace_records true to confirm");
  }
}

json remap_write(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  auto remap = nif::read_customization_remap(file, block);
  if (remap.remap_block < 0) throw std::invalid_argument("the shape owns no customization remap block to write");
  if (field(request, "records") == nullptr && flag_field(request, "from_skin")) {
    require_skin_replaceable(remap, nif::read_shape(file, block).bones.size(), flag_field(request, "replace_records"));
    remap.records = skin_records(file, block);
  }
  apply_request(request, remap);
  bytes = nif::write_customization_remap(file, block, remap);
  return remap_counts(remap);
}

std::string file_text(const json& request, std::string_view key) {
  const auto path = path_field(request, key);
  if (path.empty()) throw std::invalid_argument(std::string(key) + " is required");
  return fo4::io::read_text_file(path);
}

json osd_read(const nif::NifFile&, const json& request, std::vector<std::byte>&) {
  const auto text = file_text(request, "path");
  const auto osd = nif::parse_osd(std::as_bytes(std::span(text)));
  auto sets = json::array();
  for (const auto& set : osd.sets) sets.push_back({{"name", set.name}, {"offsets", set.offsets.size()}});
  return {{"version", osd.version}, {"sets", std::move(sets)}};
}

json osp_slider(const nif::OspSlider& slider) {
  auto data = json::array();
  for (const auto& entry : slider.data) {
    data.push_back({{"name", entry.name}, {"target", entry.target}, {"local", entry.local}, {"file", entry.file},
                    {"name_in_file", entry.name_in_file}, {"legacy_bsd", entry.legacy_bsd}});
  }
  return {{"name", slider.name}, {"invert", slider.invert}, {"hidden", slider.hidden}, {"zap", slider.zap}, {"uv", slider.uv},
          {"small", slider.small_value}, {"big", slider.big_value}, {"data", std::move(data)}};
}

json osp_read(const nif::NifFile&, const json& request, std::vector<std::byte>&) {
  const auto osp = nif::parse_osp(file_text(request, "path"));
  auto sets = json::array();
  for (const auto& set : osp.sets) {
    auto shapes = json::array();
    for (const auto& shape : set.shapes) shapes.push_back({{"name", shape.name}, {"target", shape.target}});
    auto sliders = json::array();
    for (const auto& slider : set.sliders) sliders.push_back(osp_slider(slider));
    sets.push_back({{"name", set.name}, {"shapes", std::move(shapes)}, {"sliders", std::move(sliders)}});
  }
  return {{"version", osp.version}, {"sets", std::move(sets)}};
}

// Constraint: the returned reference lives inside osd.
const nif::OsdDataSet& slider_diff(const json& request, const nif::OsdFile& osd, const std::string& shape_name) {
  const auto osp = nif::parse_osp(file_text(request, "osp_path"));
  const auto set_name = text_field(request, "set");
  const nif::OspSet* set = nullptr;
  if (!set_name.empty()) set = osp.find_set(set_name);
  else if (osp.sets.size() == 1) set = &osp.sets.front();
  if (set == nullptr) throw std::invalid_argument("name one set the .osp holds");
  const auto slider_name = text_field(request, "slider");
  const auto* slider = set->find_slider(slider_name);
  if (slider == nullptr) throw std::invalid_argument("the set has no slider named " + slider_name);
  if (slider->invert || slider->zap || slider->uv) {
    throw std::invalid_argument("slider " + slider_name + " is flagged invert, zap or uv; its weight scale is not confirmed");
  }
  const auto* diff = nif::find_osd_diff(osd, text_field(request, "osd_path"), *set, slider_name, shape_name);
  if (diff == nullptr) throw std::invalid_argument("slider " + slider_name + " has no data for shape " + shape_name + " in this .osd");
  return *diff;
}

// Constraint: no bytes are returned when no vertex moves.
json osd_apply(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  const auto weight = number_field(request, "weight");
  if (!weight || *weight < 0.0f || *weight > 1.0f) throw std::invalid_argument("weight must be from 0 to 1");
  const auto text = file_text(request, "osd_path");
  const auto osd = nif::parse_osd(std::as_bytes(std::span(text)));
  if ((field(request, "data_set") == nullptr) == (field(request, "slider") == nullptr)) {
    throw std::invalid_argument("send either data_set, or osp_path with slider");
  }
  const auto data_set = text_field(request, "data_set");
  const nif::OsdDataSet* diff = nullptr;
  if (field(request, "data_set") != nullptr) diff = osd.find(data_set);
  else diff = &slider_diff(request, osd, nif::read_shape(file, block).name);
  if (diff == nullptr) throw std::invalid_argument("the .osd holds no data set named " + data_set);
  std::size_t moved = 0;
  auto out = nif::apply_osd_to_shape(file, block, *diff, *weight, &moved);
  if (moved != 0) bytes = std::move(out);
  return {{"moved", moved}, {"offsets", diff->offsets.size()}, {"data_set", diff->name}};
}

constexpr std::size_t k_max_stroke_points = 1024;

nif::Point point_value(const json* value, const char* key) {
  const auto refuse = [key] { return std::invalid_argument(std::string(key) + " must be three numbers"); };
  if (value == nullptr || !value->is_array() || value->size() != 3) throw refuse();
  nif::Point point{};
  for (std::size_t k = 0; k < 3; ++k) {
    if (!(*value)[k].is_number()) throw refuse();
    point[k] = (*value)[k].get<float>();
  }
  return point;
}

std::vector<nif::Point> stroke_points(const json& request) {
  const auto* value = field(request, "centers");
  if (value == nullptr || !value->is_array() || value->empty() || value->size() > k_max_stroke_points) {
    throw std::invalid_argument("centers must list 1 to " + std::to_string(k_max_stroke_points) + " points");
  }
  std::vector<nif::Point> points;
  points.reserve(value->size());
  for (const auto& entry : *value) points.push_back(point_value(&entry, "centers"));
  return points;
}

float required_number(const json& request, const char* key) {
  const auto value = number_field(request, key);
  if (!value) throw std::invalid_argument(std::string(key) + " is required");
  return *value;
}

template <typename Enum, std::size_t Count>
Enum named_field(const json& request, const char* key, const std::array<std::string_view, Count>& names) {
  const auto text = text_field(request, key);
  const auto found = std::find(names.begin(), names.end(), text);
  if (found == names.end()) throw std::invalid_argument(std::string(key) + " is not a known name");
  return static_cast<Enum>(found - names.begin());
}

// Invariant: the order of each list follows the enum it names.
constexpr std::array<std::string_view, 7> k_brush_modes{"add", "subtract", "replace", "smooth", "blur", "gradient", "flood"};
constexpr std::array<std::string_view, 3> k_brush_falloffs{"smoothstep", "linear", "constant"};

// Constraint: no bytes are returned when no vertex changes.
json skin_paint(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  nif::WeightBrush brush;
  brush.mode = named_field<nif::BrushMode>(request, "mode", k_brush_modes);
  brush.falloff = named_field<nif::BrushFalloff>(request, "falloff", k_brush_falloffs);
  brush.radius = required_number(request, "radius");
  brush.strength = required_number(request, "strength");
  if (brush.mode != nif::BrushMode::smooth && brush.mode != nif::BrushMode::blur) {
    brush.bone = required_whole(request, "bone");
  }
  if (const auto target = number_field(request, "target")) brush.target = *target;
  if (brush.mode == nif::BrushMode::gradient) {
    brush.end = point_value(field(request, "end"), "end");
    brush.start = required_number(request, "start");
  }
  std::vector<std::uint8_t> locked;
  for (const auto bone : whole_list(request, "locked")) {
    if (bone > 255) throw std::invalid_argument("a locked bone must be from 0 to 255");
    locked.push_back(static_cast<std::uint8_t>(bone));
  }
  nif::WeightBrushReport report;
  auto out = nif::paint_shape_weights(file, block, brush, stroke_points(request), locked,
                                      whole_list(request, "masked"), &report);
  if (report.changed != 0) bytes = std::move(out);
  return {{"in_reach", report.in_reach}, {"changed", report.changed}, {"skipped", report.skipped},
          {"max_weight_change", report.max_weight_change}};
}

// Constraint: no bytes are returned when no triangle changes segment.
json segment_paint(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  nif::SegmentPaint paint;
  paint.radius = required_number(request, "radius");
  paint.segment = required_whole(request, "segment");
  paint.sub_segment = whole_field(request, "sub_segment");
  nif::SegmentPaintReport report;
  auto out = nif::paint_shape_segments(file, block, paint, stroke_points(request), &report);
  if (report.changed != 0) bytes = std::move(out);
  return {{"in_reach", report.in_reach}, {"changed", report.changed}};
}

using SkinToolOp = json (*)(const nif::NifFile&, const json&, std::vector<std::byte>&);

constexpr std::array<std::pair<std::string_view, SkinToolOp>, 9> k_skin_tool_ops{{
    {"remap_read", remap_read},
    {"remap_validate", remap_validate},
    {"remap_create", remap_create},
    {"remap_write", remap_write},
    {"osp_read", osp_read},
    {"osd_read", osd_read},
    {"osd_apply", osd_apply},
    {"skin_paint", skin_paint},
    {"segment_paint", segment_paint},
}};

}  // namespace

namespace nif_studio {

bool run_skin_tool_op(std::string_view op, const fo4::nif::NifFile& file, const json& request, std::vector<std::byte>& bytes,
                      json& out) {
  for (const auto& [name, run] : k_skin_tool_ops) {
    if (name != op) continue;
    out = run(file, request, bytes);
    return true;
  }
  return false;
}

}  // namespace nif_studio
