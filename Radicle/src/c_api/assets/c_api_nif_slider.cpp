#include "fo4/c_api_nif.h"

#include "c_api_nif_studio.hpp"
#include "fo4/core/error.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/file_lock.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"

#include <algorithm>
#include <cctype>
#include <deque>
#include <optional>
#include <system_error>

namespace {

using namespace nif_studio;
namespace fs = std::filesystem;
namespace nif = fo4::nif;

// OSP names are UTF-8; build paths from them with utf8_path, and report paths back as UTF-8.
fs::path plan_path(const std::string& text) {
  if (text.find('\0') != std::string::npos) throw std::invalid_argument("a build path holds a NUL character");
  return radicle_c_detail::utf8_path(text);
}

std::string utf8_text(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::vector<std::byte> read_bytes(const fs::path& path) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) throw fo4::io_error("cannot open " + fo4::io::utf8(path));
  return fo4::io::read_binary_file(path);
}

std::string read_text(const fs::path& path) {
  const auto bytes = read_bytes(path);
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::vector<std::byte> read_within(const fs::path& root, const fs::path& relative) {
  auto bytes = fo4::io::read_file_bytes_within(root, root / relative);
  if (!bytes) throw std::runtime_error(fo4::io::utf8(root / relative) + " leaves the shape data folder");
  return std::move(*bytes);
}

std::optional<std::string> snapshot(const fs::path& path) {
  std::error_code ec;
  if (!fs::exists(path, ec)) return std::nullopt;
  return read_text(path);
}

struct Files {
  fs::path osp;
  fs::path osd;
  fs::path tri;
  std::string set;
};

Files files_of(const json& request, std::string_view osp = "osp", std::string_view osd = "osd",
               std::string_view tri = "tri", std::string_view set = "set") {
  return {path_field(request, osp), path_field(request, osd), path_field(request, tri), text_field(request, set)};
}

class Loaded {
 public:
  explicit Loaded(const Files& files, bool listing = false) {
    if (!files.osp.empty()) {
      osp_ = nif::parse_osp(read_text(files.osp));
      if (files.set.empty()) {
        if (osp_->sets.empty() || (!listing && osp_->sets.size() != 1)) {
          throw std::invalid_argument(osp_->sets.empty() ? "the .osp holds no sets" : "the .osp holds several sets; name one");
        }
      } else {
        const auto* named = osp_->find_set(files.set);
        if (named == nullptr) throw std::invalid_argument("the .osp holds no set named " + files.set);
        set_ = static_cast<std::size_t>(named - osp_->sets.data());
      }
    }
    if (!files.osd.empty()) {
      osd_ = nif::parse_osd(read_bytes(files.osd));
      osd_name_ = fo4::io::utf8(files.osd.filename());
    }
    if (!files.tri.empty()) tri_ = nif::parse_tri(read_bytes(files.tri));
  }

  nif::SliderSources sources() const {
    nif::SliderSources out;
    if (osp_) out.osp = &osp_->sets[set_];
    if (osd_) out.osd = &*osd_;
    out.osd_name = osd_name_;
    if (tri_) out.tri = &*tri_;
    return out;
  }

  std::vector<std::string> set_names() const {
    std::vector<std::string> names;
    if (osp_) {
      for (const auto& set : osp_->sets) names.push_back(set.name);
    }
    return names;
  }

  std::string set_name() const { return osp_ ? osp_->sets[set_].name : std::string{}; }

 private:
  std::optional<nif::OspFile> osp_;
  std::optional<nif::OsdFile> osd_;
  std::optional<nif::TriFile> tri_;
  std::size_t set_{0};
  std::string osd_name_;
};

std::vector<nif::SliderWeight> weights_of(const json& request, std::string_view key) {
  std::vector<nif::SliderWeight> weights;
  const auto* list = field(request, key);
  if (list == nullptr) return weights;
  if (!list->is_array()) throw std::invalid_argument(std::string(key) + " must be a list of {name, weight} objects");
  for (const auto& entry : *list) {
    if (!entry.is_object() || !entry.contains("name") || !entry.at("name").is_string() || !entry.contains("weight") ||
        !entry.at("weight").is_number()) {
      throw std::invalid_argument(std::string(key) + " must be a list of {name, weight} objects");
    }
    auto name = entry.at("name").get<std::string>();
    if (name.empty()) throw std::invalid_argument(std::string(key) + " entries must have a non-empty name");
    weights.push_back({std::move(name), entry.at("weight").get<float>()});
  }
  return weights;
}

json weights_json(const std::vector<nif::SliderWeight>& weights) {
  auto out = json::array();
  for (const auto& weight : weights) out.push_back({{"name", weight.name}, {"weight", weight.weight}});
  return out;
}

nif::PresetSize size_of(const json& request) {
  const auto size = text_field(request, "size");
  if (size == "small") return nif::PresetSize::small;
  if (!size.empty() && size != "big") throw std::invalid_argument("size must be big or small");
  return nif::PresetSize::big;
}

json vec_json(const std::array<float, 3>& value) { return json::array({value[0], value[1], value[2]}); }

json changes_json(const std::vector<nif::ShapeChange>& shapes) {
  auto out = json::array();
  for (const auto& shape : shapes) {
    out.push_back({{"block", shape.block}, {"name", shape.name}, {"moved", shape.moved}, {"max_move", shape.max_move},
                   {"before_min", vec_json(shape.before_min)}, {"before_max", vec_json(shape.before_max)},
                   {"after_min", vec_json(shape.after_min)}, {"after_max", vec_json(shape.after_max)},
                   {"uv_moved", shape.uv_moved}, {"zapped_vertices", shape.zapped_vertices},
                   {"removed_triangles", shape.removed_triangles}, {"vertices_after", shape.vertices_after}});
  }
  return out;
}

json result_json(const nif::SliderResult& result) {
  std::size_t moved = 0;
  std::size_t removed = 0;
  for (const auto& shape : result.shapes) {
    moved += shape.moved;
    removed += shape.removed_triangles;
  }
  return {{"ok", true}, {"moved", moved}, {"removed_triangles", removed}, {"shapes", changes_json(result.shapes)}};
}

const nif::SliderPreset* pick_preset(const std::vector<nif::SliderPreset>& presets, const std::string& name) {
  if (name.empty()) {
    if (presets.size() == 1) return &presets.front();
    throw std::invalid_argument(presets.empty() ? "the preset file holds no preset" : "the preset file holds several presets; name one");
  }
  for (const auto& preset : presets) {
    if (preset.name == name) return &preset;
  }
  throw std::invalid_argument("the preset file holds no preset named " + name);
}

bool matches_requested_set(const std::vector<std::string>& requested, const std::string& qualified, const std::string& name,
                           std::vector<std::string>& found) {
  if (requested.empty()) return true;
  const bool by_qualified = std::find(requested.begin(), requested.end(), qualified) != requested.end();
  const bool by_name = std::find(requested.begin(), requested.end(), name) != requested.end();
  if (!by_qualified && !by_name) return false;
  if (by_qualified) found.push_back(qualified);
  if (by_name) found.push_back(name);
  return true;
}

struct Batch {
  fs::path shape_data;
  fs::path data_dir;
  nif::PresetSize size{nif::PresetSize::big};
  bool dry_run{false};
  bool overwrite{false};
  std::vector<fs::path> sources;
  std::vector<fs::path> outputs;
};

std::optional<fs::path> planned_source(const fs::path& shape_data, const nif::OspSet& set) {
  try {
    return shape_data / plan_path(nif::plan_set_build(set).source_nif);
  } catch (const std::exception&) {
    // An invalid output or slider plan must not drop the source from overwrite protection.
    if (set.source_file.empty()) return std::nullopt;
    const auto folder = set.data_folder.empty() ? fs::path() : plan_path(set.data_folder);
    return shape_data / folder / plan_path(set.source_file);
  }
}

void require_no_new_failures(const std::vector<std::byte>& bytes, const fs::path& output, const fs::path& source) {
  std::string list;
  for (const auto& failure : nif::new_verify_failures(nif::verify_nif_bytes(bytes, output.parent_path()), source)) {
    list += (list.empty() ? "" : "; ") + failure;
  }
  if (!list.empty()) throw std::runtime_error("Not written: the NIF would fail verification: " + list);
}

json build_set(const fs::path& osp_path, const nif::OspSet& set, Batch& batch, const nif::SliderPreset* preset) {
  json entry{{"osp", utf8_text(osp_path)}, {"set", set.name}, {"ok", false}};
  try {
    const auto plan = nif::plan_set_build(set);
    const auto relative_output = plan_path(plan.output_nif);
    const auto output = batch.data_dir.empty() ? fs::path() : batch.data_dir / relative_output;
    entry["source"] = utf8_text(batch.shape_data / plan_path(plan.source_nif));
    entry["output"] = output.empty() ? plan.output_nif : utf8_text(output);
    std::vector<nif::OsdFile> osds;
    osds.reserve(plan.osd_files.size());
    nif::SliderSources sources;
    sources.osp = &set;
    for (const auto& file : plan.osd_files) {
      osds.push_back(nif::parse_osd(read_within(batch.shape_data, plan_path(file))));
      sources.more_osd.push_back({utf8_text(plan_path(file).filename()), &osds.back()});
    }
    const auto file = nif::read_nif(read_within(batch.shape_data, plan_path(plan.source_nif)));
    const auto weights = nif::preset_weights(file, sources, preset, batch.size);
    if (!batch.dry_run) {
      if (output.empty()) throw std::invalid_argument("data_dir is required unless dry_run");
      for (const auto& other : batch.sources) {
        if (fo4::io::same_file(output, other)) {
          throw std::invalid_argument("Refusing to save over the source NIF " + fo4::io::utf8(other) + "; choose a new data_dir");
        }
      }
    }
    if (!output.empty()) {
      for (const auto& other : batch.outputs) {
        if (fo4::io::same_file(output, other)) {
          throw std::invalid_argument("Refusing to write " + fo4::io::utf8(output) + ": an earlier set in this batch writes it");
        }
      }
    }
    const auto result = nif::apply_sliders(file, sources, weights.weights);
    if (!batch.dry_run) {
      require_no_new_failures(result.bytes, output, batch.shape_data / plan_path(plan.source_nif));
      fs::create_directories(batch.data_dir);
      const auto dir = fo4::io::VerifiedDirectory::open_or_create(fs::canonical(batch.data_dir), relative_output.parent_path());
      if (batch.overwrite) fo4::io::backup_existing_file(output);
      if (!dir.write_file_atomic(relative_output.filename(), result.bytes, batch.overwrite)) {
        throw std::runtime_error("Refusing to replace existing file " + fo4::io::utf8(output) + " without overwrite");
      }
    }
    if (!output.empty()) batch.outputs.push_back(output);
    const auto done = result_json(result);
    for (const auto* key : {"moved", "removed_triangles", "shapes"}) entry[key] = done.at(key);
    entry["saved"] = batch.dry_run ? std::string{} : utf8_text(output);
    entry["unknown"] = weights.unknown;
    entry["skipped"] = weights.skipped;
    entry["ok"] = true;
  } catch (const std::exception& error) {
    entry["error"] = message_of(error);
  }
  return entry;
}

}  // namespace

