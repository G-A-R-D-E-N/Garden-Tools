#include <fo4ide/app/ScriptTarget.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4ide::app {
namespace {

constexpr std::size_t kMaxLogLines = 20000;
constexpr std::size_t kTrimLogLines = 5000;
constexpr std::size_t kMaxScriptBytes = 1024 * 1024;
constexpr std::size_t kSyncLogLines = 2000;

Error scriptError(std::string type, std::string message) {
    return Error{std::move(type), std::move(message)};
}

bool safeScriptName(const std::string& name) {
    if (name.empty() || name.size() > 100 || name.front() == '.' || name.find("..") != std::string::npos) return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char ch) {
        return std::isalnum(ch) != 0 || ch == ' ' || ch == '_' || ch == '-' || ch == '.' || ch == '(' || ch == ')';
    });
}

std::string withLuaExtension(std::string name) {
    if (name.size() < 4 || name.substr(name.size() - 4) != ".lua") name += ".lua";
    return name;
}

Result<std::string> readSmallFile(const std::filesystem::path& path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return std::unexpected(scriptError("ScriptNotFound", "Could not read " + path.filename().string()));
    if (size > kMaxScriptBytes) return std::unexpected(scriptError("ScriptTooLarge", "Script is larger than 1 MiB"));
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::unexpected(scriptError("ScriptNotFound", "Could not read " + path.filename().string()));
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string describeScript(const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        const auto start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos) continue;
        if (line.compare(start, 2, "--") != 0) return {};
        auto body = line.substr(start + 2);
        const auto first = body.find_first_not_of(" \t\r");
        if (first == std::string::npos) return {};
        body = body.substr(first);
        while (!body.empty() && (body.back() == '\r' || body.back() == ' ')) body.pop_back();
        if (body.size() > 200) body.resize(200);
        return script::sanitizeUtf8(body);
    }
    return {};
}

void listFolder(const std::filesystem::path& folder, const char* origin, nlohmann::json& out) {
    std::error_code ec;
    if (folder.empty() || !std::filesystem::is_directory(folder, ec)) return;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec) && it->path().extension() == ".lua") files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        auto text = readSmallFile(file);
        out.push_back({
            {"file", file.filename().string()},
            {"name", file.stem().string()},
            {"origin", origin},
            {"description", text ? describeScript(*text) : std::string{}},
        });
    }
}

template <class T>
T optionValue(const nlohmann::json& options, const char* key, T fallback) {
    const auto it = options.find(key);
    if (it == options.end() || it->is_null()) return fallback;
    return it->template get<T>();
}

Result<script::RunOptions> parseOptions(const nlohmann::json& args) {
    if (!args.is_array() || args.empty() || !args[0].is_object()) {
        return std::unexpected(scriptError("InvalidScriptOptions", "Expected one options object"));
    }
    const auto& o = args[0];
    script::RunOptions options;
    try {
        options.source = optionValue<std::string>(o, "source", {});
        options.chunkName = optionValue<std::string>(o, "name", "script");
        options.targetPlugin = optionValue<std::string>(o, "targetPlugin", {});
        options.sourcePlugin = optionValue<std::string>(o, "sourcePlugin", {});
        options.formKeys = optionValue<std::vector<std::string>>(o, "formKeys", {});
        options.signatures = optionValue<std::vector<std::string>>(o, "signatures", {});
        options.dryRun = optionValue<bool>(o, "dryRun", true);
        options.save = optionValue<bool>(o, "save", false);
        const auto maxWrites = optionValue<long long>(o, "maxWrites", 10000);
        options.maxWrites = static_cast<std::size_t>(std::clamp<long long>(maxWrites, 0, 1000000));
        const auto seconds = optionValue<long long>(o, "timeLimitSeconds", 600);
        options.timeLimit = std::chrono::seconds(std::clamp<long long>(seconds, 1, 3600));
    } catch (const std::exception& error) {
        return std::unexpected(scriptError("InvalidScriptOptions", error.what()));
    }
    if (options.source.empty()) return std::unexpected(scriptError("InvalidScriptOptions", "The script text is empty"));
    if (options.source.size() > kMaxScriptBytes) {
        return std::unexpected(scriptError("ScriptTooLarge", "Script is larger than 1 MiB"));
    }
    if (options.chunkName.empty() || options.chunkName.size() > 100) options.chunkName = "script";
    return options;
}

