#include "CliModes.hpp"
#include "CkCli.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <optional>
#include <ostream>
#include <string_view>
#include <system_error>
#include <utility>

#include <fo4/loadorder/load_order_files.hpp>

#include <fo4ide/tools/GameWriteGuard.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

namespace fo4ide::app {
namespace {

namespace fs = std::filesystem;

constexpr int k_exit_ok = 0;
constexpr int k_exit_cannot_run = 2;
constexpr int k_max_passes = 3;

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

void usage(std::ostream& out) {
    out << "FO4RecordEditor --quick-auto-clean <plugin> [--dry-run] [--data <dir>]\n"
           "                 [--plugins <plugins.txt>] [--allow-direct-saves]\n"
           "\n"
           "Cleans one plugin without a window: undeletes and disables deleted references\n"
           "(UDR), then removes records identical to their master (ITM), repeating while a\n"
           "pass changed something (at most 3 passes). These are the same operations the\n"
           "record context menu runs. A changed plugin is saved with a .bak beside it; a\n"
           "plugin that needs no cleaning is not written. <plugin> is a file path or a\n"
           "plugin name inside the data folder. --dry-run only previews the ITM records.\n"
           "\n"
           "Options for every mode:\n"
           "  --data <dir>            Fallout 4 Data folder (default: saved settings, then\n"
           "                          the detected game install)\n"
           "  --plugins <plugins.txt> load order file (default: %LOCALAPPDATA%\\Fallout4\\plugins.txt)\n"
           "  --allow-direct-saves    allow writing plugins inside the Data folder (official\n"
           "                          game plugins stay read-only)\n"
           "\n"
           "--data applies to every mode. --plugins applies to the Creation Kit equivalents\n"
           "below, --check, --health, --headless,\n"
           "--serve and --mcp, which load that load order into the plugin backend (--mo2\n"
           "takes precedence). Other modes: --check <plugin> (see --check --help), --doctor,\n"
           "--health, --headless, --serve, --mcp.\n"
           "  --vqsc, --conflicts     with a window or browser, open on the conflicts view\n"
           "  --filter <spec>         with a window or browser, open with the record filter applied\n"
           "                          (the spec is described below; --list-records prints instead)\n"
           "\n"
           "Exit status: 0 done, 1 --check findings, 2 the mode could not run (bad\n"
           "arguments, missing or unreadable plugin, missing master, write refused, save\n"
           "failed); the server modes use 6 for a bad --data, --plugins or --filter.\n"
           "\n";
    ckUsage(out);
}

fs::path defaultDataDirectory(const settings::Settings& settings, const fs::path& executable) {
    if (!settings.dataFolder.empty()) return settings.dataFolder;
    const settings::SharedSettings shared(settings);
    const tools::Locator locator(shared, executable);
    const auto root = locator.fallout4Root();
    return root.empty() ? fs::path{} : root / "Data";
}

fs::path defaultPluginsFile() {
    const char* local = std::getenv("LOCALAPPDATA");
    if (local == nullptr || *local == '\0') return {};
    return fs::path(local) / "Fallout4" / "plugins.txt";
}

std::size_t numberAfter(const std::string& text, std::string_view prefix) {
    const auto at = text.find(prefix);
    std::size_t value = 0;
    if (at != std::string::npos) std::from_chars(text.data() + at + prefix.size(), text.data() + text.size(), value);
    return value;
}

}

bool takeValue(int argc, char** argv, int& index, std::string& target) {
    if (index + 1 >= argc || std::string_view(argv[index + 1]).starts_with("--")) return false;
    target = argv[++index];
    return !target.empty();
}

std::string cliErrorText(const Error& error) {
    std::string text = error.type + ": " + error.message;
    if (error.type.find("ReadOnly") != std::string::npos) {
        text += " (pass --allow-direct-saves to write into the Data folder)";
    }
    return text;
}

bool parseCliArgs(int argc, char** argv, CliArgs& args) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        std::string* target = nullptr;
        if (arg == "--data") target = &args.env.data;
        else if (arg == "--plugins") target = &args.env.plugins;
        else if (arg == "--quick-auto-clean") {
            target = &args.quickAutoClean;
            args.hasQuickAutoClean = true;
        } else if (arg == "--allow-direct-saves") args.env.allowDirectSaves = true;
        else if (arg == "--dry-run") args.dryRun = true;
        else if (arg == "--check") args.check = true;
        else if (arg == "--help" || arg == "-h") args.help = true;
        if (target != nullptr && !takeValue(argc, argv, i, *target)) {
            args.error = std::string(arg) + " needs a value";
            return false;
        }
    }
    return true;
}

