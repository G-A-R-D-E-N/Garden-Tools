#include "CkCli.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <expected>
#include <ostream>
#include <regex>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

#include <fo4/papyrus/analysis_service.hpp>

#include <fo4ide/tools/ToolLocator.hpp>

namespace fo4ide::app {
namespace {

namespace fs = std::filesystem;

constexpr int k_exit_ok = 0;
constexpr int k_exit_partial = 1;
constexpr int k_exit_cannot_run = 2;
constexpr std::size_t k_cell_page = 1000;
constexpr std::size_t k_search_limit = 500;
constexpr std::array<std::string_view, 6> k_filter_categories{
    "only_one", "no_conflict", "benign", "override", "conflict", "critical"};
constexpr std::array<std::string_view, 6> k_filter_roles{
    "master", "identical_to_master", "override", "identical_to_master_wins", "wins", "loses"};
constexpr std::array<std::string_view, 4> k_filter_flags{
    "persistent", "initially_disabled", "visible_when_distant", "injected"};

CkOutcome fail(int code, std::string message) {
    CkOutcome outcome;
    outcome.exitCode = code;
    outcome.error = std::move(message);
    return outcome;
}

std::string trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return std::string(text);
}

std::string changeCase(std::string text, int (*convert)(int)) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [&](unsigned char ch) { return static_cast<char>(convert(ch)); });
    return text;
}

std::vector<std::string> splitWords(std::string_view text, std::string_view separators) {
    std::vector<std::string> words;
    std::string word;
    for (const char ch : text) {
        if (separators.find(ch) != std::string_view::npos) {
            if (!word.empty()) words.push_back(std::move(word));
            word.clear();
        } else word += ch;
    }
    if (!word.empty()) words.push_back(std::move(word));
    return words;
}

void append(std::string& list, const std::string& word) {
    list += (list.empty() ? "" : ",") + word;
}

bool hasWord(const std::string& list, const std::string& word) {
    return (',' + list + ',').find(',' + word + ',') != std::string::npos;
}

template <std::size_t N>
std::string addIds(std::string& list, std::string_view value, const std::array<std::string_view, N>& allowed,
                   std::string_view key) {
    for (auto& word : splitWords(value, ", \t")) {
        word = changeCase(std::move(word), std::tolower);
        if (std::find(allowed.begin(), allowed.end(), word) == allowed.end()) {
            std::string known;
            for (const auto id : allowed) known += (known.empty() ? "" : ", ") + std::string(id);
            return "InvalidFilter: " + std::string(key) + " '" + word + "' is not one of " + known;
        }
        if (!hasWord(list, word)) append(list, word);
    }
    return {};
}

std::string flagValue(std::string_view key, std::string_view value, bool& target) {
    const auto word = changeCase(std::string(value), std::tolower);
    if (word.empty() || word == "1" || word == "true" || word == "yes" || word == "on") target = true;
    else if (word == "0" || word == "false" || word == "no" || word == "off") target = false;
    else return "InvalidFilter: " + std::string(key) + " takes true or false, not '" + word + "'";
    return {};
}

Result<std::vector<std::string>> worldspaceCells(plugin::RadiclePluginBackend& backend, const std::string& worldspace) {
    std::vector<std::string> cells;
    std::size_t offset = 0;
    for (;;) {
        const auto listed = backend.listCells(nlohmann::json::array({nlohmann::json{
            {"worldspace", worldspace}, {"kind", "exterior"}, {"limit", k_cell_page}, {"offset", offset}}}));
        if (!listed) return std::unexpected(listed.error());
        const auto parsed = listed->is_string() ? nlohmann::json::parse(listed->get<std::string>(), nullptr, false) : *listed;
        if (parsed.is_discarded() || !parsed.is_object()) return std::unexpected(Error{"CellListInvalid", "ListCells returned no cell page"});
        const auto returned = parsed.value("returned", std::size_t{0});
        const auto items = parsed.value("items", nlohmann::json::array());
        for (const auto& item : items) {
            if (item.value("persistent", false)) continue;
            cells.push_back(item.value("formKey", std::string{}));
        }
        offset += returned;
        if (returned == 0 || offset >= parsed.value("filtered", std::size_t{0})) break;
    }
    return cells;
}

