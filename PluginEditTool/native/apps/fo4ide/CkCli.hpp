#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "CliModes.hpp"

namespace fo4ide::app {

enum class CkMode { None, Previs, BuildCdx, CompilePapyrus, CompressPsg, ExportFacegen, ListRecords };

struct CkArgs {
    CkMode mode{CkMode::None};
    std::string subject;
    std::vector<std::string> cells;
    std::vector<std::string> npcs;
    std::string worldspace;
    std::string source;
    std::string imports;
    std::string output;
    std::string flags;
    std::string filter;
    bool json{false};
    bool dryRun{false};
    bool release{false};
    bool noDebugInfo{false};
    std::string error;
};

struct CkOutcome {
    int exitCode{0};
    nlohmann::json data = nlohmann::json::object();
    std::string text;
    std::string note;
    std::string error;
};

struct RecordFilterSpec {
    std::string text;
    std::string signatures;
    std::string plugin;
    std::string categories;
    std::string roles;
    bool deleted{false};
    bool itm{false};
    std::string flags;
    std::string baseSignatures;
};

// Invariant: the result is the error text, empty only when the spec is valid and has a criterion.
std::string parseRecordFilterSpec(const std::string& spec, RecordFilterSpec& filter);
void appendFilterSpec(std::string& filter, std::string_view spec);
std::string percentEncode(std::string_view text);

bool parseCkArgs(int argc, char** argv, CkArgs& args);

CkOutcome runPrevisGenerate(plugin::RadiclePluginBackend& backend, const CkArgs& args);
CkOutcome runBuildCdx(plugin::RadiclePluginBackend& backend, const CkArgs& args);
CkOutcome runCompressPsg(plugin::RadiclePluginBackend& backend, const CkArgs& args);
CkOutcome runExportFacegen(plugin::RadiclePluginBackend& backend, const CkArgs& args);
CkOutcome runListRecords(plugin::RadiclePluginBackend& backend, const RecordFilterSpec& filter);
CkOutcome runCompilePapyrus(const CkArgs& args, const settings::Settings& settings,
                            const std::filesystem::path& executable);

CkOutcome runCkMode(const CkArgs& ck, const CliArgs& args, const settings::Settings& settings,
                    const std::filesystem::path& executable);

void printCkOutcome(const CkArgs& ck, const CkOutcome& outcome, std::ostream& out, std::ostream& err);

void ckUsage(std::ostream& out);

}