std::string stringArg(const nlohmann::json& args, std::size_t index) {
    if (!args.is_array() || index >= args.size() || !args[index].is_string()) return {};
    return args[index].get<std::string>();
}

}

struct ScriptTarget::Run {
    std::string id;
    std::atomic<bool> stop{false};
    std::atomic<bool> finished{false};
    std::mutex mutex;
    std::vector<std::string> lines;
    std::size_t dropped{0};
    std::size_t progressDone{0};
    std::size_t progressTotal{0};
    std::string progressText;
    script::RunSummary summary;
};

ScriptTarget::ScriptTarget(plugin::IPluginBackend& backend, events::EventBus* events, ScriptTargetConfig config)
    : backend_(backend), events_(events), config_(std::move(config)) {}

ScriptTarget::~ScriptTarget() {
    {
        std::scoped_lock lock(mutex_);
        if (run_) run_->stop.store(true);
    }
    if (worker_.joinable()) worker_.join();
}

void ScriptTarget::execute(const std::shared_ptr<Run>& run, script::RunOptions options) {
    script::RunHooks hooks;
    hooks.stop = &run->stop;
    hooks.log = [run](std::string_view text) {
        std::scoped_lock lock(run->mutex);
        run->lines.emplace_back(text);
        if (run->lines.size() > kMaxLogLines) {
            run->lines.erase(run->lines.begin(), run->lines.begin() + static_cast<std::ptrdiff_t>(kTrimLogLines));
            run->dropped += kTrimLogLines;
        }
    };
    hooks.progress = [run](std::size_t done, std::size_t total, std::string_view text) {
        std::scoped_lock lock(run->mutex);
        run->progressDone = done;
        run->progressTotal = total;
        run->progressText = script::sanitizeUtf8(text);
    };

    script::RunSummary summary;
    try {
        summary = script::runScript(backend_, options, hooks);
    } catch (const std::exception& error) {
        summary.status = script::RunStatus::failed;
        summary.error = script::sanitizeUtf8(error.what());
    }
    {
        std::scoped_lock lock(run->mutex);
        run->summary = summary;
    }
    if (events_ != nullptr && !summary.dryRun && summary.writes > 0) {
        nlohmann::json payload{{"Type", "PluginChanged"}, {"Target", "script"}, {"Method", "Start"}};
        if (!options.targetPlugin.empty()) payload["Plugin"] = options.targetPlugin;
        events_->publish(events::Event{"PluginChanged", std::move(payload)});
    }
    busy_.store(false);
    run->finished.store(true);
}

Result<nlohmann::json> ScriptTarget::start(const nlohmann::json& args) {
    auto options = parseOptions(args);
    if (!options) return std::unexpected(options.error());
    bool expected = false;
    if (!busy_.compare_exchange_strong(expected, true)) {
        return std::unexpected(scriptError("ScriptBusy", "A script is already running"));
    }
    std::scoped_lock lock(mutex_);
    if (worker_.joinable()) worker_.join();
    auto run = std::make_shared<Run>();
    run->id = "run-" + std::to_string(counter_.fetch_add(1) + 1);
    run_ = run;
    try {
        worker_ = std::thread([this, run, opts = std::move(*options)]() mutable { execute(run, std::move(opts)); });
    } catch (const std::exception& error) {
        busy_.store(false);
        return std::unexpected(scriptError("ScriptStartFailed", error.what()));
    }
    return nlohmann::json{{"runId", run->id}};
}

Result<nlohmann::json> ScriptTarget::runSync(const nlohmann::json& args) {
    auto options = parseOptions(args);
    if (!options) return std::unexpected(options.error());
    bool expected = false;
    if (!busy_.compare_exchange_strong(expected, true)) {
        return std::unexpected(scriptError("ScriptBusy", "A script is already running"));
    }
    std::vector<std::string> lines;
    std::size_t omitted = 0;
    script::RunHooks hooks;
    hooks.log = [&](std::string_view text) {
        if (lines.size() < kSyncLogLines) lines.emplace_back(text);
        else ++omitted;
    };
    script::RunSummary summary;
    try {
        summary = script::runScript(backend_, *options, hooks);
    } catch (const std::exception& error) {
        summary.status = script::RunStatus::failed;
        summary.error = script::sanitizeUtf8(error.what());
    }
    busy_.store(false);
    if (events_ != nullptr && !summary.dryRun && summary.writes > 0) {
        nlohmann::json payload{{"Type", "PluginChanged"}, {"Target", "script"}, {"Method", "RunSync"}};
        if (!options->targetPlugin.empty()) payload["Plugin"] = options->targetPlugin;
        events_->publish(events::Event{"PluginChanged", std::move(payload)});
    }
    auto out = summary.toJson();
    out["log"] = lines;
    out["logOmitted"] = omitted;
    return out;
}

