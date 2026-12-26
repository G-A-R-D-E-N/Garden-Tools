#include "fo4/nif/nif_write.hpp"
#include "fo4/core/error.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "fo4/cloth/cloth_profile.hpp"
#include "fo4/core/hash.hpp"
#include <nlohmann/json.hpp>

namespace fo4::nif {
namespace {

constexpr std::uint32_t k_no_bone = 0xFFFFFFFFU;
constexpr std::size_t k_sub_shift = 8;
constexpr const char* k_base_bone = "DISABLED";

std::uint32_t delta_id(std::size_t segment, std::size_t sub) {
  return static_cast<std::uint32_t>(segment << 16U) | static_cast<std::uint32_t>(sub << k_sub_shift);
}

bool has_sub_segments(const SegmentTable& table) {
  return std::any_of(table.segments.begin(), table.segments.end(),
                     [](const Segment& segment) { return !segment.sub_segments.empty(); });
}

void add_unique(std::vector<std::uint32_t>& ids, std::uint32_t id) {
  if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
}

void require_disjoint_segment_ranges(const SegmentTable& table) {
  std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
  ranges.reserve(table.segments.size());
  for (std::size_t i = 0; i < table.segments.size(); ++i) {
    const auto start = static_cast<std::uint64_t>(table.segment_starts[i]);
    ranges.emplace_back(start, start + 1 + table.segments[i].sub_segments.size());
  }
  std::sort(ranges.begin(), ranges.end());
  for (std::size_t i = 1; i < ranges.size(); ++i) {
    if (ranges[i].first < ranges[i - 1].second) {
      throw parse_error(0, "segment user-data ranges overlap; an .ssf id cannot name both segments");
    }
  }
}

}

SsfShape ssf_shape_from_segments(const SegmentTable& table, std::string_view shape_name,
                                 std::span<const std::string> strings, SsfDiagnostics* diagnostics) {
  SsfShape shape;
  shape.name = std::string(shape_name);
  shape.base_bone = k_base_bone;
  if (!has_sub_segments(table) || table.user_data.empty()) return shape;

  if (table.segments.size() > std::numeric_limits<std::uint16_t>::max()) {
    throw parse_error(0, "too many segments to encode in an .ssf id");
  }
  if (table.segment_starts.size() != table.segments.size() || table.user_data.size() != table.total_segments) {
    throw parse_error(0, "segment table layout is not understood: user data does not cover every total segment");
  }
  require_disjoint_segment_ranges(table);

  std::map<std::uint32_t, std::map<std::string, std::string>> names;
  for (const auto& text : strings) {
    std::string folded = text;
    for (char& c : folded) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    names[bone_id_hash(text)].try_emplace(std::move(folded), text);
  }

  std::vector<std::string> order;
  std::map<std::string, std::vector<std::uint32_t>> ids;
  SsfDiagnostics report;
  for (std::size_t i = 0; i < table.segments.size(); ++i) {
    const auto& subs = table.segments[i].sub_segments;
    if (subs.size() > k_max_ssf_sub_segments) {
      throw parse_error(0, "too many sub-segments to encode in an .ssf id");
    }
    for (std::size_t k = 0; k < subs.size(); ++k) {
      const auto slot = static_cast<std::size_t>(table.segment_starts[i]) + 1 + k;
      if (slot >= table.user_data.size()) {
        throw parse_error(0, "sub-segment is past the end of the user data");
      }
      const auto& user = table.user_data[slot];
      if (user.bone_id == k_no_bone) continue;
      if (user.cut_offsets.empty()) {
        add_unique(report.unresolved_ids, user.bone_id);
        continue;
      }
      const auto found = names.find(user.bone_id);
      if (found == names.end()) {
        add_unique(report.unresolved_ids, user.bone_id);
        continue;
      }
      if (found->second.size() > 1) {
        add_unique(report.ambiguous_ids, user.bone_id);
        continue;
      }
      const std::string& name = found->second.begin()->second;
      if (!ids.contains(name)) order.push_back(name);
      auto& list = ids[name];
      const auto id = delta_id(i, k);
      if (std::find(list.begin(), list.end(), id) == list.end()) list.push_back(id);
    }
  }
  const bool incomplete = !report.unresolved_ids.empty() || !report.ambiguous_ids.empty();
  if (incomplete && diagnostics == nullptr) {
    throw parse_error(0, "segment table has unsupported, unresolved, or ambiguous bone IDs; pass SsfDiagnostics to accept an incomplete sidecar");
  }
  if (diagnostics != nullptr) *diagnostics = std::move(report);
  for (const auto& bone : order) {
    SsfBoneDelta delta;
    delta.bone_name = bone;
    delta.segment_ids = ids[bone];
    shape.deltas.push_back(std::move(delta));
  }
  return shape;
}

std::string generate_ssf(const SegmentTable& table, std::string_view shape_name,
                         std::span<const std::string> strings, SsfDiagnostics* diagnostics) {
  return write_ssf({ssf_shape_from_segments(table, shape_name, strings, diagnostics)});
}

bool ssf_lists_segments(const SsfShape& shape, const SegmentTable& table) {
  std::set<std::uint32_t> listed;
  for (const auto& delta : shape.deltas) {
    for (const auto id : delta.segment_ids) listed.insert(id >> 16U);
  }
  std::set<std::uint32_t> expected;
  for (std::size_t i = 0; i < table.segments.size(); ++i) {
    if (!table.segments[i].sub_segments.empty()) expected.insert(static_cast<std::uint32_t>(i));
  }
  return listed == expected;
}

}