CliLoadOrder resolveCliLoadOrder(const CliEnvironment& env,
                                 const settings::Settings& settings,
                                 const fs::path& executable,
                                 const std::string& targetArg) {
    CliLoadOrder result;
    std::error_code ec;

    const fs::path data = env.data.empty() ? defaultDataDirectory(settings, executable) : fs::path(env.data);
    if (data.empty()) {
        result.error = "DataNotFound: no Fallout 4 Data folder was found; pass --data <dir>";
        return result;
    }
    if (!fs::is_directory(data, ec) || ec) {
        result.error = "DataNotFound: " + data.string() + " is not a folder";
        return result;
    }
    result.dataDirectory = data;

    fs::path target;
    std::string wanted;
    if (!targetArg.empty()) {
        target = fs::path(targetArg);
        if (!fs::is_regular_file(target, ec) || ec) target = data / targetArg;
        if (!fs::is_regular_file(target, ec) || ec) {
            result.error = "PluginsNotFound: " + targetArg + " is not a readable file or a plugin in " + data.string();
            return result;
        }
        result.targetPath = target;
        result.targetName = target.filename().string();
        wanted = lower(result.targetName);
    }

    const fs::path listPath = env.plugins.empty() ? defaultPluginsFile() : fs::path(env.plugins);
    const bool listExists = !listPath.empty() && fs::is_regular_file(listPath, ec) && !ec;
    if (!env.plugins.empty() && !listExists) {
        result.error = "PluginsFileNotFound: " + listPath.string() + " is not a readable file";
        return result;
    }

    fo4::loadorder::PluginList list;
    std::vector<std::string> ccc;
    fo4::loadorder::AssembledLoadOrder assembled;
    std::vector<fs::path> files;
    try {
        if (listExists) list = fo4::loadorder::read_plugin_list(listPath);
        const auto gameRoot = data.has_filename() ? data.parent_path() : data.parent_path().parent_path();
        const auto cccPath = gameRoot / "Fallout4.ccc";
        if (fs::is_regular_file(cccPath, ec)) ccc = fo4::loadorder::read_ccc(cccPath);

        if (!target.empty()) {
            const auto found = std::find_if(list.entries.begin(), list.entries.end(),
                                            [&](const auto& item) { return lower(item.name) == wanted; });
            if (found != list.entries.end()) found->active = true;
            else list.entries.push_back({result.targetName, true, 0});
        }

        for (fs::directory_iterator it(data, ec), end; !ec && it != end; it.increment(ec)) {
            const auto name = lower(it->path().filename().string());
            if (name == wanted) continue;
            const auto extension = lower(it->path().extension().string());
            if (extension != ".esp" && extension != ".esm" && extension != ".esl") continue;
            files.push_back(it->path());
        }
        if (!target.empty()) files.push_back(target);

        assembled = fo4::loadorder::assemble_load_order(files, list, ccc, fo4::loadorder::OfficialTable::ae);
    } catch (const std::exception& error) {
        result.error = std::string("LoadOrderInvalid: ") + error.what();
        return result;
    }

    bool partial = false;
    if (assembled.failed) {
        std::string message;
        bool onlyMissingMaster = true;
        for (const auto& finding : assembled.findings) {
            if (finding.code != "missing_master" && finding.code != "master_too_new" && finding.code != "hoist_cycle") continue;
            if (finding.code != "missing_master") onlyMissingMaster = false;
            if (!message.empty()) message += "; ";
            message += finding.plugin + ": " + finding.detail;
        }
        partial = env.tolerateMissingMaster && onlyMissingMaster;
        if (!partial) {
            result.error = "LoadOrderInvalid: " + message;
            return result;
        }
    } else if (env.tolerateMissingMaster && !wanted.empty()) {
        partial = std::any_of(assembled.entries.begin(), assembled.entries.end(),
                              [&](const auto& entry) { return !entry.checked && lower(entry.name) == wanted; });
    }

    std::map<std::string, const fs::path*> byName;
    for (const auto& file : files) byName[lower(file.filename().string())] = &file;
    for (const auto& entry : assembled.entries) {
        if (!entry.checked && !partial) continue;
        const auto found = byName.find(lower(entry.name));
        if (found == byName.end()) continue;
        result.entries.push_back({entry.name, *found->second,
                                  tools::isPathInsideDirectory(*found->second, data) ? "Data" : "mod"});
        if (!wanted.empty() && lower(entry.name) == wanted) break;
    }
    if (!partial && !wanted.empty() && (result.entries.empty() || lower(result.entries.back().name) != wanted)) {
        result.error = "LoadOrderInvalid: " + result.targetName + " could not be placed in the load order; a master is missing from " +
                       data.string() + " or its header is unreadable";
    }
    return result;
}