extern "C" {

radicle_status radicle_nif_slider_list_json(const radicle_nif* nif_handle, const char* request_json, uint8_t** out_report,
                                            size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!nif_handle || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_report and out_report_size are required");
  }
  return guarded("unknown exception while listing sliders", [&] {
    const auto request = parse_request(request_json);
    auto shapes = json::array();
    for (const auto& shape : nif_handle->shapes) {
      shapes.push_back({{"block", shape.block}, {"name", shape.name}, {"vertices", shape.verts.size() / 3},
                        {"type", nif_handle->file.blocks()[shape.block].type}});
    }
    json reply = {{"ok", true}, {"shapes", std::move(shapes)}, {"sets", json::array()}, {"set", ""}, {"sliders", json::array()}};
    const auto files = files_of(request);
    if (!files.osp.empty() || !files.osd.empty() || !files.tri.empty()) {
      const Loaded loaded(files, true);
      reply["sets"] = loaded.set_names();
      reply["set"] = loaded.set_name();
      for (const auto& info : nif::list_sliders(nif_handle->file, loaded.sources())) {
        reply["sliders"].push_back({{"name", info.name}, {"source", info.source}, {"shapes", info.shapes},
                                    {"small", info.small_value}, {"big", info.big_value}, {"kind", info.kind},
                                    {"invert", info.invert}, {"hidden", info.hidden}, {"usable", info.refusal.empty()},
                                    {"refusal", info.refusal}});
      }
    }
    return put_report(reply, out_report, out_report_size);
  });
}