Result<std::vector<std::string>> selectedCells(plugin::RadiclePluginBackend& backend, const CkArgs& args) {
    std::vector<std::string> cells = args.cells;
    if (!args.worldspace.empty()) {
        auto listed = worldspaceCells(backend, args.worldspace);
        if (!listed) return std::unexpected(listed.error());
        if (listed->empty()) {
            return std::unexpected(Error{"WorldspaceNotFound",
                                         args.worldspace + " has no exterior cells in the loaded load order"});
        }
        cells.insert(cells.end(), listed->begin(), listed->end());
    }
    std::set<std::string> seen;
    std::erase_if(cells, [&](const std::string& cell) { return !seen.insert(cell).second; });
    return cells;
}

std::string limitationsText(const nlohmann::json& result) {
    std::string text;
    for (const auto& item : result.value("limitations", nlohmann::json::array())) {
        text += (text.empty() ? "" : ", ") + (item.is_string() ? item.get<std::string>() : item.dump());
    }
    return text;
}

}

void ckUsage(std::ostream& out) {
    out << "Creation Kit switch equivalents, all native (no Creation Kit):\n"
           "  --generate-previs <patch.esp> (--cell <FormKey>)... [--worldspace <key|EditorID>]\n"
           "                 [--source <plugin>] [--dry-run] [--json]\n"
           "      Bakes precombines and previs for the given cells, or for every exterior cell of\n"
           "      the worldspace, into the patch plugin, then saves it. --generate-precombined is the\n"
           "      same step: the native pipeline bakes both together. --dry-run only plans.\n"
           "  --build-cdx <patch.esp> [--cell <FormKey>]... [--worldspace <key|EditorID>] [--dry-run] [--json]\n"
           "      Writes the patch's .cdx rows, copied from the first loaded index that has a row\n"
           "      for the cell (default: every cell of the patch that carries previs references).\n"
           "  --compile-papyrus <script.psc|folder> [--imports <dirs;...>] [--output <dir>]\n"
           "                 [--flags <file>] [--release] [--no-debug-info] [--json]\n"
           "      Compiles with the built-in compiler; never runs PapyrusCompiler.exe.\n"
           "  --compress-psg <plugin|file.psg> [--output <dir|file.csg>] [--dry-run] [--json]\n"
           "      Compresses '<plugin> - Geometry.psg' in the previs output folder (default: the Data\n"
           "      folder) into '<plugin> - Geometry.csg', as the Creation Kit's -CompressPSG does.\n"
           "  --export-facegen <plugin> [--npc <FormKey>]... [--output <dir>] [--dry-run] [--json]\n"
           "      Writes the FaceGen head mesh and face tint texture of every NPC the plugin wins (or\n"
           "      of the given NPCs) under Meshes and Textures in the Data folder, or in --output,\n"
           "      which must stay inside the Data folder, as the Creation Kit's -ExportFaceGenData does.\n"
           "      --dry-run only reports whether each NPC's FaceGen files are missing, stale or current.\n"
           "  --list-records --filter <spec> [--json]\n"
           "      Prints the records the record-tree filter matches (tab separated: FormKey,\n"
           "      EditorID, signature, plugin; at most 500) and exits, with no window. Without\n"
           "      --list-records, --filter <spec> opens the window or browser with that filter\n"
           "      applied. <spec> is key=value pairs separated by ';': signature=NPC_,WEAP\n"
           "      text=<EditorID or name> plugin=<file> category=<ids> role=<ids> deleted itm\n"
           "      preset=conflicts|cleaning. category: only_one no_conflict benign override\n"
           "      conflict critical. role: master identical_to_master override\n"
           "      identical_to_master_wins wins loses. --filter can be repeated.\n"
           "  --qsc, --quickshowconflicts\n"
           "      xEdit's name for the conflict filter: the same as --filter preset=conflicts\n"
           "      (with --list-records it lists the records that conflict).\n"
           "Exit status for these modes: 0 done, 1 some cells or scripts failed, 2 could not run.\n"
           "With --json stdout is one JSON document (ok, exit, error and the details) and nothing else.\n";
}

