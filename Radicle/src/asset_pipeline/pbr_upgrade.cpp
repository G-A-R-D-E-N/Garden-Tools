#include "pbr_upgrade_internal.hpp"

#include "asset_file_read.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/texture/dds.hpp"
#include "fo4/texture/dds_mips.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fo4::archive::pbr {
namespace {

namespace fs = std::filesystem;

constexpr float k_metal_smoothness = 0.32F;
constexpr float k_other_smoothness = 0.26F;
constexpr std::uint8_t k_rgba8 = 28;
constexpr std::uint8_t k_bc1 = 71;
constexpr std::uint8_t k_bc1_srgb = 72;
constexpr std::uint8_t k_bc3 = 77;
constexpr std::uint8_t k_bc4 = 80;
constexpr std::uint32_t k_constant_side = 4;
constexpr std::size_t k_constant_pixels = 16;
constexpr std::string_view k_shared_folder = "pbrupgrade/";

struct Image {
  std::vector<std::uint8_t> pixels;
  std::uint32_t width{0};
  std::uint32_t height{0};
};

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

std::span<const std::uint8_t> as_u8(const std::vector<std::byte>& bytes) {
  return {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};
}

std::vector<std::byte> to_bytes(std::span<const std::uint8_t> bytes) {
  const auto view = std::as_bytes(bytes);
  return {view.begin(), view.end()};
}

std::string stem_of(std::string_view texture) {
  const auto name = lower(texture);
  for (const std::string_view suffix : {"_s.dds", "_d.dds", ".dds"}) {
    if (name.size() > suffix.size() && name.ends_with(suffix)) {
      return std::string(texture.substr(0, texture.size() - suffix.size()));
    }
  }
  return std::string(texture);
}

std::string required_texture_path(std::string_view texture) {
  auto path = rooted_data_path(texture, "textures");
  if (!path) throw std::runtime_error("texture path leaves the Data folder: " + std::string(texture));
  return *path;
}

std::vector<std::byte> required_bytes(const Planner& planner, std::size_t folder, const std::string& path) {
  auto bytes = planner.read(folder, path);
  if (!bytes) throw std::runtime_error("missing " + path);
  return std::move(*bytes);
}

Image decode(const Planner& planner, std::size_t folder, const std::string& path) {
  const auto bytes = required_bytes(planner, folder, path);
  Image image;
  image.pixels = texture::decode_dds_rgba(as_u8(bytes), 0, false, image.width, image.height);
  return image;
}

std::vector<std::uint8_t> decode_cube(const std::vector<std::byte>& bytes) {
  const auto view = as_u8(bytes);
  const auto faces = texture::read_dds(view).face_count();
  std::vector<std::uint8_t> pixels;
  for (int face = 0; face < faces; ++face) {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    const auto decoded =
        texture::decode_dds_rgba(view, static_cast<std::uint32_t>(face), 0, false, width, height);
    pixels.insert(pixels.end(), decoded.begin(), decoded.end());
  }
  return pixels;
}

std::vector<std::byte> encode(const Image& image, std::uint8_t format) {
  const auto source = texture::lookup_format(k_rgba8);
  if (!source) throw std::runtime_error("RGBA8 is not a known DDS format");
  texture::DdsInfo info{};
  info.width = static_cast<int>(image.width);
  info.height = static_cast<int>(image.height);
  info.mip_count = 1;
  info.array_size = 1;
  info.depth = 1;
  info.format = *source;
  auto file = texture::build_dds_header(info);
  file.insert(file.end(), image.pixels.begin(), image.pixels.end());
  return to_bytes(texture::convert_dds(file, format));
}

std::vector<std::byte> produce(const Planner& planner, const TextureJob& job) {
  Image out{{}, k_constant_side, k_constant_side};
  switch (job.kind) {
    case TextureKind::constant_lighting:
      out.pixels = material::pbr_constant_lighting(job.constant, job.translucent);
      break;
    case TextureKind::lighting: {
      const auto spec = decode(planner, job.folder, job.spec);
      out = {material::pbr_lighting_pixels(spec.pixels, job.smoothness, job.translucent), spec.width, spec.height};
      break;
    }
    case TextureKind::constant_reflectance:
      out.pixels = material::pbr_grey_reflectance(std::vector<float>(k_constant_pixels, job.constant));
      break;
    case TextureKind::grey_reflectance: {
      const auto spec = decode(planner, job.folder, job.spec);
      const auto metal = material::pbr_metal_mask(spec.pixels, job.envmap_scale);
      out = {material::pbr_grey_reflectance(metal), spec.width, spec.height};
      break;
    }
    case TextureKind::tinted_reflectance: {
      auto diffuse = decode(planner, job.folder, job.diffuse);
      std::vector<float> metal(std::size_t{diffuse.width} * diffuse.height, 1.0F);
      if (!job.spec.empty()) {
        const auto spec = decode(planner, job.folder, job.spec);
        metal = material::pbr_metal_mask(spec.pixels, job.envmap_scale);
        diffuse = {material::pbr_resample(diffuse.pixels, diffuse.width, diffuse.height, spec.width, spec.height),
                   spec.width, spec.height};
      }
      out = {material::pbr_tinted_reflectance(metal, job.tint, diffuse.pixels), diffuse.width, diffuse.height};
      break;
    }
  }
  return encode(out, job.format);
}

bool is_shared(std::string_view path) { return lower(path).starts_with("textures/" + std::string(k_shared_folder)); }

bool exists_under(const fs::path& root, const std::string& path) {
  std::error_code ec;
  return fs::exists(root / io::from_utf8(path), ec);
}

bool write_under(const fs::path& root, const std::string& path, std::span<const std::byte> bytes, bool overwrite) {
  const auto relative = io::from_utf8(path);
  const auto folder = io::VerifiedDirectory::open_or_create(root, relative.parent_path());
  return folder.write_file_atomic(relative.filename(), bytes, overwrite);
}

std::vector<fs::path> ba2_in(const fs::path& folder) {
  std::vector<std::pair<std::string, fs::path>> found;
  std::error_code ec;
  for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code entry_error;
    if (!it->is_regular_file(entry_error) || lower(io::utf8(it->path().extension())) != ".ba2") continue;
    found.emplace_back(lower(io::utf8(it->path().filename())), it->path());
  }
  std::ranges::sort(found);
  std::vector<fs::path> out;
  out.reserve(found.size());
  for (auto& item : found) out.push_back(std::move(item.second));
  return out;
}

}  // namespace

