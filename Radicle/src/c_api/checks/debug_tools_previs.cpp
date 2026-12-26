#include "debug_tools_plugins.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/policy/official.hpp>
#include <fo4/previs/detect.hpp>
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <expected>
#include <fstream>
#include <iterator>
#include <map>
#include <regex>

namespace radicle_debug_tools {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t kMaxTableBytes = 4u << 20;
constexpr std::size_t kRowsPerClass = 15;
constexpr const char* kPinnedName = "vanilla_1_11_240_broken.tsv";

using BrokenCells = std::map<std::string, std::string>;

struct BrokenCellTable {
  std::string build;
  BrokenCells cells;
};

struct BrokenCellDiff {
  std::vector<std::string> missing;
  std::vector<std::string> extra;
  std::vector<std::string> different;

  bool equal() const { return missing.empty() && extra.empty() && different.empty(); }
};

std::string buildIn(const std::string& line) {
    static const std::regex quad(R"((\d+\.\d+\.\d+\.\d+))");
    std::smatch match;
    return std::regex_search(line, match, quad) ? match[1].str() : std::string{};
}

std::expected<BrokenCellTable, std::string> parseBrokenCellTable(std::string_view text) {
    BrokenCellTable table;
    std::size_t at = 0;
    std::size_t lineNumber = 0;
    while (at < text.size()) {
        ++lineNumber;
        auto end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        auto line = text.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (line.front() == '#') {
            if (table.build.empty()) table.build = buildIn(std::string(line));
            continue;
        }
        const auto tab = line.find('\t');
        if (tab == std::string_view::npos) {
            return std::unexpected("line " + std::to_string(lineNumber) + " has no tab");
        }
        if (!table.cells.emplace(std::string(line.substr(0, tab)), std::string(line.substr(tab + 1))).second) {
            return std::unexpected("line " + std::to_string(lineNumber) + " repeats a cell");
        }
    }
    return table;
}

BrokenCellDiff compareBrokenCells(const BrokenCells& pinned, const BrokenCells& actual) {
    BrokenCellDiff diff;
    for (const auto& [cell, codes] : pinned) {
        const auto found = actual.find(cell);
        if (found == actual.end()) {
            diff.missing.push_back(cell + " " + codes);
        } else if (found->second != codes) {
            diff.different.push_back(cell + " reported " + found->second + ", pinned " + codes);
        }
    }
    for (const auto& [cell, codes] : actual) {
        if (!pinned.contains(cell)) diff.extra.push_back(cell + " " + codes);
    }
    return diff;
}

// Constraint: the joined code string is compared verbatim with the pinned column, so the sort and the comma are the gate's.
std::string issueCodes(const fo4::previs::CellPrevisStatus& status) {
    std::vector<std::string> codes;
    codes.reserve(status.issues.size());
    for (const auto& issue : status.issues) codes.emplace_back(fo4::previs::to_string(issue.code));
    std::sort(codes.begin(), codes.end());
    std::string joined;
    for (std::size_t i = 0; i < codes.size(); ++i) {
        if (i != 0) joined.push_back(',');
        joined += codes[i];
    }
    return joined;
}

void addClassRows(Row& d, const char* label, const std::vector<std::string>& rows) {
    for (std::size_t i = 0; i < rows.size() && i < kRowsPerClass; ++i) d.diff(std::string(label) + ": " + rows[i]);
    if (rows.size() > kRowsPerClass) {
        d.diff(std::string(label) + ": " + std::to_string(rows.size() - kRowsPerClass) + " more not listed");
    }
}

std::string orUnknown(const std::string& build) { return build.empty() ? std::string("unknown") : build; }

struct BaselineDiagnosis {
    BrokenCells actual;
    std::size_t cells = 0;
    std::size_t skipped = 0;
    std::size_t notRun = 0;
    std::vector<std::string> problems;
};

fs::path resolvePinnedBaselinePath(const Ctx& c) {
    auto custom = c.path("baseline");
    if (!custom.empty()) return custom;
    const auto exeDir = c.path("exeDir");
    if (!exeDir.empty()) return exeDir / "data" / "previs" / kPinnedName;
    return {};
}

std::pair<std::vector<fs::path>, std::string> collectOfficialBaselineMasters(const fs::path& dataDir) {
    std::error_code ec;
    std::vector<fs::path> paths;
    std::string missing;
    for (const auto name : fo4::policy::official_previs_baseline_masters()) {
        const auto path = dataDir / name;
        if (fs::is_regular_file(path, ec)) {
            paths.push_back(path);
        } else {
            missing += (missing.empty() ? "" : ", ") + std::string(name);
        }
    }
    return {std::move(paths), std::move(missing)};
}

BaselineDiagnosis diagnoseOfficialBaseline(const fs::path& dataDir, const std::vector<fs::path>& paths) {
    BaselineDiagnosis out;
    const auto environment = fo4::env::Environment::load(paths);
    const fs::path roots[]{dataDir};
    const auto data = fo4::previs::PrevisData::load(roots, environment);
    const auto report = fo4::previs::diagnose_load_order(environment, data.indexes());
    out.cells = report.size();
    for (const auto& diagnosis : report) {
        if (diagnosis.status.skip_unsupported) ++out.skipped;
        for (const auto& skip : diagnosis.status.skips) {
            if (skip.rfind("geometry check did not run", 0) == 0) ++out.notRun;
        }
        if (diagnosis.status.broken) out.actual.emplace(diagnosis.cell.to_string(), issueCodes(diagnosis.status));
    }
    out.problems = data.summary().problems;
    return out;
}

std::pair<const char*, std::string> formatBaselineOutcome(
    const BrokenCellDiff& diff,
    const BaselineDiagnosis& diag,
    const std::string& tableBuild,
    const std::string& installBuild,
    bool buildMatches) {
    std::string caveats;
    if (!buildMatches) {
        caveats += "The pinned list is for build " + orUnknown(tableBuild) + " and this install is build " +
                   orUnknown(installBuild) + ", so the two lists are not comparable. ";
    }
    if (!diag.problems.empty()) {
        caveats += std::to_string(diag.problems.size()) + " previs data problem(s) were reported while indexing (first: " +
                   diag.problems.front() + "), so the index is partial. ";
    }
    if (diag.notRun > 0) caveats += std::to_string(diag.notRun) + " cell(s) had a geometry check that did not run. ";
    const auto counts = std::to_string(diff.missing.size()) + " pinned cell(s) not reported, " +
                        std::to_string(diff.extra.size()) + " reported cell(s) not pinned, " +
                        std::to_string(diff.different.size()) + " with different codes. " + std::to_string(diag.skipped) +
                        " cell(s) were skipped as unsupported and are not compared. ";
    const bool complete = diag.problems.empty() && diag.notRun == 0;
    if (!diff.equal() && buildMatches && complete) {
        return {"fail", counts +
                            "Either the Data folder is not stock (the scan indexes every general archive and loose previs file in Data, so a mod installed straight into Data counts) or the diagnosis changed; this tool cannot tell which."};
    }
    if (!diff.equal() || !buildMatches || !complete) return {"unverified", counts + caveats};
    return {"pass", "The broken-cell list of the six official masters equals the pinned list. " + counts +
                        "This is the PrevisReal.VanillaLoadOrderGate diagnosis, not a check that the game accepts previs."};
}

}  // namespace