radicle_status radicle_nif_slider_apply_json(const radicle_nif* nif_handle, const char* request_json, uint8_t** out_bytes,
                                             size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  zero(out_report, out_report_size);
  if (!nif_handle || !out_bytes || !out_size || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and every output are required");
  }
  return guarded("unknown exception while applying sliders", [&] {
    const auto request = parse_request(request_json);
    const Loaded loaded(files_of(request));
    const auto result = nif::apply_sliders(nif_handle->file, loaded.sources(), weights_of(request, "sliders"));
    auto status = radicle_c_detail::copy_out_bytes(std::span<const std::byte>(result.bytes), out_bytes, out_size, k_bytes_messages);
    if (status != RADICLE_STATUS_OK) return status;
    return put_report(result_json(result), out_report, out_report_size);
  });
}

radicle_status radicle_nif_slider_conform_json(const uint8_t* body, size_t body_size, const uint8_t* outfit, size_t outfit_size,
                                               const char* request_json, radicle_nif_report_output* out) {
  radicle_c_detail::clear_error();
  if (out) *out = {};
  if (!body || body_size == 0 || !outfit || outfit_size == 0 || !out) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "body, outfit and out are required");
  }
  return guarded("unknown exception while conforming an outfit", [&] {
    const auto request = parse_request(request_json);
    nif::ConformOptions options;
    const auto mode = text_field(request, "mode");
    if (mode == "snap") {
      options.mode = nif::ConformMode::snap;
    } else if (!mode.empty() && mode != "push_out") {
      throw std::invalid_argument("mode must be snap or push_out");
    }
    options.offset = number_field(request, "offset").value_or(0.0f);
    options.max_distance = number_field(request, "max_distance").value_or(0.0f);
    if (options.max_distance < 0.0f) throw std::invalid_argument("max_distance must not be negative");
    std::vector<std::byte> body_bytes(radicle_c_detail::as_bytes(body, body_size).begin(),
                                      radicle_c_detail::as_bytes(body, body_size).end());
    const auto body_weights = weights_of(request, "body_sliders");
    if (!body_weights.empty()) {
      const Loaded loaded(files_of(request, "body_osp", "body_osd", "body_tri", "body_set"));
      body_bytes = nif::apply_sliders(nif::read_nif(body_bytes), loaded.sources(), body_weights).bytes;
    }
    const auto blocks = whole_list(request, "blocks");
    const auto result = nif::conform_outfit(body_bytes, required_whole(request, "body_block"),
                                            radicle_c_detail::as_bytes(outfit, outfit_size), blocks, options);
    radicle_nif_report_output made{};
    auto status = radicle_c_detail::copy_out_bytes(std::span<const std::byte>(result.bytes), &made.bytes, &made.size, k_bytes_messages);
    if (status == RADICLE_STATUS_OK) status = put_report(result_json(result), &made.report, &made.report_size);
    if (status != RADICLE_STATUS_OK) {
      radicle_free_bytes(made.bytes);
      return status;
    }
    *out = made;
    return status;
  });
}