std::string parseRecordFilterSpec(const std::string& spec, RecordFilterSpec& filter) {
    filter = {};
    for (const auto& item : splitWords(spec, ";")) {
        if (trimmed(item).empty()) continue;
        const auto equals = item.find('=');
        const auto key = changeCase(trimmed(item.substr(0, equals)), std::tolower);
        const auto value = equals == std::string::npos ? std::string{} : trimmed(item.substr(equals + 1));
        std::string error;
        if (key == "signature" || key == "sig" || key == "type" || key == "base") {
            for (const auto& word : splitWords(value, ", \t")) {
                if (word.size() != 4) return "InvalidFilter: signature '" + word + "' is not four characters, such as NPC_";
                append(key == "base" ? filter.baseSignatures : filter.signatures, changeCase(word, std::toupper));
            }
        } else if (key == "text") filter.text = value;
        else if (key == "plugin") filter.plugin = value;
        else if (key == "category") error = addIds(filter.categories, value, k_filter_categories, key);
        else if (key == "role") error = addIds(filter.roles, value, k_filter_roles, key);
        else if (key == "flag") error = addIds(filter.flags, value, k_filter_flags, key);
        else if (key == "deleted") error = flagValue(key, value, filter.deleted);
        else if (key == "itm") error = flagValue(key, value, filter.itm);
        else if (key == "preset") {
            const auto name = changeCase(value, std::tolower);
            if (name == "conflicts") error = addIds(filter.roles, "identical_to_master_wins,wins,loses", k_filter_roles, key);
            else if (name == "cleaning") filter.deleted = filter.itm = true;
            else error = "InvalidFilter: preset '" + name + "' is not conflicts or cleaning";
        } else {
            error = "InvalidFilter: unknown key '" + key +
                    "' (use signature, base, text, plugin, category, role, flag, deleted, itm or preset)";
        }
        if (!error.empty()) return error;
    }
    if (filter.text.empty() && filter.signatures.empty() && filter.plugin.empty() && filter.categories.empty() &&
        filter.roles.empty() && !filter.deleted && !filter.itm && filter.flags.empty() && filter.baseSignatures.empty()) {
        return "InvalidFilter: the filter has no criteria; give signature=, base=, text=, plugin=, category=, role=, "
               "flag=, deleted, itm or preset=";
    }
    return {};
}

void appendFilterSpec(std::string& filter, std::string_view spec) {
    filter += (filter.empty() ? "" : ";") + std::string(spec);
}

