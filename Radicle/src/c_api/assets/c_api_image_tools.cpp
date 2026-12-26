#include "fo4/c_api_image_tools.h"

#include "../core/c_api_internal.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/texture/dds.hpp"
#include "fo4/texture/image.hpp"
#include "fo4/texture/palette.hpp"
#include "fo4/texture/png.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace radicle_c_detail;
namespace texture = fo4::texture;

constexpr std::uintmax_t k_max_image_file = 384ull * 1024 * 1024;

std::string hex_colour(const std::array<std::uint8_t, 3>& rgb) {
  char text[8];
  std::snprintf(text, sizeof(text), "#%02x%02x%02x", rgb[0], rgb[1], rgb[2]);
  return text;
}

std::array<std::uint8_t, 3> parse_colour(const std::string& text) {
  const auto digit = [&](std::size_t at) {
    const char c = text[at];
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    throw std::invalid_argument("a colour must be #rrggbb");
  };
  if (text.size() != 7 || text[0] != '#') throw std::invalid_argument("a colour must be #rrggbb");
  return {static_cast<std::uint8_t>(digit(1) * 16 + digit(2)), static_cast<std::uint8_t>(digit(3) * 16 + digit(4)),
          static_cast<std::uint8_t>(digit(5) * 16 + digit(6))};
}

nlohmann::json parse_request(const char* request_json) {
  auto request = nlohmann::json::parse(request_json, nullptr, false);
  if (!request.is_object()) throw std::invalid_argument("request_json must be a JSON object");
  return request;
}

