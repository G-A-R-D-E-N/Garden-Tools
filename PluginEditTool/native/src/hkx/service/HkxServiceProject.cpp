#include <fo4ide/hkx/HkxService.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/hkx/project_index.hpp>
#include <fo4/hkx/subgraph.hpp>
#include <fo4/plugin_core/reader.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

Result<std::uint32_t> subgraphFormId(std::string_view text) {
    std::string_view body = text;
    int base = 10;
    if (body.size() > 2 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X')) {
        body.remove_prefix(2);
        base = 16;
    }
    if (body.empty()) {
        return std::unexpected(Error{"InvalidFormId", "form id is empty"});
    }
    std::uint64_t value = 0;
    const char* const begin = body.data();
    const char* const end = begin + body.size();
    const auto [stop, error] = std::from_chars(begin, end, value, base);
    if (error != std::errc{} || stop != end || value > 0xFFFFFFFFull) {
        return std::unexpected(Error{"InvalidFormId",
                                     "form id must be a local form ID, decimal or 0x hex"});
    }
    if (value == 0) {
        return std::unexpected(Error{"InvalidFormId", "form id must not be zero"});
    }
    return static_cast<std::uint32_t>(value);
}

std::string hexFormId(std::uint32_t value) {
    std::ostringstream out;
    out << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << value;
    return out.str();
}

void addSourceNotes(nlohmann::json& reply, const std::vector<std::string>& notes) {
    for (const auto& note : notes) reply["notes"].push_back(note);
}

void addSubgraphManifest(nlohmann::json& reply, std::uint64_t manifestId,
                         const fo4::archive::AssetResolver& assets, const std::string& where) {
    const std::string inner = fo4::hkx::subgraph_manifest_path(manifestId);

    const auto manifest = fo4::hkx::read_subgraph_manifest(assets, manifestId);
    if (!manifest) {
        reply["notes"].push_back("no " + inner + " under " + where +
                                  " as a loose file or inside its .ba2 archives");
        return;
    }

    const auto parsed = fo4::hkx::parse_animation_file_data(manifest->text);
    if (!parsed) {
        reply["notes"].push_back("the manifest " + inner +
                                  " does not read as an AnimationFileData file");
        return;
    }

    std::size_t present = 0;
    std::vector<std::string> unresolved;
    for (const auto& animation : parsed->animation_paths) {
        if (fo4::hkx::animation_exists(assets, animation)) {
            ++present;
            continue;
        }
        unresolved.push_back(animation);
    }

    reply["manifest"] = {
        {"id", parsed->id},
        {"source", manifest->source},
        {"path", inner},
        {"behavior_paths", parsed->behavior_paths},
        {"animation_paths", parsed->animation_paths},
        {"present", present},
        {"unresolved", std::move(unresolved)},
    };
}

}

Result<nlohmann::json> HkxService::subgraph(const std::filesystem::path& pluginPath,
                                            std::string_view formIdText,
                                            const std::filesystem::path& dataFolder) const {
    if (auto readable = requireFile(pluginPath, "plugin"); !readable) {
        return std::unexpected(readable.error());
    }
    const auto formId = subgraphFormId(formIdText);
    if (!formId) return std::unexpected(formId.error());

    fo4::Plugin plugin;
    try {
        plugin = fo4::read_plugin_file(pluginPath);
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"PluginUnreadable",
                                     "could not read " + pluginPath.string() + ": " + ex.what()});
    }

    const fo4::Record* race = fo4::find_record(plugin, fo4::RawFormId{*formId});
    if (race == nullptr) {
        return std::unexpected(Error{"RecordNotFound", "no record " + hexFormId(*formId) + " in " +
                                                           pluginPath.string()});
    }
    if (race->header.signature.view() != "RACE") {
        return std::unexpected(Error{"InvalidRecord",
                                     hexFormId(*formId) + " is a " +
                                         race->header.signature.to_string() +
                                         " record; an animation set is read from RACE"});
    }

    const auto set = fo4::hkx::race_animation_set(*race);
    nlohmann::json reply{
        {"plugin", pluginPath.string()},
        {"race", hexFormId(*formId)},
        {"behavior_graphs", set.behavior_graphs},
        {"path_prefixes", set.path_prefixes},
        {"subgraph_ids", nlohmann::json::array()},
        {"manifest", nullptr},
        {"notes", nlohmann::json::array()},
    };
    for (const auto& found : set.subgraphs) reply["subgraph_ids"].push_back(found.id);

    if (set.behavior_graphs.empty()) {
        reply["notes"].push_back("the record names no behaviour graph (SGNM)");
    } else if (set.subgraphs.empty()) {
        reply["notes"].push_back("the record names " +
                                  std::to_string(set.behavior_graphs.size()) +
                                  " behaviour graphs and does not group the animation path prefixes "
                                  "per graph, so no subgraph id is computed");
    }
    if (dataFolder.empty()) {
        reply["notes"].push_back(
            "no data folder was given, so no AnimationFileData manifest was read");
        return reply;
    }
    if (!std::filesystem::is_directory(dataFolder)) {
        return std::unexpected(Error{"DataFolderNotFound",
                                     "data folder not found: " + dataFolder.string()});
    }
    if (set.subgraphs.empty()) return reply;

    const auto assets = openAssets(dataFolder, {}, {});
    if (!assets) return std::unexpected(assets.error());
    addSourceNotes(reply, assets->notes);
    addSubgraphManifest(reply, set.subgraphs.front().id, assets->resolver, dataFolder.string());
    return reply;
}