std::string lowered_data_path(std::string_view path) {
  auto out = lower(path);
  std::ranges::replace(out, '\\', '/');
  return out;
}

std::optional<std::string> rooted_data_path(std::string_view path, std::string_view root) {
  std::string out(path);
  std::ranges::replace(out, '\\', '/');
  auto name = lower(out);
  if (name.starts_with("data/")) {
    out.erase(0, 5);
    name.erase(0, 5);
  }
  if (out.empty() || out.front() == '/' || out.find(':') != std::string::npos) return std::nullopt;
  if (("/" + out + "/").find("/../") != std::string::npos) return std::nullopt;
  if (!name.starts_with(std::string(root) + "/")) out.insert(0, std::string(root) + "/");
  return out;
}

std::string joined_notes(const std::vector<std::string>& notes) {
  std::string out;
  std::set<std::string> seen;
  for (const auto& note : notes) {
    if (!seen.insert(note).second) continue;
    if (!out.empty()) out += "; ";
    out += note;
  }
  return out;
}

Planner::Planner(const PbrUpgradeRequest& request) : request_(request) {}

std::size_t Planner::folder_of(const fs::path& root) {
  for (std::size_t i = 0; i < folders_.size(); ++i) {
    if (detail::path_is_same(folders_[i].root, root)) return i;
  }
  std::vector<fs::path> roots{root};
  std::vector<fs::path> archives;
  for (const auto& extra : request_.data_folders) {
    if (detail::path_is_same(extra, root)) continue;
    roots.push_back(extra);
    for (auto& archive : ba2_in(extra)) archives.push_back(std::move(archive));
  }
  for (auto& archive : ba2_in(root)) archives.push_back(std::move(archive));
  auto opened = AssetResolver::open_roots(roots, archives, ArchiveFailurePolicy::skip);
  for (const auto& failure : opened.failures) {
    warnings_.push_back(io::utf8(failure.path.filename()) + ": " + failure.message);
  }
  folders_.push_back(Folder{root, std::move(opened.resolver)});
  return folders_.size() - 1;
}