std::string dump(const nlohmann::json& value) {
  return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string format_name(std::uint8_t dxgi) {
  if (dxgi == 0) return "PNG";
  const auto format = texture::lookup_format(dxgi);
  return format ? std::string(format->name) : "24-bit";
}

bool is_srgb_format(std::uint8_t dxgi) {
  return dxgi == 29 || dxgi == 72 || dxgi == 75 || dxgi == 78 || dxgi == 91 || dxgi == 93 || dxgi == 99;
}

std::uint8_t requested_format(const std::string& name, std::uint8_t source_dxgi, const texture::RgbaImage& image) {
  const bool srgb = is_srgb_format(source_dxgi);
  if (name == "rgba8") return srgb ? 29 : 28;
  if (name == "bc1") return srgb ? 72 : 71;
  if (name == "bc3") return srgb ? 78 : 77;
  if (name == "bc4") return 80;
  if (name == "bc5") return 83;
  if (name == "bc7") return srgb ? 99 : 98;
  if (name != "auto") throw std::invalid_argument("unknown texture format: " + name);
  const auto matched = texture::matching_output_format(source_dxgi, texture::is_opaque(image));
  if (matched == 0) {
    throw texture::dds_error{"UnsupportedFormat",
                             "DDS: " + format_name(source_dxgi) + " cannot be rewritten without losing data; pick a format."};
  }
  return matched;
}

texture::ResizeFilter requested_filter(const std::string& name) {
  if (name == "nearest") return texture::ResizeFilter::nearest;
  if (name == "box") return texture::ResizeFilter::box;
  if (name == "bilinear") return texture::ResizeFilter::bilinear;
  if (name == "lanczos") return texture::ResizeFilter::lanczos;
  throw std::invalid_argument("unknown resize filter: " + name);
}

std::uint32_t scaled_side(std::uint32_t side, double scale) {
  const double scaled = std::max(1.0, std::round(side * scale));
  if (scaled > 16384.0) throw std::invalid_argument("a resized side would be over 16384");
  return static_cast<std::uint32_t>(scaled);
}

texture::RgbaImage fit_within(const texture::RgbaImage& image, std::uint32_t max_side, texture::ResizeFilter filter) {
  const auto longest = std::max(image.width, image.height);
  if (longest <= max_side) return image;
  const double scale = static_cast<double>(max_side) / longest;
  return texture::resize_image(image, scaled_side(image.width, scale), scaled_side(image.height, scale), filter);
}

std::uint32_t side_value(const nlohmann::json& request, const char* key) {
  const auto value = request.value(key, std::int64_t{0});
  if (value < 0 || value > 16384) throw std::invalid_argument(std::string(key) + " must be between 0 and 16384");
  return static_cast<std::uint32_t>(value);
}

radicle_status emit(const std::vector<std::uint8_t>& bytes, const nlohmann::json& info, uint8_t** out_bytes,
                    size_t* out_size, char** out_info_json) {
  const auto status = copy_out_bytes(std::span<const std::uint8_t>(bytes), out_bytes, out_size);
  if (status != RADICLE_STATUS_OK) return status;
  const auto text = copy_out_string(dump(info), out_info_json);
  if (text != RADICLE_STATUS_OK) {
    radicle_free_bytes(*out_bytes);
    zero_outs(out_bytes, out_size);
  }
  return text;
}

radicle_status process_image(std::span<const std::uint8_t> bytes, const char* request_json, uint8_t** out_bytes,
                             size_t* out_size, char** out_info_json) {
  const auto request = parse_request(request_json);
  const auto source = texture::load_image(bytes);
  const auto filter = requested_filter(request.value("filter", std::string("lanczos")));
  const auto max_side = side_value(request, "max_side");
  auto width = side_value(request, "width");
  auto height = side_value(request, "height");
  const auto source_width = source.image.width;
  const auto source_height = source.image.height;

  if (max_side != 0) {
    const double scale = static_cast<double>(max_side) / std::max(source_width, source_height);
    width = scaled_side(source_width, scale);
    height = scaled_side(source_height, scale);
  } else if (width != 0 && height == 0) {
    height = scaled_side(source_height, static_cast<double>(width) / source_width);
  } else if (height != 0 && width == 0) {
    width = scaled_side(source_width, static_cast<double>(height) / source_height);
  } else if (width == 0) {
    width = source_width;
    height = source_height;
  }

  nlohmann::json info{{"source_width", source_width},
                      {"source_height", source_height},
                      {"source_format", format_name(source.dxgi)},
                      {"source_dxgi", source.dxgi},
                      {"source_mips", source.mip_count},
                      {"width", width},
                      {"height", height},
                      {"skipped", false},
                      {"warnings", nlohmann::json::array()}};
  if (request.value("no_upscale", false) && (width > source_width || height > source_height)) {
    info["skipped"] = true;
    return emit({}, info, out_bytes, out_size, out_info_json);
  }

  auto image = texture::resize_image(source.image, width, height, filter);
  const auto colours = request.value("colours", std::int64_t{0});
  if (colours != 0) {
    if (colours < 2 || colours > 256) throw std::invalid_argument("colours must be between 2 and 256");
    info["colours_before"] = texture::count_colours(image);
    image = texture::quantize_image(image, static_cast<unsigned>(colours));
    info["colours_after"] = texture::count_colours(image);
  }

  const auto container = request.value("container", std::string(source.dxgi == 0 ? "png" : "dds"));
  if (container == "png") {
    info["format"] = "PNG";
    info["mips"] = 1;
    return emit(texture::encode_png_rgba(image.pixels, image.width, image.height), info, out_bytes, out_size,
                out_info_json);
  }
  if (container != "dds") throw std::invalid_argument("container must be dds or png");

  const auto requested = request.value("format", std::string("auto"));
  const auto like = request.value("like_dxgi", static_cast<int>(source.dxgi));
  if (like < 0 || like > 255) throw std::invalid_argument("like_dxgi must be a DXGI format number");
  const auto basis = static_cast<std::uint8_t>(like);
  const auto format = requested_format(requested, basis, image);
  const bool mips = request.value("mips", true);
  const bool cutout = requested == "auto" && (basis == 71 || basis == 72);
  const auto file = texture::write_dds(image, format, mips, cutout);
  info["format"] = format_name(format);
  info["mips"] = texture::read_dds(file).mip_count;
  const bool blocks = format != 28 && format != 29;
  if (blocks && (image.width % 4 != 0 || image.height % 4 != 0)) {
    info["warnings"].push_back("block-compressed size is not a multiple of 4");
  }
  if (blocks && colours != 0) {
    info["warnings"].push_back("block compression blends colours, so the DDS can hold more than the requested count");
  }
  return emit(file, info, out_bytes, out_size, out_info_json);
}

texture::PaletteSettings palette_settings(const nlohmann::json& request) {
  texture::PaletteSettings settings;
  settings.manual = request.value("manual", false);
  const auto style = request.value("gradient_style", std::string("shaded"));
  if (style == "banded") {
    settings.style = texture::GradientStyle::banded;
  } else if (style == "smooth") {
    settings.style = texture::GradientStyle::smooth;
  } else if (style != "shaded") {
    throw std::invalid_argument("gradient_style must be shaded, banded or smooth");
  }
  const auto zones = request.value("zones", std::int64_t{4});
  if (zones < 1 || zones > 16) throw std::invalid_argument("zones must be between 1 and 16");
  settings.zones = static_cast<unsigned>(zones);
  settings.merge = request.value("merge", 0.0);
  settings.gradient_width = side_value(request, "gradient_width");
  if (settings.gradient_width == 0) settings.gradient_width = 256;
  settings.row_height = side_value(request, "row_height");
  if (settings.row_height == 0) settings.row_height = 4;
  for (const auto& item : request.value("edits", nlohmann::json::array())) {
    texture::PaletteEdit edit;
    const auto op = item.value("op", std::string());
    if (op == "brush") {
      edit.kind = texture::PaletteEdit::Kind::brush;
    } else if (op == "flood") {
      edit.kind = texture::PaletteEdit::Kind::flood;
    } else if (op == "erase") {
      edit.kind = texture::PaletteEdit::Kind::erase;
    } else {
      throw std::invalid_argument("a zone edit op must be brush, flood or erase");
    }
    const auto zone = item.value("zone", std::int64_t{0});
    if (zone < 0 || zone > 15) throw std::invalid_argument("a zone id must be between 0 and 15");
    edit.zone = static_cast<std::uint8_t>(zone);
    edit.x = item.value("x", 0.0);
    edit.y = item.value("y", 0.0);
    edit.radius = item.value("radius", 0.0);
    edit.tolerance = item.value("tolerance", 0.0);
    settings.edits.push_back(edit);
  }
  for (const auto& item : request.value("variants", nlohmann::json::array())) {
    texture::PaletteVariant variant;
    variant.name = item.value("name", std::string());
    const auto colours = item.value("colours", nlohmann::json::array());
    for (std::size_t i = 0; i < colours.size() && i < variant.colours.size(); ++i) {
      if (colours[i].is_string()) variant.colours[i] = parse_colour(colours[i].get<std::string>());
    }
    settings.variants.push_back(std::move(variant));
  }
  return settings;
}

radicle_status build_palette(std::span<const std::uint8_t> bytes, const char* request_json, uint8_t** out_bytes,
                             size_t* out_size, char** out_info_json) {
  const auto request = parse_request(request_json);
  const auto source = texture::load_image(bytes);
  const auto settings = palette_settings(request);
  const auto textures = texture::generate_palette(source.image, settings);

  const auto remap_name = request.value("remap_format", std::string("rgba8"));
  const auto gradient_name = request.value("gradient_format", std::string("rgba8"));
  constexpr std::uint8_t linear = 0;
  const auto remap_format = requested_format(remap_name, linear, textures.remap);
  const auto gradient_format = requested_format(gradient_name, linear, textures.gradient);

  std::vector<std::uint8_t> blob;
  nlohmann::json parts = nlohmann::json::array();
  const auto append = [&](const std::string& name, const std::vector<std::uint8_t>& file) {
    parts.push_back({{"name", name}, {"offset", blob.size()}, {"size", file.size()}});
    blob.insert(blob.end(), file.begin(), file.end());
  };
  append("remap", texture::write_dds(textures.remap, remap_format, true, false));
  append("gradient", texture::write_dds(textures.gradient, gradient_format, false, false));

  const auto preview = side_value(request, "preview_size");
  if (preview != 0) {
    const auto png = [](const texture::RgbaImage& image) {
      return texture::encode_png_rgba(image.pixels, image.width, image.height);
    };
    append("preview_source", png(fit_within(source.image, preview, texture::ResizeFilter::box)));
    append("preview_zones", png(fit_within(textures.zone_map, preview, texture::ResizeFilter::nearest)));
    const auto remap = fit_within(textures.remap, preview, texture::ResizeFilter::nearest);
    for (std::size_t i = 0; i < textures.scales.size(); ++i) {
      append("preview_variant_" + std::to_string(i),
             png(texture::apply_palette(remap, textures.gradient, textures.scales[i])));
    }
  }

  nlohmann::json zones = nlohmann::json::array();
  for (const auto& zone : textures.zones) {
    zones.push_back({{"id", zone.id},
                     {"colour", hex_colour(zone.colour)},
                     {"display", hex_colour(texture::zone_display_colour(zone.id))},
                     {"pixels", zone.pixels},
                     {"first_index", zone.first_index},
                     {"last_index", zone.last_index}});
  }
  nlohmann::json variants = nlohmann::json::array();
  for (std::size_t i = 0; i < textures.scales.size(); ++i) {
    variants.push_back({{"name", textures.variant_names[i]}, {"scale", textures.scales[i]}});
  }
  const nlohmann::json info{{"width", source.image.width},
                            {"height", source.image.height},
                            {"parts", std::move(parts)},
                            {"zones", std::move(zones)},
                            {"variants", std::move(variants)},
                            {"remap_format", format_name(remap_format)},
                            {"gradient_format", format_name(gradient_format)}};
  return emit(blob, info, out_bytes, out_size, out_info_json);
}

template <typename Body>
radicle_status run_image_call(const uint8_t* bytes, size_t size, const char* request_json, uint8_t** out_bytes,
                              size_t* out_size, char** out_info_json, const char* what, Body body) {
  clear_error();
  zero_outs(out_bytes, out_size, out_info_json);
  if (!bytes || size == 0 || !request_json || !out_bytes || !out_size || !out_info_json) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "bytes, size, request_json, out_bytes, out_size and out_info_json are required");
  }
  return guard_exceptions(what, [&]() -> radicle_status {
    try {
      return body(std::span<const std::uint8_t>(bytes, size), request_json, out_bytes, out_size, out_info_json);
    } catch (const fo4::texture::dds_error& error) {
      const bool argument = error.type() == "TooLarge" || error.type() == "UnsupportedFormat";
      return fail(argument ? RADICLE_STATUS_INVALID_ARGUMENT : RADICLE_STATUS_PARSE_ERROR, error.what());
    } catch (const nlohmann::json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

std::vector<std::byte> read_report_file(const std::optional<fo4::archive::Ba2Reader>& archive, const char* path) {
  if (!archive) return fo4::io::read_file_bytes(utf8_path(path), k_max_image_file);
  const auto index = archive->find(path);
  if (!index) throw std::runtime_error("not found in the archive");
  if (archive->entries()[*index].unpacked_size() > k_max_image_file) {
    throw std::runtime_error("archive entry is larger than the image size limit");
  }
  return archive->extract(*index);
}

}  // namespace

radicle_status radicle_image_process(const uint8_t* bytes,
                                     size_t size,
                                     const char* request_json,
                                     uint8_t** out_bytes,
                                     size_t* out_size,
                                     char** out_info_json) {
  return run_image_call(bytes, size, request_json, out_bytes, out_size, out_info_json,
                        "unknown exception while processing an image", process_image);
}

radicle_status radicle_image_palette(const uint8_t* bytes,
                                     size_t size,
                                     const char* request_json,
                                     uint8_t** out_bytes,
                                     size_t* out_size,
                                     char** out_info_json) {
  return run_image_call(bytes, size, request_json, out_bytes, out_size, out_info_json,
                        "unknown exception while building a palette", build_palette);
}

radicle_status radicle_image_colour_report_json(const char* archive_path,
                                                const char* const* paths,
                                                size_t path_count,
                                                uint32_t top,
                                                char** out_json) {
  clear_error();
  zero_outs(out_json);
  if (!paths || path_count == 0 || !out_json || std::any_of(paths, paths + path_count, [](const char* p) { return !p; })) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "paths, path_count and out_json are required");
  }
  return guard_exceptions("unknown exception while counting colours", [&]() -> radicle_status {
    std::optional<fo4::archive::Ba2Reader> archive;
    if (archive_path) archive = fo4::archive::Ba2Reader::open(utf8_path(archive_path));
    texture::ColourTally tally;
    std::size_t files = 0;
    nlohmann::json failed = nlohmann::json::array();
    for (std::size_t i = 0; i < path_count; ++i) {
      try {
        const auto bytes = read_report_file(archive, paths[i]);
        tally.add(texture::load_image({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}).image);
        ++files;
      } catch (const std::bad_alloc&) {
        throw;
      } catch (const std::exception& error) {
        failed.push_back({{"path", paths[i]}, {"error", error.what()}});
      }
    }
    const auto report = tally.report(top);
    nlohmann::json colours = nlohmann::json::array();
    for (const auto& colour : report.top) {
      colours.push_back({{"colour", hex_colour(colour.rgb)},
                         {"pixels", colour.pixels},
                         {"percent", 100.0 * static_cast<double>(colour.pixels) / static_cast<double>(report.pixels)}});
    }
    const nlohmann::json out{{"files", files},
                             {"failed", std::move(failed)},
                             {"pixels", report.pixels},
                             {"unique_colours", report.unique_colours},
                             {"transparent_pixels", report.transparent_pixels},
                             {"translucent_pixels", report.translucent_pixels},
                             {"average", hex_colour(report.average)},
                             {"top", std::move(colours)}};
    return copy_out_string(dump(out), out_json);
  });
}