Result<nlohmann::json> HkxService::subgraphManifest(std::string_view idText, std::string_view behaviorPath,
                                                    const std::vector<std::string>& pathPrefixes,
                                                    const std::filesystem::path& dataFolder,
                                                    const std::filesystem::path& mo2InstanceDir,
                                                    std::string_view mo2Profile) const {
    const bool hasId = !idText.empty();
    const bool hasBehavior = !behaviorPath.empty();
    if (hasId == hasBehavior) {
        return std::unexpected(Error{"InvalidSubgraph", "give either id or behavior_path, not both and not neither"});
    }
    std::uint64_t id = 0;
    if (hasId) {
        const char* const begin = idText.data();
        const char* const end = begin + idText.size();
        const auto [stop, error] = std::from_chars(begin, end, id, 10);
        if (error != std::errc{} || stop != end) {
            return std::unexpected(Error{"InvalidSubgraph", "id must be a decimal unsigned 64-bit number"});
        }
    } else {
        if (pathPrefixes.empty()) {
            return std::unexpected(Error{"InvalidSubgraph", "behavior_path needs at least one path prefix"});
        }
        id = fo4::hkx::subgraph_id(behaviorPath, pathPrefixes);
    }

    nlohmann::json reply{
        {"id", id},
        {"id_source", hasId ? "given" : "computed"},
        {"behavior_path", std::string(behaviorPath)},
        {"path_prefixes", pathPrefixes},
        {"manifest", nullptr},
        {"notes", nlohmann::json::array()},
    };
    if (dataFolder.empty() && mo2InstanceDir.empty()) {
        reply["notes"].push_back("no data folder was given, so no AnimationFileData manifest was read");
        return reply;
    }
    const auto assets = openAssets(dataFolder, mo2InstanceDir, mo2Profile);
    if (!assets) return std::unexpected(assets.error());
    addSourceNotes(reply, assets->notes);
    addSubgraphManifest(reply, id, assets->resolver,
                        mo2InstanceDir.empty() ? dataFolder.string() : "the MO2 instance " + mo2InstanceDir.string());
    return reply;
}

namespace {

nlohmann::json chainLinkJson(const fo4::hkx::HkxChainLink& link) {
    return {
        {"role", link.role},
        {"declared", link.declared},
        {"resolved", link.resolved},
        {"source", link.source},
        {"exists", link.exists},
        {"blocked", link.blocked},
        {"note", link.note},
    };
}

nlohmann::json chainJson(const fo4::hkx::HkxProjectChain& chain) {
    nlohmann::json links = nlohmann::json::array();
    for (const auto& link : chain.links) links.push_back(chainLinkJson(link));
    nlohmann::json animations = nlohmann::json::array();
    for (const auto& animation : chain.animations) animations.push_back(chainLinkJson(animation));
    return {
        {"root", chain.root},
        {"links", std::move(links)},
        {"animations", std::move(animations)},
        {"problems", chain.problems},
        {"warnings", chain.warnings},
    };
}

}

