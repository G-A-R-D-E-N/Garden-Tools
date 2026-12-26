#include "c_api_hkx_edit_internal.hpp"

#include "fo4/hkx/physics.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <string>

namespace {

using namespace radicle_c_detail;
using namespace radicle_hkx_edit;
using namespace fo4::hkx;

const Json* member(const Json& row, const char* key) {
  const auto found = row.find(key);
  return found == row.end() || found->is_null() ? nullptr : &*found;
}

std::optional<float> opt_number(const Json& row, const char* key) {
  const auto* value = member(row, key);
  if (!value) return std::nullopt;
  if (!value->is_number()) throw std::invalid_argument(std::string(key) + " must be a number");
  return value->get<float>();
}

bool opt_bool(const Json& row, const char* key, bool fallback) {
  const auto* value = member(row, key);
  if (!value) return fallback;
  if (!value->is_boolean()) throw std::invalid_argument(std::string(key) + " must be true or false");
  return value->get<bool>();
}

std::int32_t int_within(const Json& row, const char* key, std::int32_t lo, std::int32_t hi) {
  const auto* value = member(row, key);
  if (!value || !value->is_number_integer()) throw std::invalid_argument(std::string(key) + " must be an integer");
  const bool too_big = value->is_number_unsigned() && value->get<std::uint64_t>() > static_cast<std::uint64_t>(hi);
  const std::int64_t number = too_big ? static_cast<std::int64_t>(hi) + 1 : value->get<std::int64_t>();
  if (number < lo || number > hi) throw std::invalid_argument(std::string(key) + " must be between " + std::to_string(lo) + " and " + std::to_string(hi));
  return static_cast<std::int32_t>(number);
}

std::int32_t bounded_int(const Json& row, const char* key, std::int32_t fallback, std::int32_t lo, std::int32_t hi) {
  return member(row, key) ? int_within(row, key, lo, hi) : fallback;
}

template <size_t N>
std::optional<std::array<float, N>> opt_array(const Json& row, const char* key) {
  const auto* value = member(row, key);
  if (!value) return std::nullopt;
  if (!value->is_array() || value->size() != N) throw std::invalid_argument(std::string(key) + " must hold " + std::to_string(N) + " numbers");
  std::array<float, N> out{};
  for (size_t i = 0; i < N; ++i) {
    if (!(*value)[i].is_number()) throw std::invalid_argument(std::string(key) + " must be an array of numbers");
    out[i] = (*value)[i].get<float>();
  }
  return out;
}

const Json& rows_of(const Json& source, const char* key) {
  static const Json none = Json::array();
  const auto* value = member(source, key);
  if (!value) return none;
  if (!value->is_array()) throw std::invalid_argument(std::string(key) + " must be an array");
  return *value;
}

Json preview_body_json(const HkxPreviewBodyState& state, bool full) {
  Json out{{"body", state.body}, {"position", state.position}, {"rotation", state.rotation}};
  if (full) {
    out["mass"] = state.mass;
    out["center_of_mass"] = state.center_of_mass;
    out["linear_velocity"] = state.linear_velocity;
    out["angular_velocity"] = state.angular_velocity;
    out["grounded"] = state.grounded;
  }
  return out;
}

Json preview_constraint_json(const HkxPreviewConstraintState& state) {
  return {{"constraint", state.constraint}, {"kind", k_constraint_kinds[static_cast<size_t>(state.kind)]},
          {"anchor_error", state.anchor_error}, {"twist_angle", optional_json(state.twist_angle)},
          {"cone_angle", optional_json(state.cone_angle)}, {"hinge_angle", optional_json(state.hinge_angle)},
          {"twist_min", optional_json(state.twist_min)}, {"twist_max", optional_json(state.twist_max)},
          {"cone_max", optional_json(state.cone_max)}, {"hinge_min", optional_json(state.hinge_min)},
          {"hinge_max", optional_json(state.hinge_max)}, {"violation", state.violation}, {"overridden", state.overridden}};
}

struct PreviewPush {
  std::int32_t body{0};
  HkxVec3 linear{};
  std::optional<HkxVec3> angular;
};

struct PreviewRequest {
  HkxPreviewOptions options;
  std::int32_t steps{120};
  std::int32_t frame_count{0};
  std::vector<HkxRagdollConstraintEdit> overrides;
  std::vector<PreviewPush> pushes;
  std::vector<HkxBoneFrame> pose;
};

radicle_status read_preview_request(const char* options_json, PreviewRequest& out) {
  constexpr std::int32_t k_max_steps = 2400;
  constexpr std::int32_t k_max_frames = 240;
  try {
    Json source;
    if (const auto status = parse(options_json, "options_json", Json::object(), source); status != RADICLE_STATUS_OK) return status;
    if (!source.is_object()) return invalid("options must be a JSON object");
    auto& options = out.options;
    options.gravity = opt_number(source, "gravity").value_or(options.gravity);
    options.ground_z = opt_number(source, "ground_z").value_or(options.ground_z);
    options.ground = opt_bool(source, "ground", options.ground);
    options.body_collision = opt_bool(source, "body_collision", options.body_collision);
    out.steps = bounded_int(source, "steps", out.steps, 0, k_max_steps);
    out.frame_count = bounded_int(source, "frames", std::clamp<std::int32_t>(out.steps, 1, 30), 1, k_max_frames);
    for (const auto& row : rows_of(source, "limit_overrides")) {
      HkxRagdollConstraintEdit edit;
      edit.constraint = int_within(row, "constraint", 0, std::numeric_limits<std::int32_t>::max());
      edit.twist_min_angle = opt_number(row, "twist_min");
      edit.twist_max_angle = opt_number(row, "twist_max");
      edit.cone_max_angle = opt_number(row, "cone_max");
      edit.min_angle = opt_number(row, "hinge_min");
      edit.max_angle = opt_number(row, "hinge_max");
      out.overrides.push_back(std::move(edit));
    }
    for (const auto& row : rows_of(source, "impulses")) {
      PreviewPush push;
      push.body = int_within(row, "body", 0, std::numeric_limits<std::int32_t>::max());
      push.linear = opt_array<3>(row, "linear").value_or(HkxVec3{});
      push.angular = opt_array<3>(row, "angular");
      out.pushes.push_back(push);
    }
    for (const auto& row : rows_of(source, "pose")) {
      const auto position = opt_array<3>(row, "position");
      const auto rotation = opt_array<4>(row, "rotation");
      if (!position || !rotation) return invalid("each pose row needs position and rotation");
      out.pose.push_back({*position, *rotation});
    }
  } catch (const std::invalid_argument& error) {
    return invalid(error.what());
  }
  return RADICLE_STATUS_OK;
}

radicle_status preview_refused(HkxPreviewStatus status, const std::string& message) {
  return invalid(std::string(preview_status_name(status)) + ": " + message + "; nothing was changed");
}

radicle_status simulate_preview(HkxPhysicsPreview& preview, std::int32_t steps, std::int32_t frame_count, Json& frames, std::int32_t& done) {
  const auto sample = [&] {
    auto listed = Json::array();
    for (const auto& state : preview.bodies()) listed.push_back(preview_body_json(state, false));
    frames.push_back({{"step", preview.steps()}, {"bodies", std::move(listed)}});
  };
  sample();
  const std::int32_t chunk = std::max<std::int32_t>(1, (steps + frame_count - 1) / frame_count);
  std::string message;
  while (done < steps) {
    const std::int32_t run = std::min(chunk, steps - done);
    if (const auto status = preview.step(run, &message); status != HkxPreviewStatus::Ok) return preview_refused(status, message);
    done += run;
    sample();
  }
  return RADICLE_STATUS_OK;
}
radicle_status apply_preview_edits(HkxPhysicsPreview& preview, const PreviewRequest& request) {
  std::string message;
  if (!request.pose.empty()) {
    if (const auto status = preview.set_pose(request.pose, &message); status != HkxPreviewStatus::Ok) return preview_refused(status, message);
  }
  for (const auto& edit : request.overrides) {
    if (const auto status = preview.override_limits(edit, &message); status != HkxPreviewStatus::Ok) return preview_refused(status, message);
  }
  for (const auto& push : request.pushes) {
    if (const auto status = preview.apply_impulse(push.body, push.linear, push.angular); status != HkxPreviewStatus::Ok) {
      return preview_refused(status, "impulse names an unknown body or a non-finite value");
    }
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_ragdoll_preview_json(const uint8_t* bytes, size_t size, const char* options_json, uint8_t** out_json,
                                                size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!bytes || size == 0 || !out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, out_json and out_size are required");
  return guard_exceptions("unknown exception while previewing an HKX ragdoll", [&] {
    PreviewRequest request;
    if (const auto status = read_preview_request(options_json, request); status != RADICLE_STATUS_OK) return status;
    const auto& options = request.options;

    HkxPackfile packfile;
    if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    HkxRagdollModel model;
    HkxPhysicsLoadReport report;
    if (read_ragdoll(packfile, model, report) != HkxStatus::Ok) return invalid("not a ragdoll: " + report.headline());
    HkxRagdollMeasures measures;
    if (read_ragdoll_measures(packfile, measures) != HkxStatus::Ok) return invalid("ragdoll measures could not be read");

    HkxPhysicsPreview preview;
    std::string message;
    if (const auto status = preview.open(model, measures, options, &message); status != HkxPreviewStatus::Ok) return preview_refused(status, message);
    if (const auto status = apply_preview_edits(preview, request); status != RADICLE_STATUS_OK) return status;
    auto frames = Json::array();
    std::int32_t done = 0;
    if (const auto status = simulate_preview(preview, request.steps, request.frame_count, frames, done); status != RADICLE_STATUS_OK) return status;
    auto final_bodies = Json::array();
    for (const auto& state : preview.bodies()) final_bodies.push_back(preview_body_json(state, true));
    auto constraints = Json::array();
    for (const auto& state : preview.constraints()) constraints.push_back(preview_constraint_json(state));
    return emit({{"previewed", true}, {"steps", done}, {"step_seconds", kPreviewStep}, {"gravity", options.gravity},
                 {"ground", options.ground}, {"ground_z", options.ground_z}, {"frames", std::move(frames)},
                 {"bodies", std::move(final_bodies)}, {"constraints", std::move(constraints)}},
                out_json, out_size);
  });
}

}  // extern "C"
