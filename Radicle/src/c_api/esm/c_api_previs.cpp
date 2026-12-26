#include "fo4/c_api_previs.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/uvd.hpp"

#include <span>

// --- c_api_previs.cpp ---
struct radicle_previs_report {
  std::vector<fo4::previs::CellDiagnosis> cells;
  fo4::previs::PrevisDataSummary summary;
  std::size_t broken{0};
  std::size_t outdated{0};
  std::size_t skipped{0};
};

namespace {

using namespace radicle_c_detail;

radicle_status check_report(const radicle_previs_report* report) {
  if (report == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "previs report is null");
  return RADICLE_STATUS_OK;
}

radicle_status check_cell_index(const radicle_previs_report* report, size_t cell_index) {
  const auto status = check_report(report);
  if (status != RADICLE_STATUS_OK) return status;
  if (cell_index >= report->cells.size()) return fail(RADICLE_STATUS_NOT_FOUND, "previs cell index is outside the report");
  return RADICLE_STATUS_OK;
}

radicle_form_key to_c_form_key(const fo4::FormKey& key) {
  return radicle_form_key{key.owner().filename().data(), key.local().value()};
}

radicle_status scan_roots(const radicle_env* env, std::span<const char* const> root_text, radicle_previs_report** out_report) {
  if (env == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "environment is null");
  std::vector<std::filesystem::path> roots;
  roots.reserve(root_text.size());
  for (const char* text : root_text) {
    if (text == nullptr || *text == '\0') return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a previs root is empty");
    auto directory = utf8_path(text);
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) return fail(RADICLE_STATUS_IO_ERROR, "a previs root is not a readable directory");
    roots.push_back(std::move(directory));
  }
  const auto indexes = fo4::previs::PrevisData::load(roots, env->value);
  auto report = std::make_unique<radicle_previs_report>();
  report->summary = indexes.summary();
  report->cells = fo4::previs::diagnose_load_order(env->value, indexes.indexes());
  for (const auto& cell : report->cells) {
    if (cell.status.broken) ++report->broken;
    if (cell.status.outdated) ++report->outdated;
    if (cell.status.skip_unsupported) ++report->skipped;
  }
  *out_report = report.release();
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_previs_scan(const radicle_env* env, const char* data_dir, radicle_previs_report** out_report) {
  clear_error();
  if (out_report == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report is null");
  *out_report = nullptr;
  if (data_dir == nullptr || *data_dir == '\0') return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data_dir is empty");
  return guard_io_exceptions("unknown exception while scanning previs data", [&] {
    return scan_roots(env, std::span<const char* const>(&data_dir, 1), out_report);
  });
}

radicle_status radicle_previs_scan_roots(const radicle_env* env, const char* const* roots, size_t root_count,
                                         radicle_previs_report** out_report) {
  clear_error();
  if (out_report == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report is null");
  *out_report = nullptr;
  if (roots == nullptr || root_count == 0) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "roots is empty");
  return guard_io_exceptions("unknown exception while scanning previs data", [&] {
    return scan_roots(env, std::span<const char* const>(roots, root_count), out_report);
  });
}

void radicle_previs_report_destroy(radicle_previs_report* report) { delete report; }

radicle_status radicle_previs_cdx_rows(const uint8_t* data,  size_t size,  radicle_previs_cdx_row* rows, 
    size_t capacity,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(data, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data and out_count are required");
  *out_count = 0;
  return guard_exceptions("unknown exception while reading a CDX file", [&]() -> radicle_status {
    const auto file = fo4::previs::parse_cdx({reinterpret_cast<const std::byte*>(data), size});
    *out_count = file.rows.size();
    if (rows == nullptr) return RADICLE_STATUS_OK;
    if (capacity < file.rows.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "CDX row buffer is too small");
    for (const auto& row : file.rows) *rows++ = {row.key, row.form, row.value, row.extra};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_previs_uvd_read(const uint8_t* data, size_t size, radicle_previs_uvd_header* out_header) {
  clear_error();
  if (!radicle_c_detail::all_present(data, out_header)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data and out_header are required");
  *out_header = {};
  return guard_exceptions("unknown exception while reading a UVD file", [&]() -> radicle_status {
    const auto file = fo4::previs::parse_uvd({reinterpret_cast<const std::byte*>(data), size});
    *out_header = {file.stored_crc, fo4::previs::crc32c(file.body()) == file.stored_crc ? 1 : 0,
                   fo4::previs::k_uvd_banner_offset, file.banner.size()};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_previs_compress_psg(const uint8_t* data, size_t size, uint8_t** out_csg, size_t* out_size,
                                           size_t* out_rows, size_t* out_chunks) {
  clear_error();
  if (out_csg != nullptr)
    *out_csg = nullptr;
  if (out_size != nullptr)
    *out_size = 0;
  if (!radicle_c_detail::all_present(data, out_csg, out_size, out_rows, out_chunks)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data, out_csg, out_size, out_rows and out_chunks are required");
  }
  *out_rows = 0;
  *out_chunks = 0;
  return guard_exceptions("unknown exception while compressing a PSG file", [&]() -> radicle_status {
    const std::span<const std::byte> psg{reinterpret_cast<const std::byte*>(data), size};
    const auto csg = fo4::previs::compress_psg(psg);
    *out_rows = fo4::previs::parse_psg(psg).rows.size();
    *out_chunks = fo4::previs::parse_csg(csg).chunks.size();
    return copy_out_bytes(std::span<const std::byte>(csg), out_csg, out_size);
  });
}

radicle_status radicle_previs_report_summary(const radicle_previs_report* report, radicle_previs_summary* out_summary) {
  clear_error();
  if (out_summary == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_summary is null");
  const auto status = check_report(report);
  if (status != RADICLE_STATUS_OK) return status;
  *out_summary = radicle_previs_summary{
      report->cells.size(),        report->broken,
      report->outdated,            report->skipped,
      report->summary.cdx_files,   report->summary.cdx_rows,
      report->summary.csg_files,   report->summary.csg_rows,
      report->summary.csg_chunks,  report->summary.tome_files,
      report->summary.oc_nif_files, report->summary.problems.size()};
  return RADICLE_STATUS_OK;
}

size_t radicle_previs_report_cell_count(const radicle_previs_report* report) {
  return report == nullptr ? 0 : report->cells.size();
}

radicle_status radicle_previs_report_cell(const radicle_previs_report* report,  size_t index, 
    radicle_previs_cell* out_cell) {
  clear_error();
  if (out_cell == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_cell is null");
  const auto status = check_cell_index(report, index);
  if (status != RADICLE_STATUS_OK) return status;
  const auto& cell = report->cells[index];
  *out_cell = radicle_previs_cell{
      to_c_form_key(cell.cell),   cell.plugin,
      cell.status.broken ? 1 : 0, cell.status.outdated ? 1 : 0,
      cell.status.skip_unsupported ? 1 : 0, cell.status.issues.size(),
      cell.status.outdated_issues.size(),   cell.status.skips.size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_previs_report_issue(const radicle_previs_report* report,  size_t cell_index, 
    size_t issue_index,  int32_t* out_code,  const char** out_detail) {
  clear_error();
  if (out_code == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_code is null");
  const auto status = check_cell_index(report, cell_index);
  if (status != RADICLE_STATUS_OK) return status;
  const auto& issues = report->cells[cell_index].status.issues;
  if (issue_index >= issues.size()) return fail(RADICLE_STATUS_NOT_FOUND, "previs issue index is outside the cell");
  *out_code = static_cast<int32_t>(issues[issue_index].code);
  if (out_detail != nullptr) *out_detail = issues[issue_index].detail.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_previs_report_outdated_issue(const radicle_previs_report* report,  size_t cell_index, 
    size_t issue_index,  int32_t* out_code,  const char** out_detail) {
  clear_error();
  if (out_code == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_code is null");
  const auto status = check_cell_index(report, cell_index);
  if (status != RADICLE_STATUS_OK) return status;
  const auto& issues = report->cells[cell_index].status.outdated_issues;
  if (issue_index >= issues.size()) return fail(RADICLE_STATUS_NOT_FOUND, "previs outdated issue index is outside the cell");
  *out_code = static_cast<int32_t>(issues[issue_index].code);
  if (out_detail != nullptr) *out_detail = issues[issue_index].detail.c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_previs_report_skip(const radicle_previs_report* report,  size_t cell_index,  size_t skip_index, 
    const char** out_detail) {
  clear_error();
  if (out_detail == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_detail is null");
  const auto status = check_cell_index(report, cell_index);
  if (status != RADICLE_STATUS_OK) return status;
  const auto& skips = report->cells[cell_index].status.skips;
  if (skip_index >= skips.size()) return fail(RADICLE_STATUS_NOT_FOUND, "previs skip index is outside the cell");
  *out_detail = skips[skip_index].c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_previs_report_problem(const radicle_previs_report* report,  size_t index, 
    const char** out_detail) {
  clear_error();
  if (out_detail == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_detail is null");
  const auto status = check_report(report);
  if (status != RADICLE_STATUS_OK) return status;
  if (index >= report->summary.problems.size()) return fail(RADICLE_STATUS_NOT_FOUND, "previs problem index is outside the report");
  *out_detail = report->summary.problems[index].c_str();
  return RADICLE_STATUS_OK;
}

const char* radicle_previs_issue_name(int32_t code) {
  // Range invariant: an out-of-range code must not wrap to a real enumerator and report its name.
  if (code < 0 || code >= fo4::previs::k_previs_issue_count) return "unknown";
  return fo4::previs::to_string(static_cast<fo4::previs::PrevisIssue>(code)).data();
}

}  // extern "C"
