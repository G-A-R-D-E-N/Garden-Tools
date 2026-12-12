#include <fo4ide/script/ScriptRunner.hpp>

#include <string>

#include "LuaHost.hpp"

namespace fo4ide::script {

std::string_view statusName(RunStatus status) noexcept {
    switch (status) {
        case RunStatus::completed: return "completed";
        case RunStatus::stopped: return "stopped";
        case RunStatus::failed: return "failed";
        case RunStatus::timedOut: return "timedOut";
        case RunStatus::writeCapReached: return "writeCapReached";
        case RunStatus::outOfMemory: return "outOfMemory";
    }
    return "failed";
}

nlohmann::json RunSummary::toJson() const {
    return nlohmann::json{
        {"status", std::string(statusName(status))},
        {"error", error},
        {"processed", processed},
        {"writes", writes},
        {"wouldChange", wouldChange},
        {"dryRun", dryRun},
        {"saved", saved},
    };
}

RunSummary runScript(plugin::IPluginBackend& backend, const RunOptions& options, const RunHooks& hooks) {
    LuaHost host(backend, options, hooks);
    RunSummary summary = host.execute();

    if (summary.status != RunStatus::completed) {
        if (hooks.log) hooks.log(sanitizeUtf8("script " + std::string(statusName(summary.status)) + ": " + summary.error));
        return summary;
    }

    if (options.save && !options.dryRun) {
        for (const auto& plugin : host.writtenPlugins()) {
            const std::string& name = plugin;
            auto saved = backend.invokeBackend("SavePlugin", nlohmann::json::array({name, std::string{}}));
            if (!saved) {
                summary.status = RunStatus::failed;
                summary.error = "save of " + name + " failed: " + saved.error().message;
                if (hooks.log) hooks.log(sanitizeUtf8(summary.error));
                return summary;
            }
            summary.saved.push_back(name);
        }
    }
    return summary;
}

}
