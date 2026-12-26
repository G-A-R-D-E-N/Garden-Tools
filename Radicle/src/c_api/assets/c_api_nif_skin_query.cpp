#include "fo4/c_api_nif_skin_tools.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/skin/skin.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
namespace nif = fo4::nif;

constexpr CopyMessages k_copy{"the NIF, the block and every output are required", "failed to allocate the skin result"};

nif::Shape tri_shape(const nif::NifFile& file, std::uint32_t block) {
  if (block >= file.blocks().size() || !nif::is_shape_block_type(file.blocks()[block].type)) {
    throw std::invalid_argument("block " + std::to_string(block) + " is not a tri-shape");
  }
  return nif::read_shape(file, block);
}

template <typename Body>
radicle_status guard_edit(const char* what, Body body) {
  return guard_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const fo4::parse_error&) {
      throw;
    } catch (const fo4::format_parse_error&) {
      throw;
    } catch (const std::runtime_error& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

void fill_report(const nif::SkinEditReport& report, radicle_nif_skin_edit_report& out) {
  out.vertices_changed = report.vertices_changed;
  out.max_weight_change = report.max_weight_change;
  out.mirrored = report.mirrored;
  out.no_partner_vertex = report.no_partner_vertex;
  out.ambiguous_vertex = report.ambiguous_vertex;
  out.no_partner_bone = report.no_partner_bone;
  out.unconfirmed_bone = report.unconfirmed_bone;
  out.worst = report.worst;
}

radicle_status run_edit(const char* what, const nif::NifFile& file, const nif::SkinEditRequest& edit,
                        radicle_nif_skin_edit_result& out) {
  return guard_edit(what, [&]() -> radicle_status {
    nif::SkinEditReport report;
    const auto bytes = nif::apply_skin_edit(file, edit, &report);
    radicle_nif_skin_edit_result result{};
    auto status = copy_out(bytes, &result.bytes, &result.size, k_copy);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_strings(report.skipped, &result.skipped, &result.skipped_count);
    if (status != RADICLE_STATUS_OK) {
      std::free(result.bytes);
      return status;
    }
    fill_report(report, result.report);
    out = result;
    return RADICLE_STATUS_OK;
  });
}

}