std::string percentEncode(std::string_view text) {
    static constexpr std::string_view hex = "0123456789ABCDEF";
    std::string encoded;
    for (const unsigned char ch : text) {
        if (std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.' || ch == '~') encoded += static_cast<char>(ch);
        else {
            encoded += '%';
            encoded += hex[static_cast<std::size_t>(ch >> 4)];
            encoded += hex[static_cast<std::size_t>(ch & 15)];
        }
    }
    return encoded;
}

bool parseCkArgs(int argc, char** argv, CkArgs& args) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        CkMode mode = CkMode::None;
        bool optionalValue = false;
        bool takesValue = true;
        std::string* target = nullptr;
        if (arg == "--generate-previs" || arg == "--generate-precombined") mode = CkMode::Previs;
        else if (arg == "--build-cdx") mode = CkMode::BuildCdx;
        else if (arg == "--compile-papyrus") mode = CkMode::CompilePapyrus;
        else if (arg == "--compress-psg") mode = CkMode::CompressPsg;
        else if (arg == "--export-facegen") { mode = CkMode::ExportFacegen; optionalValue = true; }
        else if (arg == "--list-records") { mode = CkMode::ListRecords; takesValue = false; }
        else if (arg == "--filter") {
            std::string spec;
            if (!takeValue(argc, argv, i, spec)) {
                args.error = "--filter needs a value";
                return false;
            }
            appendFilterSpec(args.filter, spec);
        } else if (arg == "--qsc" || arg == "--quickshowconflicts") appendFilterSpec(args.filter, "preset=conflicts");
        else if (arg == "--worldspace") target = &args.worldspace;
        else if (arg == "--source") target = &args.source;
        else if (arg == "--imports") target = &args.imports;
        else if (arg == "--output") target = &args.output;
        else if (arg == "--flags") target = &args.flags;
        else if (arg == "--cell") {
            std::string cell;
            if (!takeValue(argc, argv, i, cell)) {
                args.error = "--cell needs a FormKey";
                return false;
            }
            args.cells.push_back(std::move(cell));
        } else if (arg == "--npc") {
            std::string npc;
            if (!takeValue(argc, argv, i, npc)) {
                args.error = "--npc needs a FormKey";
                return false;
            }
            args.npcs.push_back(std::move(npc));
        } else if (arg == "--json") args.json = true;
        else if (arg == "--dry-run") args.dryRun = true;
        else if (arg == "--release") args.release = true;
        else if (arg == "--no-debug-info") args.noDebugInfo = true;

        if (mode != CkMode::None) {
            if (args.mode != CkMode::None && args.mode != mode) {
                args.error = "give one of --generate-previs, --build-cdx, --compile-papyrus, --compress-psg, --list-records or --export-facegen";
                return false;
            }
            args.mode = mode;
            if (!takesValue) continue;
            std::string value;
            const bool taken = takeValue(argc, argv, i, value);
            if (!taken && !optionalValue) {
                args.error = std::string(arg) + " needs a value";
                return false;
            }
            if (taken) args.subject = std::move(value);
        } else if (target != nullptr && !takeValue(argc, argv, i, *target)) {
            args.error = std::string(arg) + " needs a value";
            return false;
        }
    }
    return true;
}

CkOutcome runPrevisGenerate(plugin::RadiclePluginBackend& backend, const CkArgs& args) {
    if (args.cells.empty() && args.worldspace.empty()) {
        return fail(k_exit_cannot_run, "NoCells: give --cell <FormKey> or --worldspace <key|EditorID>");
    }
    const auto cells = selectedCells(backend, args);
    if (!cells) return fail(k_exit_cannot_run, cliErrorText(cells.error()));

    const bool apply = !args.dryRun;
    CkOutcome outcome;
    nlohmann::json rows = nlohmann::json::array();
    std::size_t generated = 0;
    std::size_t failed = 0;
    for (const auto& cell : *cells) {
        const auto result = backend.invoke(
            "backend.GenerateCellPrevis",
            nlohmann::json::array({args.subject, cell, args.source, std::string{}, 1u, apply}));
        nlohmann::json row = {{"cell", cell}};
        if (!result) {
            row["ok"] = false;
            row["error"] = cliErrorText(result.error());
            outcome.text += cell + ": failed: " + row["error"].get<std::string>() + "\n";
            ++failed;
        } else {
            const bool ok = !apply || result->value("ok", false);
            row["ok"] = ok;
            row["result"] = *result;
            const auto limits = limitationsText(*result);
            outcome.text += cell + (ok ? ": ok" : ": failed") + (limits.empty() ? "" : " (" + limits + ")") + "\n";
            if (ok) ++generated;
            else ++failed;
        }
        rows.push_back(std::move(row));
    }

    bool saved = false;
    if (apply && generated > 0) {
        const auto write = backend.invoke("backend.SavePlugin", nlohmann::json::array({args.subject, std::string{}}));
        if (!write) {
            outcome.data = {{"mode", "generate-previs"}, {"patch", args.subject}, {"cells", rows},
                            {"generated", generated}, {"failed", failed}, {"saved", false}};
            outcome.exitCode = k_exit_cannot_run;
            outcome.error = "the previs files were written but the patch could not be saved: " + cliErrorText(write.error());
            return outcome;
        }
        saved = true;
        outcome.text += "Saved " + args.subject + "; the previous file is kept beside it as a .bak\n";
    }
    outcome.text += std::to_string(generated) + " cell(s) " + (apply ? "generated" : "planned") + ", " +
                    std::to_string(failed) + " failed\n";
    outcome.data = {{"mode", "generate-previs"}, {"patch", args.subject}, {"dryRun", args.dryRun}, {"cells", rows},
                    {"generated", generated}, {"failed", failed}, {"saved", saved}};
    outcome.exitCode = failed == 0 ? k_exit_ok : k_exit_partial;
    return outcome;
}

