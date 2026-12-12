#include "McpTools.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace {

using fo4ide::app::AutoRootResolver;
using fo4ide::app::PathForm;
using fo4ide::app::PathUse;
using fo4ide::app::withPathPolicy;
using fo4ide::mcp::FunctionTool;
using fo4ide::mcp::ToolDefinition;

bool registerMcpTool(fo4ide::mcp::Registry& registry,
                     std::shared_ptr<fo4ide::mcp::Tool> tool,
                     const std::shared_ptr<spdlog::logger>& log) {
    auto registered = registry.registerTool(std::move(tool));
    if (registered) return true;
    log->error("MCP setup failed: {}", registered.error().message);
    return false;
}

nlohmann::json objectSchema(nlohmann::json properties,
                            nlohmann::json required = nlohmann::json::array()) {
    nlohmann::json schema{{"type", "object"}, {"properties", std::move(properties)}};
    if (!required.empty()) schema["required"] = std::move(required);
    schema["additionalProperties"] = false;
    return schema;
}

}

bool registerArchiveMcpTools(fo4ide::mcp::Registry& registry,
                             const fo4ide::rpc::Dispatcher& rpc,
                             const std::shared_ptr<spdlog::logger>& log,
                             const fo4ide::settings::SharedSettings& settings,
                             const AutoRootResolver& autoRoots) {
    const nlohmann::json packOptionProperties{
        {"shareData", {{"type", "boolean"}, {"default", true}}},
        {"splitMb", {{"type", "integer"}, {"minimum", 0}, {"maximum", 1048576}, {"default", 0}}},
        {"compressionMode", {{"type", "string"}, {"enum", nlohmann::json::array({"perType", "all", "none"})}}}
    };
    const auto packOptionsText = [](const nlohmann::json& args, bool compress, std::string& text) -> std::optional<std::string> {
        const auto mode = args.value("compressionMode", std::string(compress ? "perType" : "none"));
        if (mode != "perType" && mode != "all" && mode != "none") return "compressionMode must be perType, all or none";
        const auto split = args.value("splitMb", std::int64_t{0});
        if (split < 0 || split > (std::int64_t{1} << 20)) return "splitMb must be between 0 and 1048576";
        text = nlohmann::json{{"shareData", args.value("shareData", true)}, {"splitMb", split}, {"compression", mode}}.dump();
        return std::nullopt;
    };

    auto packProperties = nlohmann::json{
        {"sources", {{"type", "array"}, {"items", {{"type", "string"}}}, {"minItems", 1}}},
        {"output", {{"type", "string"}}},
        {"format", {{"type", "string"}, {"enum", nlohmann::json::array({"General", "DDS"})}}},
        {"rootDir", {{"type", "string"}}},
        {"compress", {{"type", "boolean"}, {"default", true}}}, {"overwrite", {{"type", "boolean"}, {"default", false}}}
    };
    packProperties.update(packOptionProperties);
    const auto packSchema = objectSchema(std::move(packProperties), nlohmann::json::array({"sources", "output", "rootDir"}));
    ToolDefinition archivePack{
        .name = "archive_pack",
        .description = "Pack folders into a Fallout 4 BA2 with the native Radicle packer. shareData (default true) stores identical files once, splitMb splits into numbered parts at that many megabytes (0 = one archive), compressionMode is perType (default: sound, music and string files stay stored), all or none; compress:false means none. Texture (DDS) archives always compress. Refuses an existing output unless overwrite is true and always refuses official archive names (Fallout4 - *, the official DLC archives, Creation Club ccXXXFO4NNN)",
        .inputSchema = packSchema
    };
    if (!registerMcpTool(
            registry,
            withPathPolicy(std::make_shared<FunctionTool>(std::move(archivePack), [&rpc, packOptionsText, schema = packSchema](const nlohmann::json& args) {
                if (const auto error = fo4ide::mcp::argumentError(schema, args)) return fo4ide::mcp::ToolResult{*error, true};
                std::string options;
                if (const auto error = packOptionsText(args, args.value("compress", true), options)) {
                    return fo4ide::mcp::ToolResult{*error, true};
                }
                const auto response = rpc.invoke({
                    "archive", "Pack",
                    nlohmann::json::array({
                        args.at("sources").dump(),
                        args.value("output", std::string{}),
                        args.value("format", std::string("General")),
                        args.value("rootDir", std::string{}),
                        args.value("compress", true), false, args.value("overwrite", false), options
                    })
                });
                return fo4ide::mcp::rpcToolResult(response);
            }), {{"sources", PathUse::Read, PathForm::JsonList}, {"output", PathUse::Write, PathForm::Single},
                 {"rootDir", PathUse::Read, PathForm::Single}}, settings, autoRoots),
            log)) return false;

    auto editProperties = nlohmann::json{
        {"archive_path", {{"type", "string"}}},
        {"output", {{"type", "string"}}},
        {"source_files", {{"type", "array"}, {"items", {{"type", "string"}}}}},
        {"archive_paths", {{"type", "array"}, {"items", {{"type", "string"}}}}},
        {"remove", {{"type", "array"}, {"items", {{"type", "string"}}}}},
        {"overwrite", {{"type", "boolean"}, {"default", false}}}
    };
    editProperties.update(packOptionProperties);
    const auto editSchema = objectSchema(std::move(editProperties), nlohmann::json::array({"archive_path", "output"}));
    ToolDefinition archiveEdit{
        .name = "archive_edit",
        .description = "Edit a BA2 by rebuilding it into output (the same path as archive_path with overwrite:true edits in place). source_files[i] is written into the archive as archive_paths[i] (replacing that entry or adding it) and every name in remove is deleted; untouched files keep their stored bytes. shareData, splitMb and compressionMode work as in archive_pack. Refuses an existing output unless overwrite is true and always refuses official archive names",
        .inputSchema = editSchema
    };
    if (!registerMcpTool(
            registry,
            withPathPolicy(std::make_shared<FunctionTool>(std::move(archiveEdit), [&rpc, packOptionsText, schema = editSchema](const nlohmann::json& args) {
                if (const auto error = fo4ide::mcp::argumentError(schema, args)) return fo4ide::mcp::ToolResult{*error, true};
                const auto sources = args.value("source_files", nlohmann::json::array());
                const auto names = args.value("archive_paths", nlohmann::json::array());
                if (sources.size() != names.size()) {
                    return fo4ide::mcp::ToolResult{"source_files and archive_paths must have the same length", true};
                }
                nlohmann::json edits = nlohmann::json::array();
                for (std::size_t i = 0; i < sources.size(); ++i) {
                    edits.push_back({{"relativePath", names[i]}, {"sourcePath", sources[i]}});
                }
                for (const auto& name : args.value("remove", nlohmann::json::array())) {
                    edits.push_back({{"relativePath", name}, {"remove", true}});
                }
                std::string options;
                if (const auto error = packOptionsText(args, true, options)) return fo4ide::mcp::ToolResult{*error, true};
                const auto response = rpc.invoke({
                    "archive", "Edit",
                    nlohmann::json::array({
                        args.at("archive_path"), edits.dump(), args.at("output"), options, false, args.value("overwrite", false)
                    })
                });
                return fo4ide::mcp::rpcToolResult(response);
            }), {{"archive_path", PathUse::Read, PathForm::Single}, {"output", PathUse::Write, PathForm::Single},
                 {"source_files", PathUse::Read, PathForm::JsonList}}, settings, autoRoots),
            log)) return false;
    return true;
}
