#include "ScriptCli.hpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <ostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/script/ScriptRunner.hpp>

namespace fo4ide::app {
namespace {

constexpr int k_exit_ok = 0;
constexpr int k_exit_script_failed = 1;
constexpr int k_exit_cannot_run = 2;
constexpr std::size_t k_max_script_bytes = 1024 * 1024;

struct ScriptArgs {
    std::string script;
    std::vector<std::string> plugins;
    std::vector<std::string> masters;
    long long maxWrites{10000};
    bool dryRun{false};
    bool noSave{false};
    bool json{false};
    bool help{false};
};

void usage(std::ostream& out) {
    out << "FO4RecordEditor --script <file.lua> [--plugin <plugin.esp>] [--master <plugin>]...\n"
           "                 [--dry-run] [--no-save] [--max-writes <n>] [--json]\n"
           "\n"
           "Runs a Lua script without a window. --plugin is the plugin the script edits and\n"
           "iterates (its records reach Process); --master loads read-only context first, in\n"
           "load order. A real run saves the plugin and keeps a .bak beside it; --dry-run\n"
           "writes nothing and logs what would change.\n"
           "\n"
           "Exit status: 0 completed, 1 the script failed or hit a limit, 2 it could not start.\n";
}

bool scriptRequested(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--script") return true;
    }
    return false;
}

bool parseArgs(int argc, char** argv, ScriptArgs& args) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const auto next = [&](std::string& target) {
            if (i + 1 >= argc || std::string_view(argv[i + 1]).starts_with("--")) return false;
            target = argv[++i];
            return true;
        };
        std::string value;
        if (arg == "--script") {
            if (!next(args.script)) return false;
        } else if (arg == "--plugin") {
            if (!next(value)) return false;
            args.plugins.push_back(value);
        } else if (arg == "--master") {
            if (!next(value)) return false;
            args.masters.push_back(value);
        } else if (arg == "--max-writes") {
            if (!next(value)) return false;
            try {
                args.maxWrites = std::stoll(value);
            } catch (const std::exception&) {
                return false;
            }
        } else if (arg == "--dry-run") {
            args.dryRun = true;
        } else if (arg == "--no-save") {
            args.noSave = true;
        } else if (arg == "--json") {
            args.json = true;
        } else if (arg == "--help" || arg == "-h") {
            args.help = true;
        } else {
            return false;
        }
    }
    return true;
}

bool openPlugin(plugin::RadiclePluginBackend& backend, const std::string& path, std::string& name) {
    auto opened = backend.invokeBackend("OpenPlugin", nlohmann::json::array({path}));
    if (!opened) {
        std::cerr << "PluginUnreadable: " << path << ": " << opened.error().message << "\n";
        return false;
    }
    if (opened->is_string()) {
        const auto parsed = nlohmann::json::parse(opened->get<std::string>(), nullptr, false);
        if (parsed.is_object()) name = parsed.value("plugin", std::string{});
    }
    if (name.empty()) name = std::filesystem::path(path).filename().string();
    return true;
}

}

bool runScriptCliIfRequested(int argc, char** argv, int& exitCode) {
    if (!scriptRequested(argc, argv)) return false;

    ScriptArgs args;
    if (!parseArgs(argc, argv, args)) {
        usage(std::cerr);
        exitCode = k_exit_cannot_run;
        return true;
    }
    if (args.help) {
        usage(std::cout);
        exitCode = k_exit_ok;
        return true;
    }

    const std::filesystem::path scriptPath(args.script);
    std::error_code ec;
    const auto size = std::filesystem::file_size(scriptPath, ec);
    if (ec || size > k_max_script_bytes) {
        std::cerr << "ScriptNotFound: " << scriptPath.string() << " is not a readable script under 1 MiB\n";
        exitCode = k_exit_cannot_run;
        return true;
    }
    std::ifstream in(scriptPath, std::ios::binary);
    script::RunOptions options;
    options.source.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    options.chunkName = scriptPath.filename().string();
    options.dryRun = args.dryRun;
    options.save = !args.dryRun && !args.noSave;
    options.maxWrites = args.maxWrites < 0 ? 0 : static_cast<std::size_t>(args.maxWrites);

    plugin::RadiclePluginBackend backend;
    for (const auto& master : args.masters) {
        std::string name;
        if (!openPlugin(backend, master, name)) {
            exitCode = k_exit_cannot_run;
            return true;
        }
    }
    for (std::size_t i = 0; i < args.plugins.size(); ++i) {
        std::string name;
        if (!openPlugin(backend, args.plugins[i], name)) {
            exitCode = k_exit_cannot_run;
            return true;
        }
        if (i == 0) {
            options.targetPlugin = name;
            options.sourcePlugin = name;
        }
    }

    script::RunHooks hooks;
    hooks.log = [&args](std::string_view text) {
        (args.json ? std::cerr : std::cout) << text << "\n";
    };
    const auto summary = script::runScript(backend, options, hooks);
    if (args.json) {
        std::cout << summary.toJson().dump(2) << "\n";
    } else {
        std::cout << "script " << script::statusName(summary.status) << ": " << summary.processed
                  << " processed, " << summary.writes << " written, " << summary.wouldChange
                  << " would change" << (summary.dryRun ? " (dry run)" : "") << "\n";
    }
    exitCode = summary.status == script::RunStatus::completed ? k_exit_ok : k_exit_script_failed;
    return true;
}

}