namespace fo4::nif {
namespace {

using json = nlohmann::json;

json parse_document(std::string_view text) {
  const std::string owned{text};
  try {
    return json::parse(owned);
  } catch (const json::exception& error) {
    throw parse_error(0, error.what());
  }
}

const json& field(const json& object, const std::string& key) {
  if (!object.is_object() || !object.contains(key)) {
    throw parse_error(0, "missing " + key);
  }
  return object.at(key);
}

std::string string_field(const json& object, const std::string& key) {
  const json& value = field(object, key);
  if (!value.is_string()) {
    throw parse_error(0, key + " must be a string");
  }
  return value.get<std::string>();
}

std::uint32_t segment_id(const json& value) {
  if (!value.is_number_unsigned()) {
    throw parse_error(0, "segment id must be an unsigned integer");
  }
  const auto id = value.get<std::uint64_t>();
  if (id > std::numeric_limits<std::uint32_t>::max()) {
    throw parse_error(0, "segment id exceeds 32 bits");
  }
  return static_cast<std::uint32_t>(id);
}

float checked_scale(double value) {
  if (!(value > 0.0 && value <= static_cast<double>(std::numeric_limits<float>::max()))) {
    throw parse_error(0, "sclp scale must be a positive finite float");
  }
  const auto narrowed = static_cast<float>(value);
  if (narrowed == 0.0f) throw parse_error(0, "sclp scale must be a positive finite float");
  return narrowed;
}

}

std::uint32_t bone_id_hash(std::string_view name) {
  std::uint32_t crc = 0;
  for (unsigned char byte : name) {
    if (byte >= 'A' && byte <= 'Z') {
      byte = static_cast<unsigned char>(byte - 'A' + 'a');
    }
    crc = crc32_raw_step(crc, byte);
  }
  return crc;
}

std::vector<SsfShape> read_ssf(std::string_view text) {
  const json root = parse_document(text);
  std::vector<SsfShape> shapes;
  if (root.is_null()) {
    return shapes;
  }
  if (!root.is_object()) {
    throw parse_error(0, "ssf root must be an object");
  }
  for (const auto& [name, shape] : root.items()) {
    if (!shape.is_object()) {
      throw parse_error(0, "ssf shape must be an object");
    }
    SsfShape out;
    out.name = name;
    json rest = shape;
    if (shape.contains("BaseBoneName")) {
      out.base_bone = string_field(shape, "BaseBoneName");
      rest.erase("BaseBoneName");
    }
    if (shape.contains("DeltaBones") && !shape.at("DeltaBones").is_null()) {
      const json& bones = shape.at("DeltaBones");
      if (!bones.is_array()) {
        throw parse_error(0, "DeltaBones must be an array");
      }
      for (const json& bone : bones) {
        SsfBoneDelta delta;
        delta.bone_name = string_field(bone, "BoneName");
        const json ids = field(bone, "BoneDeltaList");
        if (!ids.is_array()) {
          throw parse_error(0, "BoneDeltaList must be an array");
        }
        for (const json& id : ids) {
          delta.segment_ids.push_back(segment_id(id));
        }
        json bone_rest = bone;
        bone_rest.erase("BoneName");
        bone_rest.erase("BoneDeltaList");
        if (!bone_rest.empty()) delta.other_fields = bone_rest.dump();
        out.deltas.push_back(std::move(delta));
      }
      if (!out.deltas.empty()) {
        rest.erase("DeltaBones");
        rest.erase("uiNumDeltas");
      }
    }
    if (!rest.empty()) out.other_fields = rest.dump();
    shapes.push_back(std::move(out));
  }
  return shapes;
}

std::string write_ssf(const std::vector<SsfShape>& shapes) {
  if (shapes.empty()) return "null";
  json root = json::object();
  for (const SsfShape& shape : shapes) {
    if (root.contains(shape.name)) throw parse_error(0, "duplicate SSF shape name: " + shape.name);
    json entry = shape.other_fields.empty() ? json::object() : parse_document(shape.other_fields);
    if (shape.base_bone) entry["BaseBoneName"] = *shape.base_bone;
    if (!shape.deltas.empty()) {
      json bones = json::array();
      std::size_t total = 0;
      for (const SsfBoneDelta& delta : shape.deltas) {
        json bone = delta.other_fields.empty() ? json::object() : parse_document(delta.other_fields);
        bone["BoneDeltaList"] = delta.segment_ids;
        bone["BoneName"] = delta.bone_name;
        bones.push_back(std::move(bone));
        total += delta.segment_ids.size();
      }
      entry["DeltaBones"] = std::move(bones);
      entry["uiNumDeltas"] = total;
    }
    root[shape.name] = std::move(entry);
  }
  return root.dump(3);
}

std::vector<SclpBone> read_sclp(std::string_view text) {
  std::vector<SclpBone> bones;
  if (parse_document(text).is_null()) {
    return bones;
  }
  const auto profile = cloth::parse_cloth_profile(text);
  bones.reserve(profile.bones.size());
  for (const cloth::BoneEntry& entry : profile.bones) {
    SclpBone bone;
    bone.name = entry.name;
    bone.scale[0] = checked_scale(entry.scale.x);
    bone.scale[1] = checked_scale(entry.scale.y);
    bone.scale[2] = checked_scale(entry.scale.z);
    bones.push_back(std::move(bone));
  }
  return bones;
}

std::string write_sclp(const std::vector<SclpBone>& bones) {
  json root = json::array();
  for (const SclpBone& bone : bones) {
    json scale = json::object();
    scale["x"] = checked_scale(bone.scale[0]);
    scale["y"] = checked_scale(bone.scale[1]);
    scale["z"] = checked_scale(bone.scale[2]);
    json entry = json::object();
    entry["Name"] = bone.name;
    entry["Scale"] = std::move(scale);
    root.push_back(std::move(entry));
  }
  const std::string text = root.dump(2);
  cloth::parse_cloth_profile(text);
  return text;
}

}