std::string loadCliLoadOrder(plugin::RadiclePluginBackend& backend, const CliLoadOrder& order) {
    auto plugins = nlohmann::json::array();
    for (const auto& entry : order.entries) {
        plugins.push_back({{"name", entry.name}, {"path", entry.path.string()},
                           {"source", entry.source}, {"resolved", true}});
    }
    const auto loaded = backend.invoke("environment.LoadMo2",
                                       nlohmann::json{{"plugins", std::move(plugins)}, {"discardPending", true}});
    if (!loaded) return loaded.error().type + ": " + loaded.error().message;
    if (loaded->is_object() && loaded->value("failedPlugins", std::size_t{0}) != 0) {
        const auto& errors = (*loaded)["errors"];
        const auto first = errors.is_array() && !errors.empty() ? errors.front() : nlohmann::json::object();
        return "PluginUnreadable: " + first.value("plugin", std::string{}) + ": " + first.value("error", std::string{});
    }
    return {};
}

int runQuickAutoClean(const CliArgs& args,
                      const settings::Settings& settings,
                      const fs::path& executable,
                      std::ostream& out,
                      std::ostream& err) {
    const auto order = resolveCliLoadOrder(args.env, settings, executable, args.quickAutoClean);
    if (!order.error.empty()) {
        err << order.error << "\n";
        return k_exit_cannot_run;
    }

    plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(order.dataDirectory);
    backend.setAllowDirectSaves(args.env.allowDirectSaves);
    if (const auto failed = loadCliLoadOrder(backend, order); !failed.empty()) {
        err << failed << "\n";
        return k_exit_cannot_run;
    }

    const auto& name = order.targetName;
    const auto call = [&](const char* method, nlohmann::json arguments) -> std::optional<std::string> {
        const auto result = backend.invokeLegacyBackend(method, arguments);
        if (!result) {
            err << cliErrorText(result.error()) << "\n";
            return std::nullopt;
        }
        return result->is_string() ? result->get<std::string>() : result->dump();
    };

    if (args.dryRun) {
        const auto preview = call("RemoveIdenticalToMaster", nlohmann::json::array({name, false}));
        if (!preview) return k_exit_cannot_run;
        out << "ITM: " << *preview << "\n";
        return k_exit_ok;
    }

    bool changed = false;
    for (int pass = 1; pass <= k_max_passes; ++pass) {
        const auto udr = call("CleanPlugin", nlohmann::json::array({name}));
        if (!udr) return k_exit_cannot_run;
        const auto itm = call("RemoveIdenticalToMaster", nlohmann::json::array({name, true}));
        if (!itm) return k_exit_cannot_run;
        out << "Pass " << pass << " UDR: " << *udr << "\nPass " << pass << " ITM: " << *itm << "\n";
        const bool passChanged = numberAfter(*udr, "undeleted + disabled ") != 0 || numberAfter(*itm, "Removed ") != 0;
        changed = changed || passChanged;
        if (!passChanged) break;
    }

    if (!changed) {
        out << name << ": nothing to clean\n";
        return k_exit_ok;
    }
    const auto saved = backend.invoke("backend.SavePlugin", nlohmann::json::array({name, std::string{}}));
    if (!saved) {
        err << cliErrorText(saved.error()) << "\n";
        return k_exit_cannot_run;
    }
    out << "Saved " << name << "; the previous file is kept beside it as a .bak\n";
    return k_exit_ok;
}

bool runCliModeIfRequested(int argc, char** argv, const settings::Settings& settings, int& exitCode) {
    CliArgs args;
    if (!parseCliArgs(argc, argv, args)) {
        std::cerr << args.error << "\n";
        usage(std::cerr);
        exitCode = k_exit_cannot_run;
        return true;
    }
    CkArgs ck;
    const bool ckParsed = parseCkArgs(argc, argv, ck);
    if (args.check) {
        if (!args.hasQuickAutoClean && ck.mode == CkMode::None) return false;
        std::cerr << "--check cannot be combined with another mode\n";
        exitCode = k_exit_cannot_run;
        return true;
    }
    if (args.help) {
        usage(std::cout);
        exitCode = k_exit_ok;
        return true;
    }
    if (ck.mode != CkMode::None && (!ckParsed || args.hasQuickAutoClean)) {
        CkOutcome refused;
        refused.exitCode = k_exit_cannot_run;
        refused.error = ckParsed ? std::string("--quick-auto-clean cannot be combined with another mode") : ck.error;
        printCkOutcome(ck, refused, std::cout, std::cerr);
        exitCode = k_exit_cannot_run;
        return true;
    }
    if (ck.mode != CkMode::None) {
        const auto outcome = runCkMode(ck, args, settings, argc > 0 ? fs::path(argv[0]) : fs::path{});
        printCkOutcome(ck, outcome, std::cout, std::cerr);
        exitCode = outcome.exitCode;
        return true;
    }
    if (!args.hasQuickAutoClean) return false;
    exitCode = runQuickAutoClean(args, settings, argc > 0 ? fs::path(argv[0]) : fs::path{}, std::cout, std::cerr);
    return true;
}

}