radicle_status radicle_slider_presets_list_json(const char* request_json, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and out_report_size are required");
  }
  return guarded("unknown exception while listing slider presets", [&] {
    const auto request = parse_request(request_json);
    auto presets = json::array();
    for (const auto& preset : nif::parse_slider_presets(read_text(path_field(request, "preset_path")))) {
      auto values = json::array();
      for (const auto& value : preset.values) {
        values.push_back({{"name", value.name}, {"small", value.small_value ? json(*value.small_value) : json()},
                          {"big", value.big_value ? json(*value.big_value) : json()}});
      }
      presets.push_back({{"name", preset.name}, {"set", preset.set}, {"groups", preset.groups}, {"sliders", std::move(values)}});
    }
    return put_report({{"ok", true}, {"presets", std::move(presets)}}, out_report, out_report_size);
  });
}

radicle_status radicle_nif_slider_preset_weights_json(const radicle_nif* nif_handle, const char* request_json,
                                                      uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!nif_handle || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_report and out_report_size are required");
  }
  return guarded("unknown exception while reading preset weights", [&] {
    const auto request = parse_request(request_json);
    const auto presets = nif::parse_slider_presets(read_text(path_field(request, "preset_path")));
    const auto* chosen = pick_preset(presets, text_field(request, "preset"));
    const Loaded loaded(files_of(request));
    const auto result = nif::preset_weights(nif_handle->file, loaded.sources(), chosen, size_of(request));
    return put_report({{"ok", true}, {"preset", chosen->name}, {"weights", weights_json(result.weights)},
                       {"unknown", result.unknown}, {"skipped", result.skipped}},
                      out_report, out_report_size);
  });
}