extern "C" {

radicle_status radicle_nif_skin_validate(const radicle_nif* nif_handle,
                                         uint32_t block,
                                         radicle_nif_skin_report_info* out_info,
                                         uint8_t** out_levels,
                                         size_t* out_count,
                                         char*** out_where,
                                         char*** out_what) {
  clear_error();
  if (out_levels) *out_levels = nullptr;
  if (out_count) *out_count = 0;
  if (out_where) *out_where = nullptr;
  if (out_what) *out_what = nullptr;
  if (!nif_handle || !out_info || !out_levels || !out_count || !out_where || !out_what) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_copy.args);
  }
  return guard_exceptions("unknown exception while validating a skin", [&] {
    const auto shape = tri_shape(nif_handle->file, block);
    const auto report = nif::validate_skin(nif_handle->file, shape);
    std::vector<std::uint8_t> levels;
    std::vector<std::string> where;
    std::vector<std::string> what;
    for (const auto& finding : report.findings) {
      levels.push_back(finding.level == nif::SkinFindingLevel::error ? 0 : 1);
      where.push_back(finding.where);
      what.push_back(finding.what);
    }
    std::size_t count = 0;
    auto status = copy_out(levels, out_levels, &count, k_copy);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_strings(where, out_where, &count);
    if (status != RADICLE_STATUS_OK) {
      std::free(*out_levels);
      *out_levels = nullptr;
      return status;
    }
    status = copy_strings(what, out_what, &count);
    if (status != RADICLE_STATUS_OK) {
      std::free(*out_levels);
      *out_levels = nullptr;
      free_string_array_keep_error(*out_where, where.size());
      *out_where = nullptr;
      return status;
    }
    *out_count = report.findings.size();
    radicle_nif_skin_report_info info{};
    info.block = report.block;
    info.bones = report.bones;
    info.bind_transforms = report.bind_transforms;
    info.used_bones = report.used_bones;
    info.errors = report.errors();
    info.warnings = report.warnings();
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_skin_vertex_influences(const radicle_nif* nif_handle,
                                                  uint32_t block,
                                                  uint32_t vertex,
                                                  uint8_t** out_bones,
                                                  float** out_weights,
                                                  size_t* out_count) {
  clear_error();
  if (out_bones) *out_bones = nullptr;
  if (out_weights) *out_weights = nullptr;
  if (out_count) *out_count = 0;
  if (!nif_handle || !out_bones || !out_weights || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_copy.args);
  return guard_exceptions("unknown exception while reading vertex influences", [&] {
    const auto shape = tri_shape(nif_handle->file, block);
    std::vector<std::uint8_t> bones;
    std::vector<float> weights;
    for (const auto& influence : nif::influences_of(shape, vertex)) {
      bones.push_back(static_cast<std::uint8_t>(influence.bone));
      weights.push_back(influence.weight);
    }
    std::size_t count = 0;
    auto status = copy_out(bones, out_bones, &count, k_copy);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_out(weights, out_weights, out_count, k_copy);
    if (status != RADICLE_STATUS_OK) {
      std::free(*out_bones);
      *out_bones = nullptr;
    }
    return status;
  });
}

radicle_status radicle_nif_skin_bone_vertices(const radicle_nif* nif_handle,
                                              uint32_t block,
                                              int32_t bone,
                                              float minimum,
                                              radicle_nif_bone_influence_info* out_info,
                                              uint32_t** out_vertices,
                                              size_t* out_count) {
  clear_error();
  if (out_vertices) *out_vertices = nullptr;
  if (out_count) *out_count = 0;
  if (!nif_handle || !out_info || !out_vertices || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_copy.args);
  return guard_exceptions("unknown exception while listing the vertices a bone moves", [&] {
    const auto shape = tri_shape(nif_handle->file, block);
    const auto found = nif::influenced_by(shape, bone, minimum);
    const auto status = copy_out(found.vertices, out_vertices, out_count, k_copy);
    if (status != RADICLE_STATUS_OK) return status;
    radicle_nif_bone_influence_info info{};
    info.weight = found.weight;
    std::memcpy(info.bounds_min, found.min.data(), sizeof info.bounds_min);
    std::memcpy(info.bounds_max, found.max.data(), sizeof info.bounds_max);
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_skin_copy_bone(const radicle_nif* nif_handle,
                                          uint32_t block,
                                          const radicle_nif_skin_copy_request* request,
                                          radicle_nif_skin_edit_result* out_result) {
  clear_error();
  if (out_result) *out_result = {};
  if (!nif_handle || !request || !out_result) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_copy.args);
  if (request->keep_source != 0 && request->keep_source != 1) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "keep_source must be 0 or 1");
  }
  nif::SkinEditRequest edit;
  edit.kind = nif::SkinEditKind::copy_bone;
  edit.block = block;
  edit.from_bone = request->from_bone;
  edit.to_bone = request->to_bone;
  edit.keep_source = request->keep_source == 1;
  return run_edit("unknown exception while copying a skin bone", nif_handle->file, edit, *out_result);
}

radicle_status radicle_nif_skin_mirror_weights(const radicle_nif* nif_handle,
                                               uint32_t block,
                                               const radicle_nif_skin_mirror_request* request,
                                               radicle_nif_skin_edit_result* out_result) {
  clear_error();
  if (out_result) *out_result = {};
  if (!nif_handle || !request || !out_result) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_copy.args);
  if (request->lane > 2) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "lane must be 0, 1 or 2");
  if (request->from_positive_side != 0 && request->from_positive_side != 1) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "from_positive_side must be 0 or 1");
  }
  nif::SkinEditRequest edit;
  edit.kind = nif::SkinEditKind::mirror_weights;
  edit.block = block;
  edit.lane = static_cast<std::uint8_t>(request->lane);
  edit.from_positive_side = request->from_positive_side == 1;
  edit.vertex_tolerance = request->vertex_tolerance;
  edit.bone_tolerance = request->bone_tolerance;
  return run_edit("unknown exception while mirroring skin weights", nif_handle->file, edit, *out_result);
}

}
