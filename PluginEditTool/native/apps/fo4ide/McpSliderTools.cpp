#include "McpTools.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

using fo4ide::app::PathArgument;
using fo4ide::app::PathForm;
using fo4ide::app::PathUse;
using fo4ide::app::withPathPolicy;

namespace {

nlohmann::json objectSchema(nlohmann::json properties,
                            nlohmann::json required = nlohmann::json::array()) {
    nlohmann::json schema{{"type", "object"}, {"properties", std::move(properties)}};
    if (!required.empty()) schema["required"] = std::move(required);
    schema["additionalProperties"] = false;
    return schema;
}

}  // namespace

bool registerSliderMcpTools(fo4ide::mcp::Registry& registry,
                            const fo4ide::rpc::Dispatcher& rpc,
                            const std::shared_ptr<spdlog::logger>& log,
                            const fo4ide::settings::SharedSettings& settings,
                            const fo4ide::app::AutoRootResolver& autoRoots) {
    using fo4ide::mcp::RpcTool;
    using fo4ide::mcp::ToolDefinition;

    const auto add = [&](ToolDefinition definition,
                         std::string target,
                         std::string method,
                         std::vector<std::string> argumentOrder = {},
                         std::vector<PathArgument> paths = {}) {
        auto registered = registry.registerTool(withPathPolicy(
            std::make_shared<RpcTool>(
                std::move(definition), rpc, std::move(target), std::move(method), std::move(argumentOrder)),
            std::move(paths), settings, autoRoots));
        if (registered) return true;
        log->error("MCP setup failed: {}", registered.error().message);
        return false;
    };

    if (!add({
            "nif_slider_list",
            "List a NIF's shapes (block, name, vertex count) and, when an Outfit Studio .osp project plus its .osd slider data "
            "and/or a .tri morph file are named, the sliders that can move those shapes: each slider's source (osp or tri), the "
            "shapes it moves, its small and big values, its kind (morph, uv or zap), whether it is inverted or hidden, and "
            "why it cannot be applied (no data for any shape). A .tri morph is listed for a shape only when the shape holds exactly the .tri's base positions. Nothing is "
            "written.",
            objectSchema({
                {"nif_path", {{"type", "string"}, {"description", "Path to the NIF whose shapes the sliders move"}}},
                {"osp_path", {{"type", "string"}, {"description", "Optional Outfit Studio .osp project"}}},
                {"osd_path", {{"type", "string"}, {"description", "Optional .osd slider data the .osp names"}}},
                {"tri_path", {{"type", "string"}, {"description", "Optional .tri morph file"}}},
                {"set", {{"type", "string"}, {"description", "Slider set name when the .osp holds several"}}}
            }, nlohmann::json::array({"nif_path"}))},
            "nif", "SliderList", {"nif_path", "osp_path", "osd_path", "tri_path", "set"},
            {{"nif_path", PathUse::Read, PathForm::Single}, {"osp_path", PathUse::Read, PathForm::Single},
             {"osd_path", PathUse::Read, PathForm::Single}, {"tri_path", PathUse::Read, PathForm::Single}})) return false;
    if (!add({
            "nif_slider_apply",
            "Apply several sliders to every shape of a NIF at once and write the result to out_nif, a new file: the source is "
            "never overwritten and an out_nif equal to nif_path is refused. sliders is [{name, weight}] with weights from 0 to "
            "1; a name resolves against the .osp first, then the .tri. An invert slider applies 1 - weight, so it moves at "
            "weight 0. Morph sliders run first, then uv sliders (which move texture coordinates), then zap sliders: a zap "
            "slider with weight above 0.5 removes its vertices and the faces that use them. With dry_run true nothing is "
            "written and out_nif may be left out; the reply carries the numeric preview for each changed shape (moved "
            "vertices, largest move, bounding box before and after, moved UVs, zapped vertices, removed triangles).",
            objectSchema({
                {"nif_path", {{"type", "string"}, {"description", "Path to the body NIF to read"}}},
                {"out_nif", {{"type", "string"}, {"description", "Path to write the slid NIF; required unless dry_run"}}},
                {"osp_path", {{"type", "string"}, {"description", "Outfit Studio .osp project"}}},
                {"osd_path", {{"type", "string"}, {"description", "The .osd slider data the .osp names"}}},
                {"tri_path", {{"type", "string"}, {"description", "Optional .tri morph file"}}},
                {"set", {{"type", "string"}, {"description", "Slider set name when the .osp holds several"}}},
                {"sliders", {{"type", "array"},
                             {"items", {{"type", "object"}}},
                             {"description", "[{name, weight}] with weight from 0 to 1"}}},
                {"dry_run", {{"type", "boolean"}, {"description", "Preview only; write nothing. Default false."}}},
                {"overwrite", {{"type", "boolean"}, {"description", "Replace an existing out_nif (never the source). Default false."}}},
                {"expected_source", {{"type", "string"}, {"description", "sha256 of the NIF as it was loaded; a mismatch refuses the save"}}}
            }, nlohmann::json::array({"nif_path", "sliders"}))},
            "nif", "SliderApply",
            {"nif_path", "out_nif", "osp_path", "osd_path", "tri_path", "set", "sliders", "dry_run", "overwrite",
             "expected_source"},
            {{"nif_path", PathUse::Read, PathForm::Single}, {"out_nif", PathUse::Write, PathForm::Single},
             {"osp_path", PathUse::Read, PathForm::Single}, {"osd_path", PathUse::Read, PathForm::Single},
             {"tri_path", PathUse::Read, PathForm::Single}})) return false;
    if (!add({
            "nif_outfit_conform",
            "Conform an outfit NIF to a body surface and write the result to out_nif, a new file: neither source is overwritten. "
            "Each chosen outfit shape (blocks, default every tri-shape) moves toward the body shape at body_block: mode "
            "push_out (default) lifts only vertices that sit under the surface plus offset, snap puts every vertex on "
            "surface plus offset; max_distance 0 means no limit. With sliders (and osp_path, osd_path or tri_path for the "
            "body) the body is slid in memory first, so the outfit fits the slid body without saving it. With dry_run true "
            "nothing is written and the reply carries the numeric preview per outfit shape.",
            objectSchema({
                {"nif_path", {{"type", "string"}, {"description", "Path to the outfit NIF to conform"}}},
                {"out_nif", {{"type", "string"}, {"description", "Path to write the conformed NIF; required unless dry_run"}}},
                {"body_path", {{"type", "string"}, {"description", "Path to the body NIF the outfit conforms to"}}},
                {"body_block", {{"type", "integer"}, {"minimum", 0}, {"description", "Tri-shape block id of the body surface"}}},
                {"blocks", {{"type", "array"},
                            {"items", {{"type", "integer"}, {"minimum", 0}}},
                            {"description", "Outfit tri-shape block ids to conform. Default: every tri-shape."}}},
                {"mode", {{"type", "string"}, {"enum", nlohmann::json::array({"push_out", "snap"})}, {"description", "Default push_out"}}},
                {"offset", {{"type", "number"}, {"description", "Distance kept from the surface along its normal. Default 0."}}},
                {"max_distance", {{"type", "number"}, {"minimum", 0}, {"description", "Ignore vertices farther than this from the body. Default 0 (no limit)."}}},
                {"osp_path", {{"type", "string"}, {"description", "Optional body .osp project, used with sliders"}}},
                {"osd_path", {{"type", "string"}, {"description", "Optional body .osd slider data"}}},
                {"tri_path", {{"type", "string"}, {"description", "Optional body .tri morph file"}}},
                {"set", {{"type", "string"}, {"description", "Slider set name when the .osp holds several"}}},
                {"sliders", {{"type", "array"},
                             {"items", {{"type", "object"}}},
                             {"description", "Optional [{name, weight}] applied to the body in memory first"}}},
                {"dry_run", {{"type", "boolean"}, {"description", "Preview only; write nothing. Default false."}}},
                {"overwrite", {{"type", "boolean"}, {"description", "Replace an existing out_nif (never a source). Default false."}}},
                {"expected_source", {{"type", "string"}, {"description", "sha256 of the outfit NIF as it was loaded; a mismatch refuses the save"}}}
            }, nlohmann::json::array({"nif_path", "body_path", "body_block"}))},
            "nif", "SliderConform",
            {"nif_path", "out_nif", "body_path", "body_block", "blocks", "mode", "offset", "max_distance", "osp_path",
             "osd_path", "tri_path", "set", "sliders", "dry_run", "overwrite", "expected_source"},
            {{"nif_path", PathUse::Read, PathForm::Single}, {"out_nif", PathUse::Write, PathForm::Single},
             {"body_path", PathUse::Read, PathForm::Single}, {"osp_path", PathUse::Read, PathForm::Single},
             {"osd_path", PathUse::Read, PathForm::Single}, {"tri_path", PathUse::Read, PathForm::Single}})) return false;
    if (!add({
            "nif_slider_presets",
            "Read a BodySlide slider preset XML file and list its presets: each preset's name, slider set, groups and, per "
            "slider, its small and big values in percent. Nothing is written.",
            objectSchema({
                {"preset_path", {{"type", "string"}, {"description", "Path to a BodySlide SliderPresets XML file"}}}
            }, nlohmann::json::array({"preset_path"}))},
            "nif", "SliderPresets", {"preset_path"},
            {{"preset_path", PathUse::Read, PathForm::Single}})) return false;
    if (!add({
            "nif_slider_preset_weights",
            "Turn one preset of a BodySlide preset file into nif_slider_apply weights for a NIF and its slider sources. size "
            "big (default) or small picks the preset value; a slider the preset leaves out takes its .osp default. The reply "
            "lists the weights, the preset sliders the sources do not know (unknown) and those that move no shape "
            "(skipped). Nothing is written.",
            objectSchema({
                {"nif_path", {{"type", "string"}, {"description", "Path to the NIF the sliders move"}}},
                {"preset_path", {{"type", "string"}, {"description", "Path to a BodySlide SliderPresets XML file"}}},
                {"preset", {{"type", "string"}, {"description", "Preset name; may be left out when the file holds one"}}},
                {"size", {{"type", "string"}, {"enum", nlohmann::json::array({"big", "small"})}, {"description", "Default big"}}},
                {"osp_path", {{"type", "string"}, {"description", "Outfit Studio .osp project"}}},
                {"osd_path", {{"type", "string"}, {"description", "The .osd slider data the .osp names"}}},
                {"tri_path", {{"type", "string"}, {"description", "Optional .tri morph file"}}},
                {"set", {{"type", "string"}, {"description", "Slider set name when the .osp holds several"}}}
            }, nlohmann::json::array({"nif_path", "preset_path"}))},
            "nif", "SliderPresetWeights",
            {"nif_path", "preset_path", "preset", "size", "osp_path", "osd_path", "tri_path", "set"},
            {{"nif_path", PathUse::Read, PathForm::Single}, {"preset_path", PathUse::Read, PathForm::Single},
             {"osp_path", PathUse::Read, PathForm::Single}, {"osd_path", PathUse::Read, PathForm::Single},
             {"tri_path", PathUse::Read, PathForm::Single}})) return false;
    if (!add({
            "nif_slider_preset_save",
            "Save slider weights as a named preset in a BodySlide preset XML file. Other presets in the file are kept; a "
            "preset with the same name is replaced only with overwrite, and the replaced file gets a rotating backup. "
            "sliders is [{name, weight}] with weights from 0 to 1, stored as percent under size big (default) or small.",
            objectSchema({
                {"preset_path", {{"type", "string"}, {"description", "Preset XML file to create or update"}}},
                {"name", {{"type", "string"}, {"description", "Preset name"}}},
                {"size", {{"type", "string"}, {"enum", nlohmann::json::array({"big", "small"})}, {"description", "Default big"}}},
                {"set", {{"type", "string"}, {"description", "Slider set the preset belongs to"}}},
                {"sliders", {{"type", "array"},
                             {"items", {{"type", "object"}}},
                             {"description", "[{name, weight}] with weight from 0 to 1"}}},
                {"overwrite", {{"type", "boolean"}, {"description", "Replace a preset of the same name. Default false."}}}
            }, nlohmann::json::array({"preset_path", "name", "sliders"}))},
            "nif", "SliderSavePreset", {"preset_path", "name", "size", "set", "sliders", "overwrite"},
            {{"preset_path", PathUse::Write, PathForm::Single}})) return false;
    if (!add({
            "nif_slider_batch_build",
            "BodySlide batch build: for every slider set in the named .osp files (or only those in sets), read its source "
            "NIF and .osd files under shape_data_dir (the BodySlide ShapeData folder), apply the chosen preset (or each "
            "slider's .osp default) and write OutputPath/OutputFile.nif under data_dir. A set that fails is reported and the "
            "others still build. With dry_run true nothing is written and data_dir may be left out.",
            objectSchema({
                {"osp_paths", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Outfit Studio .osp projects"}}},
                {"sets", {{"type", "array"}, {"items", {{"type", "string"}}}, {"description", "Only these set names. Default: every set."}}},
                {"shape_data_dir", {{"type", "string"}, {"description", "BodySlide ShapeData folder the sets' DataFolder paths are under"}}},
                {"data_dir", {{"type", "string"}, {"description", "Folder the built NIFs are written under (usually Data)"}}},
                {"preset_path", {{"type", "string"}, {"description", "Optional BodySlide SliderPresets XML file"}}},
                {"preset", {{"type", "string"}, {"description", "Preset name; may be left out when the file holds one"}}},
                {"size", {{"type", "string"}, {"enum", nlohmann::json::array({"big", "small"})}, {"description", "Default big"}}},
                {"dry_run", {{"type", "boolean"}, {"description", "Preview only; write nothing. Default false."}}},
                {"overwrite", {{"type", "boolean"}, {"description", "Replace NIFs that already exist. Default false."}}}
            }, nlohmann::json::array({"osp_paths", "shape_data_dir"}))},
            "nif", "SliderBatchBuild",
            {"osp_paths", "sets", "shape_data_dir", "data_dir", "preset_path", "preset", "size", "dry_run", "overwrite"},
            {{"osp_paths", PathUse::Read, PathForm::JsonList}, {"shape_data_dir", PathUse::Read, PathForm::Single},
             {"data_dir", PathUse::Write, PathForm::Single}, {"preset_path", PathUse::Read, PathForm::Single}})) return false;
    return true;
}