radicle_status radicle_slider_preset_save_json(const char* request_json, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and out_report_size are required");
  }
  return guarded("unknown exception while saving a slider preset", [&] {
    const auto request = parse_request(request_json);
    const auto path = path_field(request, "preset_path");
    if (path.empty()) throw std::invalid_argument("preset_path is required");
    const auto name = text_field(request, "preset");
    const auto set = text_field(request, "set");
    const auto size = size_of(request);
    const auto weights = weights_of(request, "sliders");
    const fo4::io::FileLock lock(path);
    const auto before = snapshot(path);
    std::vector<nif::SliderPreset> presets;
    if (before) presets = nif::parse_slider_presets(*before);
    auto made = field(request, "other_sliders") == nullptr
                    ? nif::preset_from_weights(name, set, weights, size)
                    : size == nif::PresetSize::big ? nif::preset_from_sizes(name, set, weights_of(request, "other_sliders"), weights)
                                                   : nif::preset_from_sizes(name, set, weights, weights_of(request, "other_sliders"));
    const auto known = std::find_if(presets.begin(), presets.end(), [&](const auto& item) { return item.name == made.name; });
    if (known != presets.end() && !flag_field(request, "overwrite")) {
      throw std::invalid_argument("The preset file already holds a preset named " + made.name + "; pass overwrite to replace it");
    }
    if (field(request, "groups") != nullptr) {
      made.groups = text_list(request, "groups");
    } else if (known != presets.end()) {
      made.groups = known->groups;
    }
    if (snapshot(path) != before) throw std::runtime_error("the preset file changed while saving " + fo4::io::utf8(path) + "; retry");
    nif::put_slider_preset(presets, std::move(made));
    const auto text = nif::write_slider_presets(presets);
    try {
      static_cast<void>(nif::parse_slider_presets(text));
    } catch (const std::exception& error) {
      throw std::invalid_argument(std::string("preset XML exceeds reader limits: ") + error.what());
    }
    const auto bytes = std::as_bytes(std::span(text));
    if (!fo4::io::write_file_checked(path, bytes, before.has_value())) {
      throw std::runtime_error("the preset file appeared while saving " + fo4::io::utf8(path) + "; retry");
    }
    return put_report({{"ok", true}, {"saved", fo4::io::utf8(path)}, {"presets", presets.size()}}, out_report, out_report_size);
  });
}