std::optional<std::vector<std::byte>> Planner::read(std::size_t folder, std::string_view data_path) const {
  const auto& assets = folders_.at(folder).assets;
  const auto location = assets.locate(data_path);
  if (!location) return std::nullopt;
  return assets.read(*location);
}

std::string Planner::claim(std::size_t folder, const std::string& base, const std::string& suffix,
                           const std::string& identity) {
  for (std::size_t n = 0;; ++n) {
    auto name = n == 0 ? base + suffix : base + "_u" + std::to_string(n) + suffix;
    const auto path = required_texture_path(name);
    const auto key = lowered_data_path(path);
    if (const auto found = claimed_.find(key); found != claimed_.end()) {
      if (found->second == identity) return name;
      continue;
    }
    if (folders_.at(folder).assets.locate(path)) continue;
    claimed_.emplace(key, identity);
    return name;
  }
}

void Planner::add_job(TextureJob job, SurfaceTextures& out) {
  const auto key = lowered_data_path(job.out);
  out.outputs.push_back(job.out);
  jobs_.try_emplace(key, std::move(job));
}

SurfaceTextures Planner::plan_surface(std::size_t folder, const material::PbrSurface& surface,
                                      std::vector<std::string>& notes) {
  std::string spec_path;
  bool flat = true;
  if (!surface.smooth_spec.empty()) {
    spec_path = required_texture_path(surface.smooth_spec);
    flat = material::pbr_gloss_is_flat(decode(*this, folder, spec_path).pixels);
  }
  const bool metal = material::pbr_is_metal_cube(surface.envmap);
  std::optional<std::array<float, 3>> tint;
  std::string cube_path;
  if (metal) {
    cube_path = required_texture_path(surface.envmap);
    if (const auto cube = read(folder, cube_path)) {
      tint = material::pbr_cube_tint(decode_cube(*cube));
    } else {
      notes.push_back("missing " + cube_path + ": the metal stays grey");
    }
  }
  const std::string tags = std::string(surface.translucent ? "_sss" : "") + (surface.emissive_unmasked ? "_emit" : "");
  const std::string where = std::to_string(folder) + "|" + lowered_data_path(spec_path);
  SurfaceTextures out;

  TextureJob lighting;
  lighting.folder = folder;
  lighting.translucent = surface.translucent;
  lighting.format = surface.emissive_unmasked ? k_bc3 : k_bc1;
  if (flat) {
    lighting.kind = TextureKind::constant_lighting;
    lighting.constant = metal ? k_metal_smoothness : k_other_smoothness;
    out.lighting = std::string(k_shared_folder) + "smooth_" +
                   std::to_string(static_cast<int>(std::lround(lighting.constant * 100.0F))) + tags + "_l.dds";
    notes.push_back(spec_path.empty() ? "no _s texture: constant smoothness" : "flat _s texture: constant smoothness");
  } else {
    lighting.kind = TextureKind::lighting;
    lighting.spec = spec_path;
    lighting.smoothness = surface.smoothness;
    out.lighting = claim(folder, stem_of(surface.smooth_spec), tags + "_l.dds",
                         "l|" + where + "|" + std::to_string(surface.smoothness) + tags);
  }
  lighting.out = required_texture_path(out.lighting);
  add_job(std::move(lighting), out);

  TextureJob reflectance;
  reflectance.folder = folder;
  reflectance.format = k_bc4;
  reflectance.envmap_scale = surface.envmap_scale;
  if (!metal) {
    reflectance.kind = TextureKind::constant_reflectance;
    out.reflectance = std::string(k_shared_folder) + "dielectric_r.dds";
  } else if (spec_path.empty() && !tint) {
    reflectance.kind = TextureKind::constant_reflectance;
    reflectance.constant = 1.0F;
    out.reflectance = std::string(k_shared_folder) + "metal_r.dds";
  } else {
    reflectance.kind = TextureKind::grey_reflectance;
    reflectance.spec = spec_path;
    std::string identity = "r|" + where + "|" + std::to_string(surface.envmap_scale);
    std::string named_after = surface.smooth_spec;
    if (tint) {
      reflectance.kind = TextureKind::tinted_reflectance;
      reflectance.format = k_bc1_srgb;
      reflectance.tint = *tint;
      reflectance.diffuse = required_texture_path(surface.diffuse);
      if (!folders_.at(folder).assets.locate(reflectance.diffuse)) {
        throw std::runtime_error("missing " + reflectance.diffuse);
      }
      identity += "|" + lowered_data_path(cube_path) + "|" + lowered_data_path(reflectance.diffuse);
      if (named_after.empty()) named_after = surface.diffuse;
    }
    out.reflectance = claim(folder, stem_of(named_after), "_r.dds", identity);
  }
  reflectance.out = required_texture_path(out.reflectance);
  add_job(std::move(reflectance), out);

  if (surface.emissive_unmasked) notes.push_back("glows without a glow map: review the brightness");
  return out;
}