CkOutcome runBuildCdx(plugin::RadiclePluginBackend& backend, const CkArgs& args) {
    std::vector<std::string> cells;
    if (!args.cells.empty() || !args.worldspace.empty()) {
        const auto selected = selectedCells(backend, args);
        if (!selected) return fail(k_exit_cannot_run, cliErrorText(selected.error()));
        cells = *selected;
    }
    const auto result = backend.invoke("backend.BuildPrevisCdx",
                                       nlohmann::json::array({args.subject, cells, !args.dryRun}));
    if (!result) return fail(k_exit_cannot_run, cliErrorText(result.error()));

    CkOutcome outcome;
    outcome.data = *result;
    outcome.data["mode"] = "build-cdx";
    const auto written = result->value("written", std::size_t{0});
    const auto missing = result->value("missing", std::size_t{0});
    for (const auto& row : (*result)["cells"]) {
        outcome.text += row.value("cell", std::string{}) + ": " + row.value("status", std::string{});
        if (row.contains("detail")) outcome.text += " (" + row["detail"].get<std::string>() + ")";
        outcome.text += "\n";
    }
    if (result->contains("cdx")) {
        outcome.text += "Wrote " + (*result)["cdx"].value("path", std::string{}) + " (" +
                        std::to_string((*result)["cdx"].value("rows", std::size_t{0})) + " rows)\n";
    }
    outcome.text += std::to_string(written) + " cell(s) with a row, " + std::to_string(missing) + " without\n";
    outcome.exitCode = missing == 0 ? k_exit_ok : k_exit_partial;
    return outcome;
}

CkOutcome runCompressPsg(plugin::RadiclePluginBackend& backend, const CkArgs& args) {
    const auto result = backend.invoke("backend.CompressPrevisPsg",
                                       nlohmann::json::array({args.subject, args.output, !args.dryRun}));
    if (!result) return fail(k_exit_cannot_run, cliErrorText(result.error()));
    CkOutcome outcome;
    outcome.data = *result;
    outcome.data["mode"] = "compress-psg";
    outcome.text = std::string(args.dryRun ? "Would write " : "Wrote ") + result->value("destination", std::string{}) +
                   " (" + std::to_string(result->value("rows", std::size_t{0})) + " rows, " +
                   std::to_string(result->value("chunks", std::size_t{0})) + " chunks, " +
                   std::to_string(result->value("csgBytes", std::size_t{0})) + " bytes) from " +
                   result->value("source", std::string{}) + "\n";
    return outcome;
}

CkOutcome runExportFacegen(plugin::RadiclePluginBackend& backend, const CkArgs& args) {
    const nlohmann::json request = nlohmann::json::array({args.subject, nlohmann::json(args.npcs).dump(), args.output});
    const auto result = args.dryRun ? backend.faceGenStatus(request) : backend.exportFaceGen(request);
    if (!result) return fail(k_exit_cannot_run, cliErrorText(result.error()));
    const auto parsed = result->is_string() ? nlohmann::json::parse(result->get<std::string>(), nullptr, false) : *result;
    if (parsed.is_discarded() || !parsed.is_object()) return fail(k_exit_cannot_run, "FaceGenResultInvalid: no FaceGen report");

    CkOutcome outcome;
    outcome.data = parsed;
    outcome.data["mode"] = "export-facegen";
    outcome.data["plugin"] = args.subject;
    outcome.data["dryRun"] = args.dryRun;
    const auto npcs = parsed.value("npcs", nlohmann::json::array());
    std::size_t failed = 0;
    for (const auto& npc : npcs) {
        const auto state = npc.value("state", std::string{});
        const auto name = npc.value("editorId", std::string{});
        outcome.text += npc.value("formKey", std::string{}) + (name.empty() ? "" : " " + name) + ": " + state;
        if (state == "error") {
            ++failed;
            outcome.text += " (" + npc.value("error", std::string{}) + ")";
        } else if (!args.dryRun) {
            outcome.text += ", " + std::to_string(npc.value("written", nlohmann::json::array()).size()) + " file(s) written";
        }
        outcome.text += "\n";
    }
    if (npcs.empty()) {
        outcome.exitCode = k_exit_cannot_run;
        outcome.error = "NoNpcs: " + args.subject + " wins no NPC_ record";
        return outcome;
    }
    if (!args.dryRun) {
        outcome.text += std::to_string(parsed.value("filesWritten", std::size_t{0})) + " file(s) written to " +
                        parsed.value("outputDir", std::string{}) + "\n";
    }
    outcome.text += std::to_string(npcs.size() - failed) + " NPC(s) " + (args.dryRun ? "checked" : "exported") + ", " +
                    std::to_string(failed) + " failed\n";
    outcome.exitCode = failed == 0 ? k_exit_ok : k_exit_partial;
    return outcome;
}