radicle_status radicle_slider_categories_json(const char* request_json, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and out_report_size are required");
  }
  return guarded("unknown exception while reading slider categories", [&] {
    const auto request = parse_request(request_json);
    const auto path = path_field(request, "path");
    if (path.empty()) throw std::invalid_argument("a SliderCategories folder or .xml file is required");
    std::error_code ec;
    const bool folder = fs::is_directory(path, ec);
    std::vector<fs::path> files;
    if (folder) {
      fs::directory_iterator listing(path, ec);
      if (ec) throw std::runtime_error("cannot list " + fo4::io::utf8(path) + ": " + ec.message());
      for (const auto& entry : listing) {
        auto extension = fo4::io::utf8(entry.path().extension());
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (entry.is_regular_file(ec) && extension == ".xml") files.push_back(entry.path());
      }
      std::sort(files.begin(), files.end());
    } else {
      files.push_back(path);
    }
    std::vector<nif::SliderCategory> categories;
    auto read = json::array();
    auto failed = json::array();
    for (const auto& file : files) {
      try {
        nif::merge_slider_categories(categories, nif::parse_slider_categories(read_text(file)));
        read.push_back(fo4::io::utf8(file));
      } catch (const std::exception& error) {
        failed.push_back({{"file", fo4::io::utf8(file)}, {"error", message_of(error)}});
      }
    }
    if (read.empty() && !failed.empty() && !folder) throw std::runtime_error(failed.front().at("error").get<std::string>());
    auto out = json::array();
    for (const auto& category : categories) {
      auto sliders = json::array();
      for (const auto& slider : category.sliders) sliders.push_back({{"name", slider.name}, {"display", slider.display_name}});
      out.push_back({{"name", category.name}, {"hidden", category.hidden}, {"sliders", std::move(sliders)}});
    }
    return put_report({{"ok", true}, {"categories", std::move(out)}, {"files", std::move(read)}, {"failed", std::move(failed)}},
                      out_report, out_report_size);
  });
}

radicle_status radicle_slider_batch_build_json(const char* request_json, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and out_report_size are required");
  }
  return guarded("unknown exception while building slider sets", [&] {
    const auto request = parse_request(request_json);
    const auto osps = text_list(request, "osp_paths");
    if (osps.empty()) throw std::invalid_argument("osp_paths needs at least one .osp");
    Batch batch;
    batch.shape_data = path_field(request, "shape_data_dir");
    batch.data_dir = path_field(request, "data_dir");
    batch.size = size_of(request);
    batch.dry_run = flag_field(request, "dry_run");
    batch.overwrite = flag_field(request, "overwrite");
    if (batch.shape_data.empty()) throw std::invalid_argument("shape_data_dir is required");
    if (!batch.dry_run && batch.data_dir.empty()) throw std::invalid_argument("data_dir is required unless dry_run");
    const auto requested = text_list(request, "sets");
    std::vector<nif::SliderPreset> presets;
    const nif::SliderPreset* preset = nullptr;
    const auto preset_path = path_field(request, "preset_path");
    if (!preset_path.empty()) {
      presets = nif::parse_slider_presets(read_text(preset_path));
      preset = pick_preset(presets, text_field(request, "preset"));
    }
    auto results = json::array();
    std::vector<std::string> found;
    std::size_t built = 0;
    using Osp = nif::OspFile;
    std::deque<Osp> parsed;
    std::vector<std::pair<fs::path, const nif::OspSet*>> planned;
    for (const auto& text : osps) {
      const auto osp_path = radicle_c_detail::utf8_path(text);
      const auto& osp = parsed.emplace_back(nif::parse_osp(read_text(osp_path)));
      for (const auto& set : osp.sets) {
        const bool selected = matches_requested_set(requested, text + "::" + set.name, set.name, found);
        if (const auto source = planned_source(batch.shape_data, set)) batch.sources.push_back(*source);
        if (selected) planned.emplace_back(osp_path, &set);
      }
    }
    for (const auto& [osp_path, set] : planned) {
      results.push_back(build_set(osp_path, *set, batch, preset));
      if (results.back().at("ok").get<bool>()) ++built;
    }
    std::vector<std::string> missing;
    for (const auto& name : requested) {
      if (std::find(found.begin(), found.end(), name) == found.end()) missing.push_back(name);
    }
    return put_report({{"ok", true}, {"dry_run", batch.dry_run}, {"preset", preset == nullptr ? "" : preset->name},
                       {"built", built}, {"failed", results.size() - built}, {"missing_sets", missing},
                       {"sets", std::move(results)}},
                      out_report, out_report_size);
  });
}

}  // extern "C"