std::size_t Planner::plan_material(std::size_t folder, const std::string& data_path, const std::string& source,
                                   const fs::path& disk_path) {
  const auto key = std::to_string(folder) + "|" + lowered_data_path(data_path);
  if (const auto found = materials_.find(key); found != materials_.end()) return found->second;
  PlannedItem item;
  item.report.source = source;
  std::optional<SurfaceTextures> textures;
  std::vector<std::string> notes;
  try {
    const auto bytes = disk_path.empty() ? required_bytes(*this, folder, data_path)
                                         : to_bytes(detail::read_file_u8(disk_path));
    const auto file = material::read_material_file(bytes);
    const auto surface = material::pbr_surface(file, data_path);
    if (!surface) {
      item.report.status = PbrStatus::skipped;
      notes.push_back(surface.error().message);
    } else {
      textures = plan_surface(folder, *surface, notes);
      const auto upgraded = material::upgrade_bgsm_to_v22(file, textures->reflectance, textures->lighting,
                                                          surface->translucent);
      item.files.push_back(Output{data_path, material::write_material_file(upgraded)});
      item.textures = textures->outputs;
      item.report.outputs.push_back(data_path);
      item.report.outputs.insert(item.report.outputs.end(), textures->outputs.begin(), textures->outputs.end());
    }
  } catch (const std::exception& error) {
    item.report.status = PbrStatus::failed;
    notes.emplace_back(error.what());
  }
  item.report.detail = joined_notes(notes);
  const auto index = items_.size();
  items_.push_back(std::move(item));
  materials_.emplace(key, index);
  material_textures_.emplace(index, std::move(textures));
  return index;
}

const std::optional<SurfaceTextures>& Planner::material_textures(std::size_t item) const {
  return material_textures_.at(item);
}

void Planner::fail_input(const std::string& source, std::string detail) {
  PlannedItem item;
  item.report = PbrUpgradeItem{source, PbrStatus::failed, std::move(detail), {}};
  items_.push_back(std::move(item));
}

