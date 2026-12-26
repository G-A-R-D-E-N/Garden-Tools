#include "c_api_forms_internal.hpp"
#include "fo4/c_api_terrain.h"
#include "fo4/environment/terrain.hpp"
#include "fo4/forms/land_edit.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/land/height_image.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <new>

namespace {

using namespace radicle_c_forms_detail;
namespace env = fo4::env;
namespace land = fo4::land;
using nlohmann::json;

constexpr std::uintmax_t k_file_limit = 256ull * 1024ull * 1024ull;
constexpr std::size_t k_listed_cells = 200;
constexpr std::uint64_t k_max_image_samples = 8193ull * 8193ull;
constexpr const char* k_sidecar_suffix = ".heightmap.json";

struct Refusal {
  radicle_status status;
  std::string message;
};

struct Settings {
  std::optional<std::int32_t> min_x, min_y, max_x, max_y;
  std::optional<float> offset, scale;
  std::optional<land::HeightImageFormat> format;
  std::uint32_t raw_width{0};
};

template <class T>
std::optional<T> given(int32_t has, T value) {
  if (has == 0) return std::nullopt;
  return value;
}

Settings settings_from(const radicle_heightmap_options* options) {
  Settings settings;
  if (options == nullptr) return settings;
  settings.min_x = given(options->has_min_x, options->min_x);
  settings.min_y = given(options->has_min_y, options->min_y);
  settings.max_x = given(options->has_max_x, options->max_x);
  settings.max_y = given(options->has_max_y, options->max_y);
  settings.offset = given(options->has_offset, options->offset);
  settings.scale = given(options->has_scale, options->scale);
  settings.raw_width = options->raw_width;
  if (options->format == RADICLE_HEIGHTMAP_FORMAT_RAW) settings.format = land::HeightImageFormat::raw16;
  else if (options->format == RADICLE_HEIGHTMAP_FORMAT_PNG) settings.format = land::HeightImageFormat::png16;
  else if (options->format != RADICLE_HEIGHTMAP_FORMAT_AUTO) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "the heightmap format is unknown"};
  for (const auto& value : {settings.offset, settings.scale}) {
    if (value && !std::isfinite(*value)) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "offset and scale must be finite numbers"};
  }
  if (settings.scale && *settings.scale <= 0.0f) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "scale must be greater than 0"};
  return settings;
}

void fill_missing(Settings& settings, const Settings& fallback) {
  if (!settings.min_x) settings.min_x = fallback.min_x;
  if (!settings.min_y) settings.min_y = fallback.min_y;
  if (!settings.max_x) settings.max_x = fallback.max_x;
  if (!settings.max_y) settings.max_y = fallback.max_y;
  if (!settings.offset) settings.offset = fallback.offset;
  if (!settings.scale) settings.scale = fallback.scale;
  if (settings.raw_width == 0) settings.raw_width = fallback.raw_width;
}

std::filesystem::path sidecar_path(const std::filesystem::path& image) {
  auto text = image.native();
  text += std::filesystem::path(k_sidecar_suffix).native();
  return std::filesystem::path(text);
}

std::optional<std::vector<std::uint8_t>> read_limited(const std::filesystem::path& path) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(path, error)) return std::nullopt;
  const auto size = std::filesystem::file_size(path, error);
  if (error || size > k_file_limit) return std::nullopt;
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  if (size > 0) in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
  if (!in) return std::nullopt;
  return bytes;
}

std::optional<std::int32_t> grid_value(const json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_number_integer()) return std::nullopt;
  const auto value = found->get<std::int64_t>();
  if (value < -1'000'000 || value > 1'000'000) return std::nullopt;
  return static_cast<std::int32_t>(value);
}

std::optional<float> number_value(const json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || !found->is_number()) return std::nullopt;
  const auto value = found->get<double>();
  if (!std::isfinite(value) || std::abs(value) > 1.0e9) return std::nullopt;
  return static_cast<float>(value);
}