CkOutcome runListRecords(plugin::RadiclePluginBackend& backend, const RecordFilterSpec& filter) {
    const auto result = backend.invoke(
        "backend.SearchRecords",
        nlohmann::json::array({filter.text, filter.signatures, "", "", "", "", "", filter.categories, k_search_limit, "en",
                               false, filter.roles, filter.plugin, filter.deleted, filter.itm, 0, filter.flags,
                               filter.baseSignatures}));
    if (!result) return fail(k_exit_cannot_run, cliErrorText(result.error()));
    const auto rows = result->is_string() ? nlohmann::json::parse(result->get<std::string>(), nullptr, false) : *result;
    if (!rows.is_array()) return fail(k_exit_cannot_run, "SearchRecords did not return an array");

    CkOutcome outcome;
    for (const auto& row : rows) {
        outcome.text += row.value("FormKey", std::string{}) + "\t" + row.value("EditorID", std::string{}) + "\t" +
                        row.value("Type", std::string{}) + "\t" + row.value("Plugin", std::string{}) + "\n";
    }
    const bool truncated = rows.size() >= k_search_limit;
    if (truncated) outcome.note = "Only the first " + std::to_string(k_search_limit) + " matches are listed; narrow the filter to see the rest\n";
    outcome.data = {{"mode", "list-records"}, {"count", rows.size()}, {"limit", k_search_limit},
                    {"truncated", truncated}, {"records", rows}};
    return outcome;
}

CkOutcome runCompilePapyrus(const CkArgs& args, const settings::Settings& settings, const fs::path& executable) {
    std::error_code ec;
    if (!fs::exists(args.subject, ec) || ec) {
        return fail(k_exit_cannot_run, "ScriptNotFound: " + args.subject + " is not a file or folder");
    }
    const settings::SharedSettings shared(settings);
    const tools::Locator locator(shared, executable);
    std::string report;
    try {
        report = fo4::papyrus::AnalysisService::compile(
            args.subject, args.output.empty() ? nullptr : &args.output, args.imports.empty() ? nullptr : &args.imports,
            args.release, !args.noDebugInfo, args.flags.empty() ? nullptr : &args.flags, locator.papyrusBaseImports());
    } catch (const std::exception& error) {
        return fail(k_exit_cannot_run, std::string("CompileFailed: ") + error.what());
    }

    static const std::regex summary(R"(RESULT: (\d+) succeeded, (\d+) failed)");
    std::smatch match;
    if (!std::regex_search(report, match, summary)) return fail(k_exit_cannot_run, "CompileFailed: " + report);
    const auto succeeded = std::stoul(match[1].str());
    const auto failed = std::stoul(match[2].str());
    CkOutcome outcome;
    outcome.text = report;
    outcome.data = {{"mode", "compile-papyrus"}, {"succeeded", succeeded}, {"failed", failed}, {"report", report}};
    if (succeeded == 0 && failed == 0) {
        outcome.exitCode = k_exit_cannot_run;
        outcome.error = "ScriptNotFound: no .psc script was found under " + args.subject;
    } else {
        outcome.exitCode = failed == 0 ? k_exit_ok : k_exit_partial;
    }
    return outcome;
}