PbrUpgradeReport Planner::finish() {
  const auto& output = request_.output;
  if (!output.empty()) {
    for (const auto& folder : folders_) {
      if (detail::path_is_same(output, folder.root)) {
        throw std::invalid_argument("the output folder must not be a source Data folder");
      }
    }
    for (const auto& folder : request_.data_folders) {
      if (detail::path_is_same(output, folder)) {
        throw std::invalid_argument("the output folder must not be a source Data folder");
      }
    }
  }
  std::set<std::string> written;
  std::set<std::string> planned;
  std::map<std::string, std::string> produced;
  const auto taken = [&](const std::string& path) {
    return !request_.overwrite && !output.empty() && !is_shared(path) && !written.contains(lowered_data_path(path)) &&
           exists_under(output, path);
  };
  const auto make_texture = [&](const std::string& path) -> std::string {
    const auto key = lowered_data_path(path);
    if (const auto found = produced.find(key); found != produced.end()) return found->second;
    std::string error;
    try {
      const auto bytes = produce(*this, jobs_.at(key));
      if (!write_under(output, path, bytes, request_.overwrite) &&
          to_bytes(detail::read_file_u8(output / io::from_utf8(path))) != bytes) {
        throw std::runtime_error("a different file already exists");
      }
      written.insert(key);
    } catch (const std::exception& failure) {
      error = path + ": " + failure.what();
    }
    produced.emplace(key, error);
    return error;
  };

  PbrUpgradeReport report;
  report.warnings = warnings_;
  for (auto& item : items_) {
    auto& result = item.report;
    const auto fail = [&result](const std::string& why) {
      result.status = PbrStatus::failed;
      result.detail = result.detail.empty() ? why : why + "; " + result.detail;
    };
    if (result.status == PbrStatus::ready) {
      for (const auto need : item.needs) {
        const auto status = items_[need].report.status;
        if (status != PbrStatus::ready && status != PbrStatus::upgraded) {
          fail("a material it names could not be upgraded: " + items_[need].report.source);
          break;
        }
      }
    }
    if (result.status == PbrStatus::ready) {
      for (const auto& path : result.outputs) {
        if (taken(path)) {
          fail("output already exists: " + path);
          break;
        }
      }
    }
    if (result.status == PbrStatus::ready) {
      for (const auto& file : item.files) {
        if (!planned.insert(lowered_data_path(file.path)).second) {
          fail("another input writes " + file.path);
          break;
        }
      }
    }
    if (result.status == PbrStatus::ready && !request_.dry_run) {
      try {
        for (const auto& texture : item.textures) {
          if (const auto error = make_texture(texture); !error.empty()) throw std::runtime_error(error);
        }
        for (const auto& file : item.files) {
          if (!write_under(output, file.path, file.bytes, request_.overwrite)) {
            throw std::runtime_error("output already exists: " + file.path);
          }
          written.insert(lowered_data_path(file.path));
        }
        result.status = PbrStatus::upgraded;
      } catch (const std::exception& error) {
        fail(error.what());
      }
    }
    report.items.push_back(result);
  }
  return report;
}

}  // namespace fo4::archive::pbr

namespace fo4::archive {
namespace {

namespace fs = std::filesystem;

std::string lower_name(const fs::path& path) { return pbr::lowered_data_path(io::utf8(path)); }

std::optional<fs::path> data_folder_of(const fs::path& input, std::string_view folder_name) {
  for (auto folder = input.parent_path(); folder.has_relative_path(); folder = folder.parent_path()) {
    if (lower_name(folder.filename()) == folder_name) return folder.parent_path();
  }
  return std::nullopt;
}

}  // namespace

std::string_view pbr_status_name(PbrStatus status) noexcept {
  switch (status) {
    case PbrStatus::ready: return "ready";
    case PbrStatus::upgraded: return "upgraded";
    case PbrStatus::skipped: return "skipped";
    case PbrStatus::failed: return "failed";
  }
  return "failed";
}

PbrUpgradeReport upgrade_to_pbr(const PbrUpgradeRequest& request) {
  if (request.inputs.empty()) throw std::invalid_argument("no .bgsm or .nif inputs");
  if (!request.dry_run && request.output.empty()) throw std::invalid_argument("an output folder is required");
  pbr::Planner planner(request);
  for (const auto& given : request.inputs) {
    const auto input = fs::absolute(given);
    const auto source = io::generic_utf8(input);
    const auto extension = lower_name(input.extension());
    const bool mesh = extension == ".nif";
    if (!mesh && extension != ".bgsm") {
      planner.fail_input(source, "not a .bgsm or .nif file");
      continue;
    }
    const auto root = data_folder_of(input, mesh ? "meshes" : "materials");
    if (!root) {
      planner.fail_input(source, mesh ? "not inside a meshes folder" : "not inside a materials folder");
      continue;
    }
    const auto folder = planner.folder_of(*root);
    const auto data_path = io::generic_utf8(input.lexically_relative(*root));
    if (mesh) {
      planner.plan_mesh(input, folder, data_path);
    } else {
      planner.plan_material(folder, data_path, source, input);
    }
  }
  return planner.finish();
}

}  // namespace fo4::archive