Result<nlohmann::json> ScriptTarget::poll(const nlohmann::json& args) {
    const auto runId = stringArg(args, 0);
    std::size_t cursor = 0;
    if (args.is_array() && args.size() > 1 && args[1].is_number_unsigned()) cursor = args[1].get<std::size_t>();
    std::shared_ptr<Run> run;
    {
        std::scoped_lock lock(mutex_);
        run = run_;
    }
    if (!run || run->id != runId) return std::unexpected(scriptError("UnknownScriptRun", "No such script run"));
    std::scoped_lock lock(run->mutex);
    const auto from = std::max(cursor, run->dropped) - run->dropped;
    nlohmann::json lines = nlohmann::json::array();
    for (std::size_t i = from; i < run->lines.size(); ++i) lines.push_back(run->lines[i]);
    nlohmann::json out{
        {"runId", run->id},
        {"running", !run->finished.load()},
        {"cursor", run->dropped + run->lines.size()},
        {"lines", std::move(lines)},
        {"progress", {{"done", run->progressDone}, {"total", run->progressTotal}, {"text", run->progressText}}},
    };
    if (run->finished.load()) out["summary"] = run->summary.toJson();
    return out;
}

Result<nlohmann::json> ScriptTarget::stop(const nlohmann::json& args) {
    const auto runId = stringArg(args, 0);
    std::scoped_lock lock(mutex_);
    if (!run_ || run_->id != runId) return std::unexpected(scriptError("UnknownScriptRun", "No such script run"));
    run_->stop.store(true);
    return nlohmann::json{{"stopping", !run_->finished.load()}};
}

Result<nlohmann::json> ScriptTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "Start") return start(args);
    if (method == "RunSync") return runSync(args);
    if (method == "Poll") return poll(args);
    if (method == "Stop") return stop(args);
    if (method == "Folders") {
        return nlohmann::json{
            {"bundled", config_.bundledDirectory.string()},
            {"user", config_.userDirectory.string()},
        };
    }
    if (method == "ListScripts") {
        nlohmann::json out = nlohmann::json::array();
        listFolder(config_.userDirectory, "user", out);
        listFolder(config_.bundledDirectory, "bundled", out);
        return out;
    }
    if (method == "ReadScript" || method == "DeleteScript") {
        const auto file = withLuaExtension(stringArg(args, 0));
        const auto origin = stringArg(args, 1);
        if (!safeScriptName(file)) return std::unexpected(scriptError("InvalidScriptName", "Script name is not allowed"));
        if (method == "DeleteScript") {
            std::error_code ec;
            const bool removed = std::filesystem::remove(config_.userDirectory / file, ec);
            if (ec) return std::unexpected(scriptError("ScriptDeleteFailed", ec.message()));
            return nlohmann::json{{"deleted", removed}};
        }
        const auto& folder = origin == "bundled" ? config_.bundledDirectory : config_.userDirectory;
        auto text = readSmallFile(folder / file);
        if (!text) return std::unexpected(text.error());
        return nlohmann::json{{"file", file}, {"origin", origin == "bundled" ? "bundled" : "user"}, {"text", script::sanitizeUtf8(*text)}};
    }
    if (method == "SaveScript") {
        const auto file = withLuaExtension(stringArg(args, 0));
        const auto text = stringArg(args, 1);
        if (!safeScriptName(file)) return std::unexpected(scriptError("InvalidScriptName", "Script name is not allowed"));
        if (text.size() > kMaxScriptBytes) return std::unexpected(scriptError("ScriptTooLarge", "Script is larger than 1 MiB"));
        if (config_.userDirectory.empty()) return std::unexpected(scriptError("ScriptFolderMissing", "No user scripts folder is configured"));
        std::error_code ec;
        std::filesystem::create_directories(config_.userDirectory, ec);
        if (ec) return std::unexpected(scriptError("ScriptSaveFailed", ec.message()));
        std::ofstream out(config_.userDirectory / file, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) return std::unexpected(scriptError("ScriptSaveFailed", "Could not write " + file));
        return nlohmann::json{{"file", file}, {"origin", "user"}};
    }
    return std::unexpected(scriptError("UnknownMethod", "Unknown script RPC method: " + std::string(method)));
}

}
