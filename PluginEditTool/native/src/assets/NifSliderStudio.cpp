#include <fo4ide/assets/NifSliderStudio.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <initializer_list>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fo4/core/error.hpp>
#include <fo4ide/assets/NifRender.hpp>

#include <nlohmann/json.hpp>

#include "nifservice/NifServiceInternal.hpp"

namespace fo4ide::assets {
namespace {

namespace detail = nif_service_detail;

std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) throw std::runtime_error("cannot open " + path.string());
    const auto raw = detail::readFile(path);
    const auto bytes = std::as_bytes(std::span(raw));
    return std::vector<std::byte>(bytes.begin(), bytes.end());
}

class LoadedSliders {
public:
    LoadedSliders(const SliderFiles& files, bool listing = false) {
        if (!files.osp.empty()) {
            const auto bytes = readBytes(files.osp);
            osp_ = fo4::nif::parse_osp(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
            if (files.set.empty()) {
                if (osp_->sets.empty() || (!listing && osp_->sets.size() != 1)) throw std::invalid_argument(osp_->sets.empty() ? "the .osp holds no sets" : "the .osp holds several sets; name one");
            } else {
                const auto* named = osp_->find_set(files.set);
                if (named == nullptr) throw std::invalid_argument("the .osp holds no set named " + files.set);
                set_ = static_cast<std::size_t>(named - osp_->sets.data());
            }
        }
        if (!files.osd.empty()) {
            osd_ = fo4::nif::parse_osd(readBytes(files.osd));
            osdName_ = files.osd.filename().string();
        }
        if (!files.tri.empty()) tri_ = fo4::nif::parse_tri(readBytes(files.tri));
    }

    fo4::nif::SliderSources sources() const {
        fo4::nif::SliderSources out;
        if (osp_) out.osp = &osp_->sets[set_];
        if (osd_) out.osd = &*osd_;
        out.osd_name = osdName_;
        if (tri_) out.tri = &*tri_;
        return out;
    }

    std::vector<std::string> setNames() const {
        std::vector<std::string> names;
        if (osp_) {
            for (const auto& set : osp_->sets) names.push_back(set.name);
        }
        return names;
    }

    std::string setName() const { return osp_ ? osp_->sets[set_].name : std::string{}; }

private:
    std::optional<fo4::nif::OspFile> osp_;
    std::optional<fo4::nif::OsdFile> osd_;
    std::optional<fo4::nif::TriFile> tri_;
    std::size_t set_{0};
    std::string osdName_;
};

nlohmann::json vecJson(const std::array<float, 3>& value) { return nlohmann::json::array({value[0], value[1], value[2]}); }

nlohmann::json changesJson(const std::vector<fo4::nif::ShapeChange>& shapes) {
    auto out = nlohmann::json::array();
    for (const auto& shape : shapes) {
        out.push_back({{"block", shape.block}, {"name", shape.name}, {"moved", shape.moved}, {"max_move", shape.max_move},
                       {"before_min", vecJson(shape.before_min)}, {"before_max", vecJson(shape.before_max)},
                       {"after_min", vecJson(shape.after_min)}, {"after_max", vecJson(shape.after_max)},
                       {"uv_moved", shape.uv_moved}, {"zapped_vertices", shape.zapped_vertices},
                       {"removed_triangles", shape.removed_triangles}, {"vertices_after", shape.vertices_after}});
    }
    return out;
}

std::optional<Error> checkOutput(const SliderOutput& output, std::initializer_list<const std::filesystem::path*> sources) {
    if (output.dryRun) return std::nullopt;
    if (output.out.empty()) {
        return Error{"InvalidArgument", "out_nif is required: a slider result is never saved over its source"};
    }
    for (const auto* source : sources) {
        std::error_code ec;
        if (std::filesystem::equivalent(output.out, *source, ec)) {
            return Error{"OutputIsSource", "Refusing to save over the source NIF " + source->string() + "; choose a new out_nif"};
        }
    }
    if (auto vacant = detail::refuseExisting(output.out, output.overwrite); !vacant) return vacant.error();
    return std::nullopt;
}

Result<std::string> save(const std::vector<std::byte>& bytes, const SliderOutput& output) {
    auto staged = detail::stageNif(bytes, output.out);
    if (output.overwrite) detail::backupReplacedNif(output.out);
    if (auto published = detail::publishNif(std::move(staged), output.out, output.overwrite); !published) {
        return std::unexpected(published.error());
    }
    return output.out.string();
}

Result<std::string> saveNif(const std::vector<std::byte>& bytes, const SliderOutput& output,
                            const std::filesystem::path& baseline) {
    auto written = detail::writeVerifiedNif(bytes, output.out, output.overwrite, baseline);
    if (!written) return std::unexpected(written.error());
    return output.out.string();
}

Result<std::string> finish(const fo4::nif::SliderResult& result, const SliderOutput& output,
                           const std::filesystem::path& baseline) {
    std::optional<nlohmann::json> geometry;
    if (output.geometry) {
        auto drawn = renderGeometryJson(result.bytes, false, false);
        if (!drawn) return std::unexpected(drawn.error());
        geometry = std::move(*drawn);
    }
    std::string saved;
    if (!output.dryRun) {
        auto written = saveNif(result.bytes, output, baseline);
        if (!written) return std::unexpected(written.error());
        saved = *written;
    }
    std::size_t moved = 0;
    std::size_t removed = 0;
    for (const auto& shape : result.shapes) {
        moved += shape.moved;
        removed += shape.removed_triangles;
    }
    nlohmann::json reply = {{"ok", true}, {"dry_run", output.dryRun}, {"saved", saved}, {"moved", moved},
                            {"removed_triangles", removed}, {"shapes", changesJson(result.shapes)}};
    if (geometry) reply["geometry"] = std::move(*geometry);
    return reply.dump();
}

std::string messageOf(const std::exception& error) {
    if (const auto* parse = dynamic_cast<const fo4::parse_error*>(&error)) return parse->parse_message();
    return error.what();
}

Result<std::string> failure(const std::exception& error) {
    return std::unexpected(Error{"SliderStudioFailed", messageOf(error)});
}

std::string textOf(const std::filesystem::path& path) {
    const auto bytes = readBytes(path);
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

const fo4::nif::SliderPreset* pickPreset(const std::vector<fo4::nif::SliderPreset>& presets, const std::string& name) {
    if (name.empty()) {
        if (presets.size() == 1) return &presets.front();
        throw std::invalid_argument(presets.empty() ? "the preset file holds no preset" : "the preset file holds several presets; name one");
    }
    for (const auto& preset : presets) {
        if (preset.name == name) return &preset;
    }
    throw std::invalid_argument("the preset file holds no preset named " + name);
}

nlohmann::json weightsJson(const std::vector<fo4::nif::SliderWeight>& weights) {
    auto out = nlohmann::json::array();
    for (const auto& weight : weights) out.push_back({{"name", weight.name}, {"weight", weight.weight}});
    return out;
}

nlohmann::json buildSet(const std::filesystem::path& ospPath, const fo4::nif::OspSet& set, const BatchRequest& request,
                        const fo4::nif::SliderPreset* preset) {
    nlohmann::json entry{{"osp", ospPath.string()}, {"set", set.name}, {"ok", false}};
    try {
        const auto plan = fo4::nif::plan_set_build(set);
        const auto source = request.shapeData / std::filesystem::path(plan.source_nif);
        const auto output = request.dataDir.empty() ? std::filesystem::path() : request.dataDir / std::filesystem::path(plan.output_nif);
        entry["source"] = source.string();
        entry["output"] = output.empty() ? plan.output_nif : output.string();
        std::vector<fo4::nif::OsdFile> osds;
        osds.reserve(plan.osd_files.size());
        fo4::nif::SliderSources sources;
        sources.osp = &set;
        for (const auto& file : plan.osd_files) {
            osds.push_back(fo4::nif::parse_osd(readBytes(request.shapeData / std::filesystem::path(file))));
            sources.more_osd.push_back({std::filesystem::path(file).filename().string(), &osds.back()});
        }
        const auto nif = fo4::nif::read_nif(readBytes(source));
        const auto weights = fo4::nif::preset_weights(nif, sources, preset, request.preset.size);
        SliderOutput target;
        target.out = output;
        target.dryRun = request.dryRun;
        target.overwrite = request.overwrite;
        if (const auto refused = checkOutput(target, {&source})) {
            entry["error"] = refused->message;
            return entry;
        }
        auto reply = finish(fo4::nif::apply_sliders(nif, sources, weights.weights), target, source);
        if (!reply) {
            entry["error"] = reply.error().message;
            return entry;
        }
        const auto done = nlohmann::json::parse(*reply);
        for (const auto* key : {"saved", "moved", "removed_triangles", "shapes"}) entry[key] = done.at(key);
        entry["unknown"] = weights.unknown;
        entry["skipped"] = weights.skipped;
        entry["ok"] = true;
    } catch (const std::exception& error) {
        entry["error"] = messageOf(error);
    }
    return entry;
}

bool matchesRequestedSet(const std::vector<std::string>& requested, const std::string& qualified,
                         const std::string& name, std::vector<std::string>& found) {
    if (requested.empty()) return true;
    const bool byQualified = std::find(requested.begin(), requested.end(), qualified) != requested.end();
    const bool byName = std::find(requested.begin(), requested.end(), name) != requested.end();
    if (!byQualified && !byName) return false;
    if (byQualified) found.push_back(qualified);
    if (byName) found.push_back(name);
    return true;
}

}

Result<std::string> listSliders(const std::filesystem::path& nifPath, const SliderFiles& files) {
    try {
        const auto nif = fo4::nif::read_nif(readBytes(nifPath));
        auto shapes = nlohmann::json::array();
        for (const auto& shape : fo4::nif::read_shapes(nif)) {
            shapes.push_back({{"block", shape.block}, {"name", shape.name}, {"vertices", shape.verts.size() / 3},
                              {"type", nif.blocks()[shape.block].type}});
        }
        nlohmann::json reply = {{"ok", true}, {"shapes", std::move(shapes)}, {"sets", nlohmann::json::array()},
                                {"set", ""}, {"sliders", nlohmann::json::array()}};
        if (!files.osp.empty() || !files.osd.empty() || !files.tri.empty()) {
            const LoadedSliders loaded(files, true);
            reply["sets"] = loaded.setNames();
            reply["set"] = loaded.setName();
            for (const auto& info : fo4::nif::list_sliders(nif, loaded.sources())) {
                reply["sliders"].push_back({{"name", info.name}, {"source", info.source}, {"shapes", info.shapes},
                                            {"small", info.small_value}, {"big", info.big_value}, {"kind", info.kind},
                                            {"invert", info.invert}, {"hidden", info.hidden},
                                            {"usable", info.refusal.empty()}, {"refusal", info.refusal}});
            }
        }
        return reply.dump();
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> applySliders(const std::filesystem::path& nifPath, const SliderFiles& files,
                                 const std::vector<fo4::nif::SliderWeight>& weights, const SliderOutput& output) {
    try {
        if (const auto refused = checkOutput(output, {&nifPath})) return std::unexpected(*refused);
        const auto source = readBytes(nifPath);
        if (auto unchanged = detail::requireUnchangedSource(nifPath, source, output.expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        const LoadedSliders loaded(files);
        return finish(fo4::nif::apply_sliders(fo4::nif::read_nif(source), loaded.sources(), weights), output, nifPath);
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> conformOutfit(const std::filesystem::path& outfitPath, const ConformRequest& request,
                                  const SliderOutput& output) {
    try {
        if (const auto refused = checkOutput(output, {&outfitPath, &request.body})) return std::unexpected(*refused);
        const auto outfit = readBytes(outfitPath);
        if (auto unchanged = detail::requireUnchangedSource(outfitPath, outfit, output.expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        auto body = readBytes(request.body);
        if (!request.bodyWeights.empty()) {
            const LoadedSliders loaded(request.bodyFiles);
            body = fo4::nif::apply_sliders(fo4::nif::read_nif(body), loaded.sources(), request.bodyWeights).bytes;
        }
        return finish(fo4::nif::conform_outfit(body, request.bodyBlock, outfit, request.blocks, request.options), output,
                      outfitPath);
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> listPresets(const std::filesystem::path& presetPath) {
    try {
        auto presets = nlohmann::json::array();
        for (const auto& preset : fo4::nif::parse_slider_presets(textOf(presetPath))) {
            auto values = nlohmann::json::array();
            for (const auto& value : preset.values) {
                values.push_back({{"name", value.name}, {"small", value.small_value ? nlohmann::json(*value.small_value) : nlohmann::json()},
                                  {"big", value.big_value ? nlohmann::json(*value.big_value) : nlohmann::json()}});
            }
            presets.push_back({{"name", preset.name}, {"set", preset.set}, {"groups", preset.groups}, {"sliders", std::move(values)}});
        }
        return nlohmann::json({{"ok", true}, {"presets", std::move(presets)}}).dump();
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> presetWeights(const std::filesystem::path& nifPath, const SliderFiles& files, const PresetChoice& preset) {
    try {
        const auto presets = fo4::nif::parse_slider_presets(textOf(preset.path));
        const auto* chosen = pickPreset(presets, preset.name);
        const LoadedSliders loaded(files);
        const auto result = fo4::nif::preset_weights(fo4::nif::read_nif(readBytes(nifPath)), loaded.sources(), chosen, preset.size);
        return nlohmann::json({{"ok", true}, {"preset", chosen->name}, {"weights", weightsJson(result.weights)},
                               {"unknown", result.unknown}, {"skipped", result.skipped}}).dump();
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> savePreset(const PresetChoice& preset, const PresetSave& request) {
    try {
        if (preset.path.empty()) return std::unexpected(Error{"InvalidArgument", "preset_path is required"});
        std::error_code ec;
        std::vector<fo4::nif::SliderPreset> presets;
        if (std::filesystem::exists(preset.path, ec)) presets = fo4::nif::parse_slider_presets(textOf(preset.path));
        auto made = !request.otherWeights
            ? fo4::nif::preset_from_weights(preset.name, request.set, request.weights, preset.size)
            : preset.size == fo4::nif::PresetSize::big
                ? fo4::nif::preset_from_sizes(preset.name, request.set, *request.otherWeights, request.weights)
                : fo4::nif::preset_from_sizes(preset.name, request.set, request.weights, *request.otherWeights);
        const auto known = std::find_if(presets.begin(), presets.end(), [&](const auto& p) { return p.name == made.name; });
        if (known != presets.end() && !request.overwrite) {
            return std::unexpected(Error{"PresetExists", "The preset file already holds a preset named " + made.name + "; pass overwrite to replace it"});
        }
        if (request.groups) {
            made.groups = *request.groups;
        } else if (known != presets.end()) {
            made.groups = known->groups;
        }
        fo4::nif::put_slider_preset(presets, std::move(made));
        const auto text = fo4::nif::write_slider_presets(presets);
        const auto bytes = std::as_bytes(std::span(text));
        SliderOutput target;
        target.out = preset.path;
        target.overwrite = true;
        auto saved = save(std::vector<std::byte>(bytes.begin(), bytes.end()), target);
        if (!saved) return std::unexpected(saved.error());
        return nlohmann::json({{"ok", true}, {"saved", *saved}, {"presets", presets.size()}}).dump();
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> listCategories(const std::filesystem::path& path) {
    try {
        if (path.empty()) return std::unexpected(Error{"InvalidArgument", "a SliderCategories folder or .xml file is required"});
        std::error_code ec;
        std::vector<std::filesystem::path> files;
        if (std::filesystem::is_directory(path, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(path, ec)) {
                auto extension = entry.path().extension().string();
                std::transform(extension.begin(), extension.end(), extension.begin(),
                               [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                if (entry.is_regular_file(ec) && extension == ".xml") files.push_back(entry.path());
            }
            std::sort(files.begin(), files.end());
        } else {
            files.push_back(path);
        }
        std::vector<fo4::nif::SliderCategory> categories;
        auto read = nlohmann::json::array();
        auto failed = nlohmann::json::array();
        for (const auto& file : files) {
            try {
                fo4::nif::merge_slider_categories(categories, fo4::nif::parse_slider_categories(textOf(file)));
                read.push_back(file.string());
            } catch (const std::exception& error) {
                failed.push_back({{"file", file.string()}, {"error", messageOf(error)}});
            }
        }
        if (read.empty() && !failed.empty() && !std::filesystem::is_directory(path, ec)) {
            return std::unexpected(Error{"SliderStudioFailed", failed.front().at("error").get<std::string>()});
        }
        auto out = nlohmann::json::array();
        for (const auto& category : categories) {
            auto sliders = nlohmann::json::array();
            for (const auto& slider : category.sliders) sliders.push_back({{"name", slider.name}, {"display", slider.display_name}});
            out.push_back({{"name", category.name}, {"hidden", category.hidden}, {"sliders", std::move(sliders)}});
        }
        return nlohmann::json({{"ok", true}, {"categories", std::move(out)}, {"files", std::move(read)}, {"failed", std::move(failed)}}).dump();
    } catch (const std::exception& error) {
        return failure(error);
    }
}

Result<std::string> batchBuild(const BatchRequest& request) {
    try {
        if (request.osps.empty()) return std::unexpected(Error{"InvalidArgument", "osp_paths needs at least one .osp"});
        if (request.shapeData.empty()) return std::unexpected(Error{"InvalidArgument", "shape_data_dir is required"});
        if (!request.dryRun && request.dataDir.empty()) {
            return std::unexpected(Error{"InvalidArgument", "data_dir is required unless dry_run"});
        }
        std::vector<fo4::nif::SliderPreset> presets;
        const fo4::nif::SliderPreset* preset = nullptr;
        if (!request.preset.path.empty()) {
            presets = fo4::nif::parse_slider_presets(textOf(request.preset.path));
            preset = pickPreset(presets, request.preset.name);
        }
        auto results = nlohmann::json::array();
        std::vector<std::string> found;
        std::size_t built = 0;
        for (const auto& ospPath : request.osps) {
            const auto osp = fo4::nif::parse_osp(textOf(ospPath));
            const auto ospText = ospPath.string();
            for (const auto& set : osp.sets) {
                if (!matchesRequestedSet(request.sets, ospText + "::" + set.name, set.name, found)) continue;
                results.push_back(buildSet(ospPath, set, request, preset));
                if (results.back().at("ok").get<bool>()) ++built;
            }
        }
        std::vector<std::string> missing;
        for (const auto& name : request.sets) {
            if (std::find(found.begin(), found.end(), name) == found.end()) missing.push_back(name);
        }
        return nlohmann::json({{"ok", true}, {"dry_run", request.dryRun}, {"preset", preset == nullptr ? "" : preset->name},
                               {"built", built}, {"failed", results.size() - built}, {"missing_sets", missing},
                               {"sets", std::move(results)}}).dump();
    } catch (const std::exception& error) {
        return failure(error);
    }
}

}
