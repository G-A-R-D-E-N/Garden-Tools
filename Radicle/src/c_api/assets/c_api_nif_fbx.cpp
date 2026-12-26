#include "fo4/c_api_nif.h"

#include "c_api_nif_studio.hpp"
#include "fo4/nif/fbx.hpp"
#include "fo4/nif/turn.hpp"

namespace {

using namespace nif_studio;
namespace nif = fo4::nif;

nif::FbxImportOptions fbx_options(const json& request) {
  nif::FbxImportOptions options;
  options.nif.material = text_field(request, "material");
  options.nif.tex_diffuse = text_field(request, "tex_diffuse");
  options.nif.tex_normal = text_field(request, "tex_normal");
  const auto collision = text_field(request, "collision");
  if (collision == "box") {
    options.nif.box_collision = true;
  } else if (collision == "hull") {
    options.nif.hull_collision = true;
  } else if (collision == "mesh") {
    options.nif.mesh_collision = true;
  } else if (!collision.empty() && collision != "none") {
    throw std::invalid_argument("collision must be none, box, hull or mesh");
  }
  options.nif.body_mass = number_field(request, "mass").value_or(0.0f);
  const auto up = text_field(request, "up_axis");
  if (up == "y") {
    options.up_axis = nif::FbxUpAxis::y;
  } else if (up == "z") {
    options.up_axis = nif::FbxUpAxis::z;
  } else if (!up.empty() && up != "file") {
    throw std::invalid_argument("up_axis must be file, y or z");
  }
  options.yaw_degrees = number_field(request, "yaw").value_or(0.0f);
  options.drop_to_ground = flag_field(request, "drop_to_ground");
  return options;
}

template <class Result>
radicle_status put_result(const Result& result, radicle_nif_report_output* out) {
  radicle_nif_report_output made{};
  auto status = radicle_c_detail::copy_out_bytes(std::span<const std::byte>(result.bytes), &made.bytes, &made.size,
                                                 k_bytes_messages);
  if (status == RADICLE_STATUS_OK) {
    status = put_report({{"ok", true}, {"warnings", result.warnings}}, &made.report, &made.report_size);
  }
  if (status != RADICLE_STATUS_OK) {
    radicle_free_bytes(made.bytes);
    return status;
  }
  *out = made;
  return status;
}

}  // namespace

extern "C" {

radicle_status radicle_nif_fbx_import(const uint8_t* fbx, size_t fbx_size, const uint8_t* skeleton, size_t skeleton_size,
                                      const char* options_json, radicle_nif_report_output* out) {
  radicle_c_detail::clear_error();
  if (out) *out = {};
  if (!fbx || fbx_size == 0 || !out || (skeleton_size != 0 && !skeleton)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "fbx and out are required");
  }
  return guarded("unknown exception while importing an FBX", [&] {
    auto options = fbx_options(parse_request(options_json));
    const auto skeleton_bytes = radicle_c_detail::as_bytes(skeleton, skeleton_size);
    options.nif.skeleton.assign(skeleton_bytes.begin(), skeleton_bytes.end());
    return put_result(nif::import_fbx(radicle_c_detail::as_bytes(fbx, fbx_size), options), out);
  });
}

radicle_status radicle_nif_fbx_export(const radicle_nif* nif_handle, radicle_nif_report_output* out) {
  radicle_c_detail::clear_error();
  if (out) *out = {};
  if (!nif_handle || !out) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out are required");
  }
  return guarded("unknown exception while exporting a NIF to FBX",
                 [&] { return put_result(nif::export_fbx(nif_handle->file), out); });
}

radicle_status radicle_nif_turn(const radicle_nif* nif_handle, const char* options_json, radicle_nif_report_output* out) {
  radicle_c_detail::clear_error();
  if (out) *out = {};
  if (!nif_handle || !out) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out are required");
  }
  return guarded("unknown exception while turning a NIF", [&] {
    const auto request = parse_request(options_json);
    nif::TurnOptions options;
    options.yaw_degrees = number_field(request, "yaw").value_or(0.0f);
    options.drawn_y_up = flag_field(request, "drawn_y_up");
    options.drop_to_ground = flag_field(request, "drop_to_ground");
    return put_result(nif::turn_model(nif_handle->file, options), out);
  });
}

}  // extern "C"