Result<nlohmann::json> HkxService::projectChain(std::string_view hkxPath, const std::filesystem::path& dataFolder,
                                                const std::filesystem::path& mo2InstanceDir,
                                                std::string_view mo2Profile) const {
    const auto assets = openAssets(dataFolder, mo2InstanceDir, mo2Profile);
    if (!assets) return std::unexpected(assets.error());
    auto reply = chainJson(fo4::hkx::resolve_project_chain(assets->resolver, hkxPath));
    reply["ok"] = reply["problems"].empty();
    reply["notes"] = nlohmann::json::array();
    addSourceNotes(reply, assets->notes);
    return reply;
}

Result<nlohmann::json> HkxService::projectCheck(std::string_view hkxPath, const std::filesystem::path& dataFolder,
                                                const std::filesystem::path& mo2InstanceDir,
                                                std::string_view mo2Profile, std::size_t fileLimit,
                                                std::string_view reportFormat) const {
    if (!reportFormat.empty() && reportFormat != "csv" && reportFormat != "html") {
        return std::unexpected(Error{"InvalidFormat", "format must be csv or html, or empty for none"});
    }
    const auto assets = openAssets(dataFolder, mo2InstanceDir, mo2Profile);
    if (!assets) return std::unexpected(assets.error());
    const auto chain = fo4::hkx::resolve_project_chain(assets->resolver, hkxPath);
    const auto check = fo4::hkx::check_project_behaviors(assets->resolver, chain, fileLimit);

    std::size_t errors = 0;
    std::size_t warnings = 0;
    nlohmann::json findings = nlohmann::json::array();
    for (const auto& finding : check.findings) {
        (finding.level == "error" ? errors : warnings) += 1;
        findings.push_back({{"file", finding.file}, {"level", finding.level}, {"code", finding.code}, {"message", finding.message}});
    }
    const auto findingJson = [&check](std::size_t at) {
        const auto& finding = check.findings[at];
        return nlohmann::json{{"severity", finding.level}, {"code", finding.code}, {"message", finding.message}};
    };
    std::size_t reportErrors = 0;
    std::size_t reportWarnings = 0;
    nlohmann::json reportFiles = nlohmann::json::array();
    for (const auto& file : check.per_file) {
        reportErrors += file.errors;
        reportWarnings += file.warnings;
        nlohmann::json losses = nlohmann::json::array();
        for (const auto& loss : file.round_trip) {
            losses.push_back({{"kind", loss.kind}, {"object_id", nullptr}, {"member", nullptr}, {"message", loss.message}, {"blocks_save", true}});
        }
        nlohmann::json fileFindings = nlohmann::json::array();
        if (file.error.empty()) {
            for (std::size_t at = file.first_finding; at < file.first_finding + file.finding_count; ++at) {
                fileFindings.push_back(findingJson(at));
            }
        }
        reportFiles.push_back({{"path", file.path},
                               {"name", file.name},
                               {"unreadable", file.error.empty() ? nlohmann::json(nullptr) : nlohmann::json(file.error)},
                               {"errors", file.errors},
                               {"warnings", file.warnings},
                               {"round_trip_losses", std::move(losses)},
                               {"findings", std::move(fileFindings)}});
    }
    nlohmann::json projectFindings = nlohmann::json::array();
    for (std::size_t at = 0; at < fo4::hkx::project_finding_count(check); ++at) {
        auto entry = findingJson(at);
        entry["file"] = check.findings[at].file;
        projectFindings.push_back(std::move(entry));
    }
    const std::size_t unreadable = fo4::hkx::unreadable_files(check);
    const std::size_t losses = fo4::hkx::round_trip_losses(check);
    const std::size_t lossyFiles = fo4::hkx::files_with_round_trip_losses(check);
    const bool weapon_probe_incomplete = std::any_of(check.findings.begin(), check.findings.end(),
                                                     [](const fo4::hkx::HkxCheckFinding& finding) {
                                                         return finding.code == "chain.weapon_probe_failed";
                                                     });
    const std::string summary = fo4::hkx::describe_project_check(check);
    nlohmann::json report{
        {"project", chain.root},
        {"summary", summary},
        {"truncated", check.truncated},
        {"totals", {{"files", check.per_file.size()},
                    {"readable", check.per_file.size() - unreadable},
                    {"unreadable", unreadable},
                    {"errors", reportErrors},
                    {"warnings", reportWarnings},
                    {"round_trip_losses", losses},
                    {"files_with_round_trip_losses", lossyFiles}}},
        {"files", std::move(reportFiles)},
        {"project_findings", std::move(projectFindings)},
    };
    nlohmann::json reply{
        {"root", chain.root},
        {"chain_problems", chain.problems},
        {"chain_warnings", chain.warnings},
        {"files", check.files},
        {"read", check.read},
        {"truncated", check.truncated},
        {"complete", !check.truncated && !weapon_probe_incomplete},
        {"errors", errors},
        {"warnings", warnings},
        {"findings", std::move(findings)},
        {"unreadable", unreadable},
        {"round_trip_losses", losses},
        {"files_with_round_trip_losses", lossyFiles},
        {"summary", summary},
        {"report", std::move(report)},
        {"ok", chain.problems.empty() && errors == 0 && losses == 0 && !check.truncated && !weapon_probe_incomplete},
        {"notes", nlohmann::json::array()},
    };
    if (!reportFormat.empty()) {
        reply["format"] = std::string(reportFormat);
        reply["rendered"] = fo4::hkx::render_project_report(
            chain, check, reportFormat == "csv" ? fo4::hkx::HkxReportFormat::Csv : fo4::hkx::HkxReportFormat::Html);
    }
    addSourceNotes(reply, assets->notes);
    return reply;
}

