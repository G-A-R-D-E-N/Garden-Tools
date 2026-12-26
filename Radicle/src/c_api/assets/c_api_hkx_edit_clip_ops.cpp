#include "c_api_hkx_edit_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using radicle_hkx_edit::Json;
using radicle_hkx_edit::invalid;
namespace hkx = fo4::hkx;

void allow(const Json& op, std::initializer_list<std::string_view> keys) {
  for (const auto& item : op.items()) {
    if (item.key() == "op") continue;
    if (std::ranges::find(keys, std::string_view(item.key())) == keys.end()) {
      throw std::invalid_argument("unknown field '" + item.key() + "'");
    }
  }
}

const Json& field(const Json& op, const char* key) {
  const auto it = op.find(key);
  if (it == op.end() || it->is_null()) throw std::invalid_argument(std::string(key) + " is required");
  return *it;
}

float number(const Json& value, const std::string& label) {
  if (!value.is_number()) throw std::invalid_argument(label + " must be a number");
  const auto parsed = value.get<double>();
  if (!std::isfinite(parsed) || std::fabs(parsed) > std::numeric_limits<float>::max()) {
    throw std::invalid_argument(label + " must be a finite number");
  }
  return static_cast<float>(parsed);
}

float number_field(const Json& op, const char* key) { return number(field(op, key), key); }

std::size_t index_field(const Json& op, const char* key) {
  const auto& value = field(op, key);
  if (!value.is_number_integer()) throw std::invalid_argument(std::string(key) + " must be a whole number");
  if (value.is_number_unsigned()) return static_cast<std::size_t>(value.get<std::uint64_t>());
  const auto parsed = value.get<std::int64_t>();
  if (parsed < 0) throw std::invalid_argument(std::string(key) + " must be zero or more");
  return static_cast<std::size_t>(parsed);
}

std::string text_field(const Json& op, const char* key) {
  const auto& value = field(op, key);
  if (!value.is_string()) throw std::invalid_argument(std::string(key) + " must be text");
  return value.get<std::string>();
}

template <std::size_t N>
std::optional<std::array<float, N>> vector_field(const Json& op, const char* key) {
  const auto it = op.find(key);
  if (it == op.end() || it->is_null()) return std::nullopt;
  if (!it->is_array() || it->size() != N) {
    throw std::invalid_argument(std::string(key) + " must be a list of " + std::to_string(N) + " numbers");
  }
  std::array<float, N> out{};
  for (std::size_t i = 0; i < N; ++i) out[i] = number((*it)[i], key);
  return out;
}

float optional_limit(const Json& op, const char* key) {
  const auto it = op.find(key);
  if (it == op.end() || it->is_null()) return std::numeric_limits<float>::infinity();
  return number(*it, key);
}

void add_names(std::vector<std::string>& total, const std::vector<std::string>& part) {
  for (const auto& name : part) {
    if (std::ranges::find(total, name) == total.end())
      total.push_back(name);
  }
}

void merge(hkx::HkxEditReport& total, const hkx::HkxEditReport& part) {
  total.annotations_dropped += part.annotations_dropped;
  total.resampled = total.resampled || part.resampled;
  total.position_error = std::max(total.position_error, part.position_error);
  total.rotation_error = std::max(total.rotation_error, part.rotation_error);
  total.scale_error = std::max(total.scale_error, part.scale_error);
  total.mirrored_pairs = std::max(total.mirrored_pairs, part.mirrored_pairs);
  add_names(total.mirror_unwritten, part.mirror_unwritten);
  add_names(total.mirror_ambiguous, part.mirror_ambiguous);
}

hkx::HkxEditStatus apply_retime(hkx::HkxClipEdit& clip, const Json& op, hkx::HkxEditReport& part) {
  allow(op, {"scale", "duration", "keep_frame_rate", "max_position", "max_rotation", "max_scale"});
  const auto keep = op.find("keep_frame_rate");
  if (keep != op.end() && !keep->is_boolean()) throw std::invalid_argument("keep_frame_rate must be true or false");
  const hkx::HkxRetimeBudget budget{optional_limit(op, "max_position"), optional_limit(op, "max_rotation"),
                                    optional_limit(op, "max_scale")};
  const bool keep_rate = keep != op.end() && keep->get<bool>();
  const bool has_scale = op.contains("scale") && !op["scale"].is_null();
  const bool has_duration = op.contains("duration") && !op["duration"].is_null();
  if (has_scale == has_duration) throw std::invalid_argument("retime needs exactly one of scale and duration");
  return has_scale ? hkx::retime_clip(clip, number_field(op, "scale"), keep_rate, budget, &part)
                   : hkx::retime_clip_to_duration(clip, number_field(op, "duration"), keep_rate, budget, &part);
}