std::optional<Settings> read_sidecar(const std::filesystem::path& image, std::string& worldspace) {
  const auto bytes = read_limited(sidecar_path(image));
  if (!bytes || bytes->size() > 64 * 1024) return std::nullopt;
  try {
    const auto parsed = json::parse(bytes->begin(), bytes->end());
    if (!parsed.is_object()) return std::nullopt;
    worldspace = parsed.value("worldspace", std::string());
    Settings settings;
    settings.min_x = grid_value(parsed, "minX");
    settings.min_y = grid_value(parsed, "minY");
    settings.max_x = grid_value(parsed, "maxX");
    settings.max_y = grid_value(parsed, "maxY");
    settings.offset = number_value(parsed, "offset");
    settings.scale = number_value(parsed, "scale");
    if (settings.scale && *settings.scale <= 0.0f) settings.scale.reset();
    if (const auto width = grid_value(parsed, "width"); width && *width > 0) settings.raw_width = static_cast<std::uint32_t>(*width);
    const auto format = parsed.value("format", std::string());
    if (format == "png") settings.format = land::HeightImageFormat::png16;
    else if (format == "raw") settings.format = land::HeightImageFormat::raw16;
    return settings;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

const char* format_name(land::HeightImageFormat format) {
  return format == land::HeightImageFormat::png16 ? "png" : "raw";
}

json range_json(const env::HeightmapCellRange& range) {
  return {{"minX", range.min_x}, {"minY", range.min_y}, {"maxX", range.max_x}, {"maxY", range.max_y}};
}

void write_bytes(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
  std::error_code error;
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), error);
  fo4::io::write_file_atomic(path, std::as_bytes(bytes));
}

bool restore_file(const std::filesystem::path& target, const std::optional<std::vector<std::uint8_t>>& previous, bool had_file) {
  try {
    if (previous) write_bytes(target, *previous);
    else if (!had_file) std::filesystem::remove(target);
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

template <class Fn>
radicle_status heightmap_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const Refusal& refusal) {
      return fail(refusal.status, refusal.message.c_str());
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::filesystem::filesystem_error& error) {
      return fail_exception(RADICLE_STATUS_IO_ERROR, error);
    }
  });
}

void fill_origin(Settings& settings, const radicle_env* env_handle, const fo4::FormKey& world) {
  if (settings.min_x && settings.min_y) return;
  const auto bounds = env::worldspace_cell_range(env_handle->value, world);
  if (!bounds) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "give min_x and min_y, the cell at the image's south-west corner"};
  if (!settings.min_x) settings.min_x = bounds->min_x;
  if (!settings.min_y) settings.min_y = bounds->min_y;
}

land::HeightImageFormat import_format(const Settings& settings, const std::optional<Settings>& sidecar, const char* path) {
  if (settings.format) return *settings.format;
  if (sidecar && sidecar->format) return *sidecar->format;
  const auto format = land::height_image_format_for(path);
  if (!format) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "use a .png, .raw or .r16 file name, or set the format"};
  return *format;
}

json changed_cells_json(const env::HeightmapImportPlan& plan, float& largest) {
  json cells = json::array();
  for (const auto& cell : plan.changed) {
    largest = std::max(largest, cell.largest_change);
    if (cells.size() < k_listed_cells) {
      cells.push_back({{"gridX", cell.grid_x}, {"gridY", cell.grid_y}, {"formKey", cell.cell.to_string()},
                       {"largestChange", cell.largest_change}});
    }
  }
  return cells;
}

const char* land_error(fo4::forms::LandEditStatus status) {
  using Status = fo4::forms::LandEditStatus;
  switch (status) {
    case Status::cell_missing: return "CellNotFound";
    case Status::cell_deleted: return "CellDeleted";
    case Status::not_a_cell: return "CellLandNotACell";
    case Status::land_missing: return "CellLandMissing";
    case Status::malformed: return "CellLandMalformed";
    case Status::invalid_value: return "CellLandInvalid";
    default: return "CellLandWriteFailed";
  }
}