namespace {

nlohmann::json projectFileJson(const fo4::hkx::HkxProjectFile& file) {
    auto classes = nlohmann::json::array();
    for (const auto& name : file.classes) classes.push_back(name);
    return nlohmann::json{
        {"name", file.name},
        {"object_count", file.object_count},
        {"behavior_objects", file.behavior_objects},
        {"animation_objects", file.animation_objects},
        {"skeleton_objects", file.skeleton_objects},
        {"behavior_hash", std::to_string(file.behavior_hash)},
        {"classes", std::move(classes)},
    };
}

}

Result<nlohmann::json> HkxService::projectIndex(const std::filesystem::path& rootPath,
                                                std::string_view query,
                                                std::size_t limit) const {
    std::error_code ec;
    if (rootPath.empty() || !std::filesystem::is_directory(rootPath, ec)) {
        return std::unexpected(Error{"InvalidPath", "project root is not a directory: " + rootPath.string()});
    }

    fo4::hkx::HkxProjectIndex index;
    std::size_t scanned = 0;
    bool truncated = false;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(
             rootPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) break;
        std::error_code fileError;
        if (!entry.is_regular_file(fileError) || entry.path().extension() != ".hkx") continue;
        if (scanned >= limit) {
            truncated = true;
            break;
        }
        ++scanned;
        ++index.file_count;
        auto bytes = readBytes(entry.path());
        if (!bytes) {
            fo4::hkx::HkxProjectFile failed;
            failed.name = entry.path().string();
            failed.error = bytes.error().message;
            index.unreadable.push_back(std::move(failed));
            continue;
        }
        auto file = fo4::hkx::index_project_file(entry.path().string(), *bytes);
        if (file.read_ok) {
            index.files.push_back(std::move(file));
            ++index.read_count;
        } else {
            index.unreadable.push_back(std::move(file));
        }
    }
    if (truncated) index.diagnostics.push_back("scan stopped after " + std::to_string(scanned) + " files");

    auto files = nlohmann::json::array();
    for (const auto& file : index.files) files.push_back(projectFileJson(file));
    auto unreadable = nlohmann::json::array();
    for (const auto& file : index.unreadable) unreadable.push_back({{"name", file.name}, {"error", file.error}});
    auto duplicates = nlohmann::json::array();
    for (const auto& group : fo4::hkx::duplicate_behavior_groups(index)) {
        auto names = nlohmann::json::array();
        for (const std::size_t at : group) names.push_back(index.files[at].name);
        duplicates.push_back(std::move(names));
    }
    auto matches = nlohmann::json::array();
    for (const std::size_t at : fo4::hkx::search_project_index(index, query)) {
        matches.push_back(index.files[at].name);
    }
    auto diagnostics = nlohmann::json::array();
    for (const auto& line : index.diagnostics) diagnostics.push_back(line);
    return nlohmann::json{
        {"root", rootPath.string()},
        {"query", std::string(query)},
        {"file_count", index.file_count},
        {"read_count", index.read_count},
        {"matches", std::move(matches)},
        {"files", std::move(files)},
        {"unreadable", std::move(unreadable)},
        {"duplicates", std::move(duplicates)},
        {"diagnostics", std::move(diagnostics)},
    };
}

}
