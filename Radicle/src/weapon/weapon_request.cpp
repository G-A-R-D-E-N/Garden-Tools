#include "fo4/weapon/weapon_fit.hpp"

#include "weapon_internal.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace fo4::weapon {
namespace {

using nlohmann::json;
using detail::lower;

constexpr const char* k_attach_bone = "Weapon";
constexpr const char* k_camera_bone = "Camera";

struct Request {
  std::string mode;
  std::optional<detail::Offset> offset;
  std::string target;
  std::optional<std::string> connect_point;
  std::string attach_bone{k_attach_bone};
  std::string camera_bone{k_camera_bone};
  std::map<std::uint32_t, std::string> parts;
  std::string base_name;
  std::string new_name;
  float time{0.0f};
  float tolerance{0.0f};
  std::size_t frames{detail::k_default_clip_frames};
  bool match_length{false};
  bool copy_points{true};
};

float number(const json& value, const char* field) {
  if (value.is_number()) {
    const auto out = value.get<double>();
    if (std::isfinite(out) && std::fabs(out) <= static_cast<double>(std::numeric_limits<float>::max())) {
      return static_cast<float>(out);
    }
  }
  throw std::invalid_argument(std::string("'") + field + "' needs a finite number");
}

std::string text(const json& value, const char* field) {
  if (!value.is_string()) throw std::invalid_argument(std::string("'") + field + "' needs text");
  return value.get<std::string>();
}

void triple(const json& value, const char* field, float out[3]) {
  if (!value.is_array() || value.size() != 3) {
    throw std::invalid_argument(std::string("'") + field + "' needs 3 numbers");
  }
  for (std::size_t i = 0; i < 3; ++i) out[i] = number(value[i], field);
}

Request parse(std::string_view source) {
  const auto raw = json::parse(source.begin(), source.end(), nullptr, false);
  if (!raw.is_object()) throw std::invalid_argument("the request must be a JSON object");
  Request out;
  if (raw.contains("mode")) out.mode = text(raw.at("mode"), "mode");
  if (raw.contains("offset")) {
    const auto& value = raw.at("offset");
    if (!value.is_object()) throw std::invalid_argument("'offset' needs an object");
    detail::Offset offset;
    if (value.contains("translation")) triple(value.at("translation"), "translation", offset.translation);
    if (value.contains("rotation")) triple(value.at("rotation"), "rotation", offset.rotation_degrees);
    if (value.contains("scale")) offset.scale = number(value.at("scale"), "scale");
    if (!(offset.scale > 0.0f)) throw std::invalid_argument("'scale' must be above 0");
    out.offset = offset;
  }
  if (raw.contains("target")) out.target = text(raw.at("target"), "target");
  if (raw.contains("connect_point")) out.connect_point = text(raw.at("connect_point"), "connect_point");
  if (raw.contains("attach_bone")) out.attach_bone = text(raw.at("attach_bone"), "attach_bone");
  if (raw.contains("camera_bone")) out.camera_bone = text(raw.at("camera_bone"), "camera_bone");
  if (raw.contains("base_name")) out.base_name = text(raw.at("base_name"), "base_name");
  if (raw.contains("new_name")) out.new_name = text(raw.at("new_name"), "new_name");
  if (raw.contains("time")) out.time = number(raw.at("time"), "time");
  if (raw.contains("tolerance")) out.tolerance = std::max(0.0f, number(raw.at("tolerance"), "tolerance"));
  if (raw.contains("frames")) {
    const auto frames = number(raw.at("frames"), "frames");
    out.frames = static_cast<std::size_t>(std::clamp(frames, 1.0f, static_cast<float>(detail::k_max_clip_frames)));
  }
  if (raw.contains("match_length")) {
    if (!raw.at("match_length").is_boolean()) throw std::invalid_argument("'match_length' needs true or false");
    out.match_length = raw.at("match_length").get<bool>();
  }
  if (raw.contains("copy_points")) {
    if (!raw.at("copy_points").is_boolean()) throw std::invalid_argument("'copy_points' needs true or false");
    out.copy_points = raw.at("copy_points").get<bool>();
  }
  if (raw.contains("parts")) {
    if (!raw.at("parts").is_array()) throw std::invalid_argument("'parts' needs an array");
    for (const auto& part : raw.at("parts")) {
      if (!part.is_object() || !part.contains("block") || !part.at("block").is_number_unsigned() ||
          !part.contains("node")) {
        throw std::invalid_argument("each part needs a block number and a node name");
      }
      out.parts[part.at("block").get<std::uint32_t>()] = text(part.at("node"), "node");
    }
  }
  return out;
}

nif::NifFile required_nif(std::span<const std::byte> bytes, const char* what) {
  if (bytes.empty()) throw std::invalid_argument(std::string(what) + " NIF is required");
  return nif::read_nif(bytes);
}

json offset_json(const detail::Offset& offset) {
  return {{"translation", {offset.translation[0], offset.translation[1], offset.translation[2]}},
          {"rotation", {offset.rotation_degrees[0], offset.rotation_degrees[1], offset.rotation_degrees[2]}},
          {"scale", offset.scale}};
}

json shape_matrix(std::uint32_t block, const nif::Transform& world) {
  return {{"block", block}, {"matrix", detail::matrix(world)}};
}

// Invariant: a skinned shape keeps its rest matrix, since its own bones and not its node place it.
json flat(const std::vector<std::array<float, 3>>& points) {
  auto out = json::array();
  for (const auto& point : points) {
    for (const float value : point) out.push_back(value);
  }
  return out;
}

json posed_shapes(const nif::NifFile& nif, const detail::Rig& rig, const std::vector<nif::Transform>& pose,
                  const std::string& attach_bone) {
  auto out = json::array();
  for (const auto block : detail::scene_blocks(nif)) {
    if (!nif::is_shape_block_type(nif.blocks()[block].type)) continue;
    if (nif::read_shape(nif, block).skin_ref >= 0) {
      auto entry = shape_matrix(block, nif::Transform{});
      entry["positions"] = flat(detail::skinned_points(nif, block, rig, pose, attach_bone));
      out.push_back(std::move(entry));
      continue;
    }
    const auto carried = detail::mover(nif, block, rig, pose, attach_bone, nullptr);
    out.push_back(shape_matrix(block, detail::compose(carried, nif::shape_to_world(nif, block))));
  }
  return out;
}

json rig_json(const detail::Rig& rig, const std::vector<nif::Transform>& pose, const Request& request,
              std::vector<std::string>& warnings) {
  json out{{"loaded", rig.loaded()},
           {"animated", rig.animated()},
           {"duration", rig.duration()},
           {"frames", rig.frame_count()},
           {"bones", rig.bone_names()},
           {"attach_bone", request.attach_bone},
           {"camera_bone", request.camera_bone}};
  auto bones = json::array();
  for (std::size_t i = 0; i < pose.size() && i < rig.bone_names().size(); ++i) {
    const auto q = detail::rotation_wxyz(pose[i].r);
    bones.push_back({{"name", rig.bone_names()[i]},
                     {"parent", -1},
                     {"translation", {pose[i].t[0], pose[i].t[1], pose[i].t[2]}},
                     {"rotation", {q[1], q[2], q[3], q[0]}},
                     {"scale", {pose[i].s, pose[i].s, pose[i].s}}});
  }
  out["pose"] = std::move(bones);
  if (rig.loaded()) {
    if (!rig.bone(request.attach_bone)) {
      warnings.push_back("the skeleton has no bone '" + request.attach_bone + "', so the weapon stays at the origin");
    }
    if (const auto camera = rig.bone(request.camera_bone)) {
      out["camera"] = detail::matrix(pose.at(*camera));
    } else {
      warnings.push_back("the skeleton has no bone '" + request.camera_bone + "', so there is no sight view");
    }
  }
  return out;
}

std::optional<detail::PlacedPoint> choose_point(const nif::NifFile& weapon, const nif::NifFile& attachment,
                                                const Request& request, std::vector<std::string>& warnings) {
  const auto points = detail::placed_points(weapon);
  if (request.connect_point) {
    if (request.connect_point->empty()) return std::nullopt;
    for (const auto& point : points) {
      if (lower(point.name) == lower(*request.connect_point)) return point;
    }
    throw std::invalid_argument("the weapon has no connect point named '" + *request.connect_point + "'");
  }
  for (const auto& children : nif::read_connect_children(attachment)) {
    for (const auto& child : children.names) {
      const auto wanted = lower(child);
      if (!wanted.starts_with("c-")) continue;
      for (const auto& point : points) {
        if (lower(point.name) == "p-" + wanted.substr(2)) return point;
      }
    }
  }
  warnings.emplace_back("no weapon connect point matches the attachment, so it sits at the weapon origin");
  return std::nullopt;
}

json scope_report(const WeaponFiles& files, const Request& request, std::vector<std::string>& warnings) {
  const auto weapon = required_nif(files.weapon, "a weapon");
  const auto attachment = required_nif(files.attachment, "a scope");
  const detail::Rig rig(files.skeleton, files.clip, files.base_clip, warnings);
  const auto pose = rig.pose(request.time);
  const auto offset = request.offset.value_or(detail::Offset{});
  const auto moved = nif::read_nif(detail::move_attachment(attachment, offset, request.target, warnings));
  const auto chosen = choose_point(weapon, attachment, request, warnings);

  nif::Transform anchor;
  if (chosen) {
    const auto node = detail::find_node(weapon, chosen->parent);
    const auto block = node ? *node : detail::root_block(weapon);
    anchor = detail::compose(detail::mover(weapon, block, rig, pose, request.attach_bone, nullptr), chosen->world);
  } else {
    anchor = detail::mover(weapon, detail::root_block(weapon), rig, pose, request.attach_bone, nullptr);
  }
  auto attached = json::array();
  for (const auto block : detail::scene_blocks(moved)) {
    if (!nif::is_shape_block_type(moved.blocks()[block].type)) continue;
    if (nif::read_shape(moved, block).skin_ref >= 0) {
      auto entry = shape_matrix(block, anchor);
      entry["positions"] = flat(detail::skinned_points(moved, block, detail::Rig{}, {}, request.attach_bone));
      attached.push_back(std::move(entry));
      continue;
    }
    attached.push_back(shape_matrix(block, detail::compose(anchor, nif::shape_to_world(moved, block))));
  }

  auto points = json::array();
  for (const auto& point : detail::placed_points(weapon)) points.push_back(point.name);
  return {{"offset", offset_json(offset)},
          {"weapon_shapes", posed_shapes(weapon, rig, pose, request.attach_bone)},
          {"attachment_shapes", std::move(attached)},
          {"connect_points", std::move(points)},
          {"connect_point", chosen ? chosen->name : std::string{}},
          {"targets", detail::animated_node_names(attachment)},
          {"rig", rig_json(rig, pose, request, warnings)}};
}

struct Fit {
  nif::NifFile weapon;
  nif::NifFile attachment;
  detail::Offset offset{};
  std::optional<detail::Proposal> proposal{};
  std::vector<detail::PartChoice> parts{};
};

Fit prepare_fit(const WeaponFiles& files, const Request& request, bool propose) {
  Fit out{required_nif(files.weapon, "a reference weapon"), required_nif(files.attachment, "a new weapon")};
  if (propose) {
    out.proposal = detail::propose_alignment(out.weapon, out.attachment, request.match_length);
    out.offset = out.proposal->offset;
  } else {
    out.offset = request.offset.value_or(detail::Offset{});
  }
  out.parts = detail::assign_parts(out.weapon, out.attachment, request.parts);
  return out;
}

json parts_json(const std::vector<detail::PartChoice>& parts) {
  auto out = json::array();
  for (const auto& part : parts) {
    out.push_back({{"block", part.block},
                   {"name", part.name},
                   {"node", part.node},
                   {"method", part.method},
                   {"skinned", part.skinned}});
  }
  return out;
}

json fit_report(const WeaponFiles& files, const Request& request, bool propose, std::vector<std::string>& warnings) {
  const auto fit = prepare_fit(files, request, propose);
  const detail::Rig rig(files.skeleton, files.clip, files.base_clip, warnings);
  const auto pose = rig.pose(request.time);
  const auto fitted =
      nif::read_nif(detail::fit_weapon(fit.weapon, fit.attachment, fit.offset, fit.parts, request.copy_points, warnings));
  json out{{"offset", offset_json(fit.offset)},
           {"weapon_shapes", posed_shapes(fit.weapon, rig, pose, request.attach_bone)},
           {"attachment_shapes", posed_shapes(fitted, rig, pose, request.attach_bone)},
           {"nodes", detail::animated_node_names(fit.weapon)},
           {"parts", parts_json(fit.parts)},
           {"rig", rig_json(rig, pose, request, warnings)}};
  if (fit.proposal) {
    out["proposal"] = {{"translation", fit.proposal->translation_method},
                       {"rotation", fit.proposal->rotation_method},
                       {"scale", fit.proposal->scale_method},
                       {"anchors", fit.proposal->anchors}};
  }
  return out;
}

json clipping_report(const WeaponFiles& files, const Request& request, std::vector<std::string>& warnings) {
  const auto fit = prepare_fit(files, request, false);
  const detail::Rig rig(files.skeleton, files.clip, files.base_clip, warnings);
  const auto fitted =
      nif::read_nif(detail::fit_weapon(fit.weapon, fit.attachment, fit.offset, fit.parts, request.copy_points, warnings));
  std::optional<nif::NifFile> body;
  if (!files.body.empty()) body = nif::read_nif(files.body);
  const auto frames = detail::check_clipping(fit.weapon, fitted, body ? &*body : nullptr, rig,
                                             {request.attach_bone, request.tolerance, request.frames}, warnings);
  auto out = json::array();
  for (const auto& frame : frames) {
    out.push_back({{"time", frame.time},
                   {"body_vertices", frame.body_vertices},
                   {"body_depth", frame.body_depth},
                   {"body_part", frame.body_part},
                   {"base_body_vertices", frame.base_body_vertices},
                   {"base_body_depth", frame.base_body_depth},
                   {"part_vertices", frame.part_vertices},
                   {"part_depth", frame.part_depth},
                   {"part_pair", frame.part_pair}});
  }
  return {{"frames", std::move(out)}, {"body_checked", body.has_value() && rig.loaded()}};
}

void add_warnings(json& out, const std::vector<std::string>& warnings) {
  auto unique = json::array();
  std::vector<std::string> seen;
  for (const auto& warning : warnings) {
    if (std::find(seen.begin(), seen.end(), warning) != seen.end()) continue;
    seen.push_back(warning);
    unique.push_back(warning);
  }
  out["warnings"] = std::move(unique);
}

std::string dump(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

}  // namespace

std::string weapon_report_json(const WeaponFiles& files, std::string_view source) {
  const auto request = parse(source);
  std::vector<std::string> warnings;
  json out;
  if (request.mode == "scope") {
    out = scope_report(files, request, warnings);
  } else if (request.mode == "fit" || request.mode == "propose") {
    out = fit_report(files, request, request.mode == "propose", warnings);
  } else if (request.mode == "clipping") {
    out = clipping_report(files, request, warnings);
  } else {
    throw std::invalid_argument("mode must be scope, fit, propose or clipping");
  }
  out["mode"] = request.mode;
  add_warnings(out, warnings);
  return dump(out);
}

WeaponExport weapon_export(const WeaponFiles& files, std::string_view source) {
  const auto request = parse(source);
  std::vector<std::string> warnings;
  WeaponExport out;
  const auto offset = request.offset.value_or(detail::Offset{});
  if (request.mode == "scope") {
    const auto attachment = required_nif(files.attachment, "a scope");
    out.nif = detail::move_attachment(attachment, offset, request.target, warnings);
  } else if (request.mode == "fit") {
    const auto fit = prepare_fit(files, request, false);
    out.nif = detail::fit_weapon(fit.weapon, fit.attachment, fit.offset, fit.parts, request.copy_points, warnings);
  } else {
    throw std::invalid_argument("mode must be scope or fit");
  }
  json report{{"mode", request.mode}, {"offset", offset_json(offset)}};
  add_warnings(report, warnings);
  out.report = dump(report);
  return out;
}

WeaponSheet weapon_sheet(const WeaponFiles& files, std::string_view source) {
  const auto request = parse(source);
  if (!request.mode.empty() && request.mode != "fit" && request.mode != "sheet") {
    throw std::invalid_argument("mode must be fit or sheet");
  }
  std::vector<std::string> warnings;
  const auto fit = prepare_fit(files, request, false);
  const auto fitted =
      nif::read_nif(detail::fit_weapon(fit.weapon, fit.attachment, fit.offset, fit.parts, request.copy_points, warnings));
  if (!files.skeleton.empty() || !files.clip.empty()) {
    warnings.emplace_back("the sheet shows the rest pose; the skeleton and animation are not applied");
  }
  const detail::SheetInput input{fit.weapon,
                                 fitted,
                                 fit.attachment,
                                 detail::offset_transform(fit.offset),
                                 request.base_name.empty() ? "reference" : request.base_name,
                                 request.new_name.empty() ? "new weapon" : request.new_name};
  json report{{"mode", "sheet"}, {"offset", offset_json(fit.offset)}};
  WeaponSheet out;
  out.png = detail::render_sheet(input, report, warnings);
  add_warnings(report, warnings);
  out.report = dump(report);
  return out;
}

}  // namespace fo4::weapon