void apply_import(radicle_plugin* patch, const radicle_env* env_handle, const env::HeightmapImportPlan& plan, json& report) {
  std::vector<fo4::forms::LandHeightsEdit> edits;
  edits.reserve(plan.changed.size());
  for (const auto& cell : plan.changed) edits.push_back({cell.cell, cell.heights});
  const auto results = fo4::forms::edit_land_heights_batch(patch->value, env_handle->value, edits);
  std::size_t edited = 0;
  std::size_t neighbours = 0;
  json skipped = json::array();
  for (std::size_t i = 0; i < results.size(); ++i) {
    const auto& cell = plan.changed[i];
    const auto& result = results[i];
    if (result.status != fo4::forms::LandEditStatus::edited) {
      skipped.push_back({{"gridX", cell.grid_x}, {"gridY", cell.grid_y}, {"formKey", cell.cell.to_string()},
                         {"error", land_error(result.status)}});
      continue;
    }
    ++edited;
    neighbours += result.neighbours_updated;
  }
  report["applied"] = edited > 0;
  report["editedCells"] = edited;
  report["neighboursUpdated"] = neighbours;
  report["skipped"] = std::move(skipped);
}

}  // namespace

static_assert(RADICLE_HEIGHTMAP_FORMAT_PNG == 2);

extern "C" {

radicle_status radicle_env_export_world_heightmap(const radicle_env* env_handle, radicle_form_key world,
                                                  const char* path, const radicle_heightmap_options* options,
                                                  char** out_report_json) try {
  clear_error();
  if (out_report_json != nullptr) *out_report_json = nullptr;
  const auto world_key = to_form_key(world);
  if (!all_present(env_handle, path, out_report_json) || !world_key || *path == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, a valid worldspace key, path and out_report_json are required");
  }
  return heightmap_guarded("unknown exception while exporting a heightmap", [&] {
    const auto settings = settings_from(options);
    const auto target = utf8_path(path);
    const auto format = settings.format ? settings.format : land::height_image_format_for(path);
    if (!format) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "use a .png, .raw or .r16 file name, or set the format"};
    env::HeightmapCellRange range;
    if (settings.min_x || settings.min_y || settings.max_x || settings.max_y) {
      if (!settings.min_x || !settings.min_y || !settings.max_x || !settings.max_y) {
        throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "give all of min_x, min_y, max_x and max_y, or none to use the worldspace bounds"};
      }
      range = {*settings.min_x, *settings.min_y, *settings.max_x, *settings.max_y};
    } else {
      const auto bounds = env::worldspace_cell_range(env_handle->value, *world_key);
      if (!bounds) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "the worldspace has no object bounds; give the cell range"};
      range = *bounds;
    }
    if (!env::heightmap_range_valid(range)) {
      throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "the cell range must run from min to max with at most 256 cells on each side"};
    }
    std::optional<env::HeightmapScale> scale;
    if (settings.offset) {
      scale = env::HeightmapScale{*settings.offset, settings.scale.value_or(8.0f)};
    } else if (settings.scale) {
      const auto measured = env::export_world_heightmap(env_handle->value, *world_key, range);
      scale = env::HeightmapScale{std::floor(measured.lowest), *settings.scale};
    }
    const auto exported = env::export_world_heightmap(env_handle->value, *world_key, range, scale);
    if (exported.cells_with_land == 0) throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "no cell in that range has landscape heights"};
    const json sidecar{{"worldspace", world_key->to_string()}, {"minX", range.min_x}, {"minY", range.min_y},
                       {"maxX", range.max_x}, {"maxY", range.max_y}, {"offset", exported.scale.offset},
                       {"scale", exported.scale.scale}, {"format", format_name(*format)},
                       {"width", exported.image.width}, {"height", exported.image.height}};
    const auto sidecar_text = sidecar.dump(2);
    const auto settings_path = sidecar_path(target);
    const auto previous_settings = read_limited(settings_path);
    const auto had_settings = std::filesystem::exists(settings_path);
    write_bytes(settings_path, std::span(reinterpret_cast<const std::uint8_t*>(sidecar_text.data()), sidecar_text.size()));
    try {
      write_bytes(target, land::encode_height_image(exported.image, *format));
    } catch (...) {
      restore_file(settings_path, previous_settings, had_settings);
      throw;
    }
    const json report{{"worldspace", world_key->to_string()}, {"path", path},
                      {"settingsPath", std::string(path) + k_sidecar_suffix}, {"format", format_name(*format)},
                      {"width", exported.image.width}, {"height", exported.image.height}, {"range", range_json(range)},
                      {"offset", exported.scale.offset}, {"scale", exported.scale.scale},
                      {"cellsWithLand", exported.cells_with_land}, {"cellsWithoutLand", exported.cells_without_land},
                      {"malformedCells", exported.malformed_cells}, {"clippedSamples", exported.clipped_samples},
                      {"lowest", exported.lowest}, {"highest", exported.highest}};
    return copy_out_string(report.dump(), out_report_json);
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