void previs_vanilla_baseline(Ctx& c, Row& d) {
    const auto finish = [&](const char* status, std::string detail) {
        d.set(status, std::move(detail));
    };
    std::error_code ec;
    const auto dataDir = c.path("dataDir");
    if (dataDir.empty() || !fs::is_directory(dataDir, ec)) {
        return finish("skip", "No Fallout 4 Data folder is configured or found, so there is no game data to check.");
    }
    const auto pinnedPath = resolvePinnedBaselinePath(c);
    if (pinnedPath.empty() || !fs::is_regular_file(pinnedPath, ec)) {
        return finish("skip", "The pinned broken-cell list was not found" +
                                  (pinnedPath.empty() ? std::string{} : " at " + fo4::io::utf8(pinnedPath)) +
                                  ". The packaged editor ships it in data/previs beside the exe; otherwise pass a baseline file.");
    }
    const auto size = fs::file_size(pinnedPath, ec);
    if (ec || size > kMaxTableBytes) {
        return finish("error", "The pinned list " + fo4::io::utf8(pinnedPath) + " could not be sized or is larger than 4 MiB.");
    }
    std::ifstream file(pinnedPath, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    auto table = parseBrokenCellTable(text);
    if (!table) return finish("error", "The pinned list " + fo4::io::utf8(pinnedPath) + " is unusable: " + table.error());

    auto [paths, missing] = collectOfficialBaselineMasters(dataDir);
    if (!missing.empty()) {
        return finish("skip", "The comparison needs the six official masters in the Data folder " + fo4::io::utf8(dataDir) +
                                  "; missing: " + missing + ".");
    }

    BaselineDiagnosis diag;
    try {
        diag = diagnoseOfficialBaseline(dataDir, paths);
    } catch (const std::exception& error) {
        return finish("error", std::string("The official masters could not be diagnosed: ") + error.what());
    }

    const auto build = c.param("gameBuild");
    const bool buildMatches = !build.empty() && !table->build.empty() && build == table->build;
    const auto diff = compareBrokenCells(table->cells, diag.actual);
    d.left = Side{"pinned list", fo4::io::utf8(pinnedPath),
                  std::to_string(table->cells.size()) + " broken cell(s), build " + orUnknown(table->build)};
    d.right = Side{"this install", fo4::io::utf8(dataDir),
                   std::to_string(diag.actual.size()) + " broken cell(s) of " + std::to_string(diag.cells) + ", build " +
                       orUnknown(build)};
    addClassRows(d, "pinned, not reported", diff.missing);
    addClassRows(d, "reported, not pinned", diff.extra);
    addClassRows(d, "different codes", diff.different);

    auto [status, detail] = formatBaselineOutcome(diff, diag, table->build, build, buildMatches);
    finish(status, std::move(detail));
}

}  // namespace radicle_debug_tools