CkOutcome runCkMode(const CkArgs& ck, const CliArgs& args, const settings::Settings& settings,
                    const fs::path& executable) {
    switch (ck.mode) {
        case CkMode::CompressPsg: {
            if (ck.subject.empty()) return fail(k_exit_cannot_run, "--compress-psg needs a plugin or a .psg file");
            const auto order = resolveCliLoadOrder(args.env, settings, executable, std::string{});
            if (order.dataDirectory.empty() && !args.env.data.empty()) return fail(k_exit_cannot_run, order.error);
            plugin::RadiclePluginBackend backend;
            backend.setDataDirectory(order.dataDirectory);
            backend.setPrevisOutputRoot(settings.previsOutputFolder);
            return runCompressPsg(backend, ck);
        }
        case CkMode::ListRecords: {
            if (ck.filter.empty()) return fail(k_exit_cannot_run, "--list-records needs --filter <spec>");
            RecordFilterSpec filter;
            if (const auto bad = parseRecordFilterSpec(ck.filter, filter); !bad.empty()) return fail(k_exit_cannot_run, bad);
            const auto order = resolveCliLoadOrder(args.env, settings, executable, std::string{});
            if (!order.error.empty()) return fail(k_exit_cannot_run, order.error);
            plugin::RadiclePluginBackend backend;
            backend.setDataDirectory(order.dataDirectory);
            if (const auto failed = loadCliLoadOrder(backend, order); !failed.empty()) {
                return fail(k_exit_cannot_run, failed);
            }
            return runListRecords(backend, filter);
        }
        case CkMode::ExportFacegen: {
            if (ck.subject.empty()) return fail(k_exit_cannot_run, "--export-facegen needs a plugin");
            const auto order = resolveCliLoadOrder(args.env, settings, executable, ck.subject);
            if (!order.error.empty()) return fail(k_exit_cannot_run, order.error);
            plugin::RadiclePluginBackend backend;
            backend.setDataDirectory(order.dataDirectory);
            if (const auto failed = loadCliLoadOrder(backend, order); !failed.empty()) {
                return fail(k_exit_cannot_run, failed);
            }
            CkArgs resolved = ck;
            resolved.subject = order.targetName;
            return runExportFacegen(backend, resolved);
        }
        case CkMode::CompilePapyrus:
            if (ck.subject.empty()) return fail(k_exit_cannot_run, "--compile-papyrus needs a script or folder");
            return runCompilePapyrus(ck, settings, executable);
        case CkMode::Previs:
        case CkMode::BuildCdx: {
            if (ck.subject.empty()) return fail(k_exit_cannot_run, "the mode needs a patch plugin");
            const auto order = resolveCliLoadOrder(args.env, settings, executable, ck.subject);
            if (!order.error.empty()) return fail(k_exit_cannot_run, order.error);
            plugin::RadiclePluginBackend backend;
            backend.setDataDirectory(order.dataDirectory);
            backend.setAllowDirectSaves(args.env.allowDirectSaves);
            backend.setPrevisOutputRoot(settings.previsOutputFolder);
            if (const auto failed = loadCliLoadOrder(backend, order); !failed.empty()) {
                return fail(k_exit_cannot_run, failed);
            }
            CkArgs resolved = ck;
            resolved.subject = order.targetName;
            return ck.mode == CkMode::Previs ? runPrevisGenerate(backend, resolved) : runBuildCdx(backend, resolved);
        }
        case CkMode::None:
            break;
    }
    return fail(k_exit_cannot_run, "no mode was given");
}

void printCkOutcome(const CkArgs& ck, const CkOutcome& outcome, std::ostream& out, std::ostream& err) {
    if (ck.json) {
        auto document = outcome.data.is_object() ? outcome.data : nlohmann::json::object();
        document["ok"] = outcome.exitCode == k_exit_ok;
        document["exit"] = outcome.exitCode;
        if (!outcome.error.empty()) document["error"] = outcome.error;
        out << document.dump(2) << "\n";
        return;
    }
    out << outcome.text;
    err << outcome.note;
    if (!outcome.error.empty()) err << outcome.error << "\n";
}

}