hkx::HkxEditStatus apply_clip_op(hkx::HkxClipEdit& clip, const Json& op, hkx::HkxEditReport& total,
                                 const radicle_hkx_edit::ClipRig* rig) {
  if (!op.is_object()) throw std::invalid_argument("each op must be an object");
  const auto name = text_field(op, "op");
  hkx::HkxEditReport part;
  hkx::HkxEditStatus status{};
  if (name == "trim") {
    allow(op, {"first", "last"});
    status = hkx::trim_clip(clip, index_field(op, "first"), index_field(op, "last"), &part);
  } else if (name == "retime") {
    status = apply_retime(clip, op, part);
  } else if (name == "loop") {
    allow(op, {"blend_frames"});
    status = hkx::loop_clip(clip, index_field(op, "blend_frames"), &part);
  } else if (name == "set_key") {
    allow(op, {"track", "frame", "translation", "rotation", "scale"});
    hkx::HkxKey key;
    key.translation = vector_field<3>(op, "translation");
    key.rotation = vector_field<4>(op, "rotation");
    key.scale = vector_field<3>(op, "scale");
    status = hkx::set_key(clip, index_field(op, "track"), index_field(op, "frame"), key);
  } else if (name == "copy_pose") {
    allow(op, {"from", "to"});
    status = hkx::copy_pose(clip, index_field(op, "from"), index_field(op, "to"));
  } else if (name == "mirror_pose") {
    allow(op, {"from", "to"});
    if (rig == nullptr)
      throw std::invalid_argument("mirror_pose needs the clip's skeleton");
    status = hkx::mirror_pose(clip, rig->skeleton, rig->binding, index_field(op, "from"), index_field(op, "to"), &part);
  } else if (name == "insert_frames") {
    allow(op, {"at", "count"});
    status = hkx::insert_frames(clip, index_field(op, "at"), index_field(op, "count"));
  } else if (name == "delete_frames") {
    allow(op, {"first", "count"});
    status = hkx::delete_frames(clip, index_field(op, "first"), index_field(op, "count"), &part);
  } else if (name == "move_frames") {
    allow(op, {"first", "count", "to"});
    status = hkx::move_frames(clip, index_field(op, "first"), index_field(op, "count"), index_field(op, "to"));
  } else if (name == "add_annotation") {
    allow(op, {"track_name", "time", "text"});
    status = hkx::add_annotation(clip, text_field(op, "track_name"), number_field(op, "time"), text_field(op, "text"));
  } else if (name == "edit_annotation") {
    allow(op, {"track", "index", "time", "text"});
    status = hkx::edit_annotation(clip, index_field(op, "track"), index_field(op, "index"), number_field(op, "time"),
                                  text_field(op, "text"));
  } else if (name == "remove_annotation") {
    allow(op, {"track", "index"});
    status = hkx::remove_annotation(clip, index_field(op, "track"), index_field(op, "index"));
  } else {
    throw std::invalid_argument("unknown op '" + name + "'");
  }
  merge(total, part);
  return status;
}

radicle_status read_save_options(const Json& options, hkx::HkxSaveOptions& save, std::optional<bool>& spline) {
  try {
    for (const auto& [key, target] : {std::tuple{"max_position_error", &save.max_position_error},
                                      std::tuple{"max_rotation_error", &save.max_rotation_error},
                                      std::tuple{"max_scale_error", &save.max_scale_error}}) {
      const auto found = options.find(key);
      if (found == options.end() || found->is_null()) continue;
      const auto limit = number(*found, key);
      if (limit < 0.0f) return invalid(std::string(key) + " must be zero or more");
      *target = limit;
    }
    if (const auto found = options.find("spline"); found != options.end() && !found->is_null()) {
      if (!found->is_boolean()) return invalid("spline must be true or false");
      spline = found->get<bool>();
    }
  } catch (const std::invalid_argument& error) {
    return invalid(error.what());
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

namespace radicle_hkx_edit {

radicle_status read_clip_request(const Json& request, Json& ops, hkx::HkxSaveOptions& save, std::optional<bool>& spline) {
  if (!request.is_object()) return invalid("clip request must be a JSON object");
  const auto found = request.find("ops");
  if (found == request.end() || !found->is_array() || found->empty()) {
    return invalid("clip request needs a non-empty \"ops\" list of edit objects");
  }
  ops = *found;
  return read_save_options(request, save, spline);
}

radicle_status run_clip_ops(hkx::HkxClipEdit& clip, const Json& ops, hkx::HkxEditReport& report, const ClipRig* rig) {
  for (std::size_t i = 0; i < ops.size(); ++i) {
    try {
      if (const auto status = apply_clip_op(clip, ops[i], report, rig); status != hkx::HkxEditStatus::Ok) {
        return invalid("op " + std::to_string(i) + " refused: " + hkx::hkx_edit_status_name(status));
      }
    } catch (const std::invalid_argument& error) {
      return invalid("op " + std::to_string(i) + ": " + error.what());
    }
  }
  return RADICLE_STATUS_OK;
}

}  // namespace radicle_hkx_edit