radicle_status radicle_plugin_import_world_heightmap(radicle_plugin* patch, const radicle_env* env_handle,
                                                     radicle_form_key world, const char* path,
                                                     const radicle_heightmap_options* options, int32_t apply,
                                                     char** out_report_json) try {
  clear_error();
  if (out_report_json != nullptr) *out_report_json = nullptr;
  const auto world_key = to_form_key(world);
  if (!all_present(patch, env_handle, path, out_report_json) || !world_key || *path == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, a valid worldspace key, path and out_report_json are required");
  }
  return heightmap_guarded("unknown exception while importing a heightmap", [&] {
    auto settings = settings_from(options);
    const auto source = utf8_path(path);
    std::string sidecar_world;
    const auto sidecar = read_sidecar(source, sidecar_world);
    if (sidecar) fill_missing(settings, *sidecar);
    const auto format = import_format(settings, sidecar, path);
    if (!settings.offset) {
      throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "give the offset the image was exported with, or keep its .heightmap.json settings file beside it"};
    }
    const auto bytes = read_limited(source);
    if (!bytes) throw Refusal{RADICLE_STATUS_IO_ERROR, "cannot read the image file"};
    const auto decoded = land::decode_height_image(*bytes, format, settings.raw_width, k_max_image_samples);
    if (!decoded.image) throw Refusal{RADICLE_STATUS_PARSE_ERROR, decoded.error};
    const auto& image = *decoded.image;
    const env::HeightmapScale scale{*settings.offset, settings.scale.value_or(8.0f)};
    if (!sidecar_world.empty() && sidecar_world != world_key->to_string()) {
      throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "the image was exported from " + sidecar_world + ", not " + world_key->to_string()};
    }
    fill_origin(settings, env_handle, *world_key);
    const auto range = env::heightmap_range_for_image(image.width, image.height, *settings.min_x, *settings.min_y);
    if (!range || !env::heightmap_range_valid(*range)) {
      throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, "each side of the image must be 32 samples per cell plus 1, with at most 256 cells"};
    }
    const auto plan = env::plan_world_heightmap_import(env_handle->value, *world_key, image, *settings.min_x, *settings.min_y, scale);
    float largest = 0.0f;
    auto cells = changed_cells_json(plan, largest);
    json report{{"worldspace", world_key->to_string()}, {"plugin", std::string(patch->value.key.filename())}, {"path", path},
                {"editedCells", 0}, {"neighboursUpdated", 0}, {"skipped", json::array()},
                {"format", format_name(format)}, {"usedSettingsFile", sidecar.has_value()},
                {"range", range_json(plan.range)}, {"offset", scale.offset}, {"scale", scale.scale},
                {"changedCells", plan.changed.size()}, {"unchangedCells", plan.unchanged},
                {"cellsWithoutLand", plan.without_land}, {"malformedCells", plan.malformed},
                {"largestChange", largest}, {"cells", std::move(cells)}, {"applied", false}};
    if (apply != 0 && !plan.changed.empty()) apply_import(patch, env_handle, plan, report);
    return copy_out_string(report.dump(), out_report_json);
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

}  // extern "C"
