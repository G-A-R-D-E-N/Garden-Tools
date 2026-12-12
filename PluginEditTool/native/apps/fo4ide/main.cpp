#include "CkCli.hpp"
#include "CliModes.hpp"
#include "HostSetup.hpp"
#include "McpAttach.hpp"
#include "McpTools.hpp"
#include "PluginCheck.hpp"
#include "ScriptCli.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cwchar>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <system_error>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#endif

#include <fo4/c_api.h>
#include <fo4ide/app/ArchiveTarget.hpp>
#include <fo4ide/app/AssetPipelineTarget.hpp>
#include <fo4ide/app/AudioTarget.hpp>
#include <fo4ide/app/FomodTarget.hpp>
#include <fo4ide/app/DebugChecksTarget.hpp>
#include <fo4ide/app/DebugToolsTarget.hpp>
#include <fo4ide/app/DoctorService.hpp>
#include <fo4ide/app/DestructibleTarget.hpp>
#include <fo4ide/app/DiagnosticsTarget.hpp>
#include <fo4ide/app/PapyrusLogTarget.hpp>
#include <fo4ide/app/GuiEndpoint.hpp>
#include <fo4ide/app/LayoutTarget.hpp>
#include <fo4ide/app/LodTarget.hpp>
#include <fo4ide/app/MaterialTarget.hpp>
#include <fo4ide/app/PatcherIniTarget.hpp>
#include <fo4ide/app/PreviewTarget.hpp>
#include <fo4ide/app/SaveTarget.hpp>
#include <fo4ide/app/ScriptTarget.hpp>
#include <fo4ide/app/SwfTarget.hpp>
#include <fo4ide/app/AssistantService.hpp>
#include <fo4ide/app/UpdateService.hpp>
#include <fo4ide/app/UpdateTarget.hpp>
#include <fo4ide/archive/RadicleArchiveBackend.hpp>
#include <fo4ide/http/HttpServer.hpp>
#include <fo4ide/platform/NativeWindow.hpp>
#include <fo4ide/rpc/PrevisTarget.hpp>

namespace {

std::atomic_bool stopRequested{false};

void requestStop(int) {
    stopRequested.store(true);
}

#ifdef _WIN32
constexpr const char* kWebView2Url = "https://developer.microsoft.com/microsoft-edge/webview2/";
std::wstring crashDumpDirectory;
std::atomic_bool crashDialogEnabled{true};

LONG WINAPI writeCrashDump(EXCEPTION_POINTERS* exception) {
    static volatile LONG entered = 0;
    if (InterlockedExchange(&entered, 1) != 0) return EXCEPTION_CONTINUE_SEARCH;

    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t name[64];
    swprintf(name, sizeof(name) / sizeof(name[0]), L"FO4IDE-crash-%04d%02d%02d-%02d%02d%02d.dmp",
             now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::wstring path = crashDumpDirectory + L"\\" + name;

    bool written = false;
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION info{};
        info.ThreadId = GetCurrentThreadId();
        info.ExceptionPointers = exception;
        info.ClientPointers = FALSE;
        written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpWithDataSegs,
                                    exception != nullptr ? &info : nullptr, nullptr, nullptr) != FALSE;
        CloseHandle(file);
    }

    std::wstring message = L"FO4IDE crashed.\n\n";
    if (written) {
        message += L"A crash dump was saved to:\n" + path + L"\n\nPlease attach it to your bug report.";
    } else {
        message += L"A crash dump could not be written. Please attach the logs in:\n" +
                   crashDumpDirectory + L"\n\nto your bug report.";
    }
    if (crashDialogEnabled.load()) MessageBoxW(nullptr, message.c_str(), L"FO4IDE crash", MB_OK | MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
}

void installCrashHandler(const std::filesystem::path& directory) {
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    crashDumpDirectory = directory.wstring();
    SetUnhandledExceptionFilter(writeCrashDump);
}

void showWebView2Missing(const std::string& detail) {
    const std::string message =
        std::string("FO4IDE needs the Microsoft Edge WebView2 Runtime to show its window, and it could not be started.\n\n"
                    "Install the Evergreen WebView2 Runtime from:\n") +
        kWebView2Url + "\n\nThen start FO4IDE again.\n\nDetails: " + detail;
    MessageBoxA(nullptr, message.c_str(), "FO4IDE - WebView2 Runtime required", MB_OK | MB_ICONERROR);
}
#endif

}

int main(int argc, char** argv) {
    fo4ide::app::CliArgs cliArgs;
    {
        fo4ide::app::parseCliArgs(argc, argv, cliArgs);
        fo4ide::settings::Settings cliSettings;
        if (auto loaded = fo4ide::settings::Store(configDirectory() / "settings.json").load()) {
            cliSettings = std::move(*loaded);
        }
        int cliExit = 0;
        if (fo4ide::app::runCliModeIfRequested(argc, argv, cliSettings, cliExit)) return cliExit;
    }

    {
        int checkExit = 0;
        if (fo4ide::app::runPluginCheckIfRequested(argc, argv, checkExit)) return checkExit;
    }

    {
        int scriptExit = 0;
        if (fo4ide::app::runScriptCliIfRequested(argc, argv, scriptExit)) return scriptExit;
    }

    {
        bool doctorRequested = false;
        bool doctorJson = false;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg(argv[i]);
            if (arg == "--doctor") doctorRequested = true;
            else if (arg == "--json") doctorJson = true;
        }
        if (doctorRequested) {
            const auto configDir = configDirectory();
            fo4ide::settings::Store store(configDir / "settings.json");
            fo4ide::app::DoctorOptions options;
            if (auto loaded = store.load()) options.settings = std::move(*loaded);
            if (!cliArgs.env.data.empty()) options.settings.dataFolder = cliArgs.env.data;
            if (argc > 0 && argv[0] != nullptr) options.executablePath = argv[0];
            const auto report = fo4ide::app::runDoctorChecks(options);
            std::cout << (doctorJson ? report.toJson().dump(2) + "\n" : report.formatText());
            return report.healthy ? 0 : 1;
        }
    }

    const auto configDir = configDirectory();
    auto logInit = fo4ide::logging::initialize({.directory = configDir / "logs"});
    if (!logInit) {
        std::cerr << "Logging initialization failed: " << logInit.error().message << '\n';
        return 1;
    }

#ifdef _WIN32
    installCrashHandler(configDir / "logs");
#endif

    auto log = fo4ide::logging::get("app");
    log->info("FO4IDE native host starting");

    fo4ide::settings::Store settingsStore(configDir / "settings.json");
    fo4ide::settings::Settings loadedSettings;
    if (auto loaded = settingsStore.load()) {
        loadedSettings = std::move(*loaded);
    } else {
        log->warn("Settings load failed: {}", loaded.error().message);
    }
    fo4ide::settings::SharedSettings currentSettings(std::move(loadedSettings));

    fo4ide::process::ReprocRunner processRunner;
    fo4ide::platform::NativeServices platformServices(processRunner);
    fo4ide::tools::Locator toolLocator(currentSettings, argv[0]);
    fo4ide::assets::NifService nifService;
    fo4ide::hkx::HkxService hkxService;
    fo4ide::audio::AudioService audioService(processRunner, toolLocator);
    fo4ide::material::MaterialService materialService;
    fo4ide::archive::RadicleArchiveBackend archiveBackend;
    fo4ide::archive::ArchiveService archiveService(processRunner, toolLocator, archiveBackend);
    fo4ide::assets::TextureResolver textureResolver;
    textureResolver.setSessionRoots(textureRootsForSettings(currentSettings.snapshot()));
    fo4ide::events::EventBus events;
    fo4ide::plugin::RadiclePluginBackend plugins;
    if (const auto falloutRoot = toolLocator.fallout4Root(); !falloutRoot.empty()) {
        plugins.setDataDirectory(falloutRoot / "Data");
    }
    if (!cliArgs.env.data.empty()) plugins.setDataDirectory(cliArgs.env.data);
    plugins.setAllowDirectSaves(cliArgs.env.allowDirectSaves);
    plugins.setPrevisOutputRoot(currentSettings.snapshot().previsOutputFolder);
    fo4ide::rpc::Dispatcher rpc;
    auto appInteropTarget = std::make_shared<fo4ide::app::AppInteropTarget>(
        settingsStore, currentSettings, platformServices, plugins);
    plugins.setModGroupsStore({
        [weak = std::weak_ptr(appInteropTarget)] {
            const auto target = weak.lock();
            const auto snapshot = target ? target->snapshot() : std::nullopt;
            return snapshot ? snapshot->instance.profile : std::string{};
        },
        [&currentSettings](const std::string& profile) {
            const auto settings = currentSettings.snapshot();
            if (!settings.extra.is_object() || !settings.extra.contains("modGroups")) return nlohmann::json::array();
            const auto& all = settings.extra.at("modGroups");
            return all.is_object() && all.contains(profile) ? all.at(profile) : nlohmann::json::array();
        },
        [&currentSettings, &settingsStore](const std::string& profile, const nlohmann::json& groups) -> fo4ide::Result<void> {
            return currentSettings.update([&](fo4ide::settings::Settings& current) -> fo4ide::Result<void> {
                const auto previous = current;
                if (!current.extra.is_object()) current.extra = nlohmann::json::object();
                auto& all = current.extra["modGroups"];
                if (!all.is_object()) all = nlohmann::json::object();
                all[profile] = groups;
                auto stored = settingsStore.save(current);
                if (!stored) current = previous;
                return stored;
            });
        },
    });
    appInteropTarget->setDataFolderResolver([&cliArgs, &currentSettings, executable = std::filesystem::path(argv[0])]()
                                                -> fo4ide::Result<nlohmann::json> {
        const auto saved = currentSettings.snapshot();
        auto env = cliArgs.env;
        if (!saved.dataFolder.empty()) env.data.clear();
        const auto order = fo4ide::app::resolveCliLoadOrder(env, saved, executable, {});
        if (!order.error.empty()) return std::unexpected(fo4ide::Error{"DataFolderUnavailable", order.error});
        auto plugins = nlohmann::json::array();
        for (const auto& entry : order.entries) {
            plugins.push_back({{"name", entry.name}, {"path", entry.path.string()},
                               {"source", entry.source}, {"resolved", true}});
        }
        return nlohmann::json{{"dataFolder", order.dataDirectory.string()}, {"plugins", std::move(plugins)}};
    });
    auto refreshingAppInteropTarget = std::make_shared<RefreshingAppInteropTarget>(
        appInteropTarget, currentSettings, textureResolver);

    auto swfTarget = std::make_shared<fo4ide::app::SwfTarget>([&currentSettings] {
        return fo4ide::app::swfRootsFor(currentSettings.snapshot());
    }, platformServices);

    fo4ide::app::UpdateService::Config updateConfig;
    updateConfig.exeDir = std::filesystem::absolute(argv[0]).parent_path();
#ifdef FO4IDE_VERSION
    updateConfig.fallbackVersion = FO4IDE_VERSION;
#endif
    updateConfig.fallbackRadicleAbi =
        std::to_string(radicle_abi_major()) + "." + std::to_string(radicle_abi_minor());
    const auto buildInfo = fo4ide::app::readBuildInfo(
        updateConfig.exeDir, updateConfig.fallbackVersion, updateConfig.fallbackRadicleAbi);
    const std::string versionText = buildInfo.version.empty() ? "unknown" : buildInfo.version;
    updateConfig.repositoryProvider = [&currentSettings] {
        return currentSettings.snapshot().updateRepository;
    };
    updateConfig.requestShutdown = [] {
        stopRequested.store(true);
        std::_Exit(0);
    };
    fo4ide::app::UpdateService updateService(std::move(updateConfig));

    auto cellTarget = std::make_shared<fo4ide::app::CellTarget>(plugins, nifService, textureResolver);
    if (!registerTarget(rpc, "app", std::make_shared<AppTarget>(plugins, archiveService), log) ||
        !registerTarget(rpc, "appInterop", refreshingAppInteropTarget, log) ||
        !registerTarget(rpc, "settings", std::make_shared<RefreshingSettingsTarget>(settingsStore, currentSettings, platformServices, processRunner, textureResolver, plugins, argv[0]), log) ||
        !registerTarget(rpc, "nif", std::make_shared<fo4ide::app::NifTarget>(nifService, textureResolver, platformServices, plugins), log) ||
        !registerTarget(rpc, "hkx", std::make_shared<fo4ide::app::HkxTarget>(hkxService), log) ||
        !registerTarget(rpc, "papyrus", std::make_shared<fo4ide::app::PapyrusTarget>(processRunner, toolLocator, platformServices), log) ||
        !registerTarget(rpc, "audio", std::make_shared<fo4ide::app::AudioTarget>(audioService, platformServices), log) ||
        !registerTarget(rpc, "fomod", std::make_shared<fo4ide::app::FomodTarget>(platformServices), log) ||
        !registerTarget(rpc, "material", std::make_shared<fo4ide::app::MaterialTarget>(materialService, platformServices, toolLocator), log) ||
        !registerTarget(rpc, "patcherini", std::make_shared<fo4ide::app::PatcherIniTarget>(platformServices, [&plugins, &currentSettings] {
            if (auto dir = plugins.dataDirectory(); !dir.empty()) return dir;
            const auto settings = currentSettings.snapshot();
            if (!settings.dataFolder.empty()) return settings.dataFolder;
            return settings.fallout4Path.empty() ? std::filesystem::path{} : settings.fallout4Path / "Data";
        }), log) ||
        !registerTarget(rpc, "lod", std::make_shared<fo4ide::app::LodTarget>(), log) ||
        !registerTarget(rpc, "archive", std::make_shared<fo4ide::app::ArchiveTarget>(archiveService, platformServices), log) ||
        !registerTarget(rpc, "assetPipeline", std::make_shared<fo4ide::app::AssetPipelineTarget>(archiveService, textureResolver, plugins), log) ||
        !registerTarget(rpc, "backend", std::make_shared<fo4ide::app::PluginBackendTarget>(plugins, "backend"), log) ||
        !registerTarget(rpc, "masters", std::make_shared<fo4ide::app::PluginBackendTarget>(plugins, "masters"), log) ||
        !registerTarget(rpc, "records", std::make_shared<fo4ide::app::PluginBackendTarget>(plugins, "records"), log) ||
        !registerTarget(rpc, "plugin", std::make_shared<fo4ide::app::PluginBackendTarget>(plugins, "plugin"), log) ||
        !registerTarget(rpc, "cell", cellTarget, log) ||
        !registerTarget(rpc, "preview", std::make_shared<fo4ide::app::PreviewTarget>(*cellTarget, &textureResolver), log) ||
        !registerTarget(rpc, "assets", std::make_shared<fo4ide::app::PluginBackendTarget>(plugins, "assets"), log) ||
        !registerTarget(rpc, "layout", std::make_shared<fo4ide::app::LayoutTarget>(plugins, fo4ide::app::nifGeometryProvider(nifService, textureResolver)), log) ||
        !registerTarget(rpc, "strings", std::make_shared<fo4ide::app::PluginBackendTarget>(plugins, "strings"), log) ||
        !registerTarget(rpc, "graph", std::make_shared<fo4ide::app::GraphTarget>(platformServices, toolLocator), log) ||
        !registerTarget(rpc, "previs", std::make_shared<fo4ide::rpc::PrevisTarget>(plugins, currentSettings), log) ||
        !registerTarget(rpc, "diagnostics", std::make_shared<fo4ide::app::DiagnosticsTarget>(plugins, textureResolver), log) ||
        !registerTarget(rpc, "destructible", std::make_shared<fo4ide::app::DestructibleTarget>(plugins), log) ||
        !registerTarget(rpc, "papyrusLog", std::make_shared<fo4ide::app::PapyrusLogTarget>(plugins), log) ||
        !registerTarget(rpc, "swf", swfTarget, log) ||
        !registerTarget(rpc, "save", std::make_shared<fo4ide::app::SaveTarget>(
            platformServices,
            [appInteropTarget] {
                if (const auto snapshot = appInteropTarget->snapshot()) {
                    return snapshot->loadOrder;
                }
                return std::vector<std::string>{};
            }), log) ||
        !registerTarget(rpc, "script", std::make_shared<fo4ide::app::ScriptTarget>(
            plugins, &events,
            fo4ide::app::ScriptTargetConfig{
                std::filesystem::absolute(argv[0]).parent_path() / "scripts",
                configDir / "scripts"}), log) ||
        !registerTarget(rpc, "assistant", std::make_shared<fo4ide::app::AssistantTarget>(
            currentSettings, fo4ide::app::platformAssistantHttpPost()), log) ||
        !registerTarget(rpc, "updater", std::make_shared<fo4ide::app::UpdateTarget>(updateService, &plugins), log)) {
        fo4ide::logging::shutdown();
        return 1;
    }

    const char* debugChecksFlag = std::getenv("FO4IDE_DEBUG_CHECKS");
    if (debugChecksFlag != nullptr && std::string_view(debugChecksFlag) == "1" &&
        !registerTarget(rpc, "debugChecks",
                        std::make_shared<fo4ide::app::DebugChecksTarget>(fo4ide::app::defaultRdfScript(), processRunner),
                        log)) {
        fo4ide::logging::shutdown();
        return 1;
    }

    hkxService.setImplicitReadFilter(fo4ide::app::readAllowedFilter(currentSettings, autoRootResolver(toolLocator, appInteropTarget)));
    fo4ide::mcp::Registry mcpRegistry;
    fo4ide::app::DebugToolsEnv debugToolsEnv;
    debugToolsEnv.mcp = [&mcpRegistry] { return nlohmann::json{{"toolCount", mcpRegistry.definitions().size()}}; };
    debugToolsEnv.logFile = configDir / "logs" / "FO4IDE.log";
    debugToolsEnv.call = [&rpc](const std::string& target, const std::string& method,
                                const nlohmann::json& args) -> fo4ide::Result<nlohmann::json> {
        auto response = rpc.invoke(fo4ide::rpc::Request{target, method, args});
        if (!response.ok) return std::unexpected(fo4ide::Error{response.type, response.error});
        return std::move(response.value);
    };
    debugToolsEnv.settings = [&currentSettings] { return nlohmann::json(currentSettings.snapshot()); };
    debugToolsEnv.snapshot = [appInteropTarget] { return appInteropTarget->snapshot(); };
    debugToolsEnv.gameRoot = [&toolLocator] { return toolLocator.fallout4Root(); };
    debugToolsEnv.assets = [&textureResolver] { return textureResolver.assetResolver(); };
#ifdef FO4IDE_VERSION
    debugToolsEnv.fo4ideVersion = FO4IDE_VERSION;
#endif
    debugToolsEnv.exeDir = std::filesystem::absolute(argv[0]).parent_path();
    auto debugToolsTarget = std::make_shared<fo4ide::app::DebugToolsTarget>(std::move(debugToolsEnv));
    struct DebugToolsShutdown {
        std::shared_ptr<fo4ide::app::DebugToolsTarget> target;
        ~DebugToolsShutdown() { target->shutdown(); }
    } debugToolsShutdown{debugToolsTarget};
    if (!registerTarget(rpc, "debugTools", debugToolsTarget, log)) {
        fo4ide::logging::shutdown();
        return 1;
    }

    if (!registerNativeMcpTools(mcpRegistry, rpc, log, currentSettings,
                                autoRootResolver(toolLocator, appInteropTarget))) {
        fo4ide::logging::shutdown();
        return 1;
    }

    bool printHealth = false;
    bool runServer = false;
    bool openBrowser = false;
    bool openWindow = false;
    bool runMcp = false;
    bool startConflictsView = false;
    std::string startupFilter;
    int requestedPort = 0;
    std::string mo2Instance;
    AttachOptions attachOptions;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--health") printHealth = true;
        if (arg == "--attach" || arg.starts_with("--attach=")) {
            attachOptions.requested = true;
            const auto value = arg.size() > 8 ? arg.substr(9) : std::string_view{};
            if (!value.empty() && value != "auto") {
                const auto port = fo4ide::http::parsePort(value);
                if (!port || *port == 0) {
                    std::cerr << "--attach requires auto or a port from 1 to 65535\n";
                    fo4ide::logging::shutdown();
                    return 6;
                }
                attachOptions.port = *port;
            }
        }
        if (arg == "--token") {
            if (i + 1 >= argc || !fo4ide::app::isAccessToken(argv[i + 1])) {
                std::cerr << "--token requires a 32-character lowercase hex token\n";
                fo4ide::logging::shutdown();
                return 6;
            }
            attachOptions.token = argv[++i];
        }
        if (arg == "--headless" || arg == "--serve") runServer = true;
        if (arg == "--browser") { runServer = true; openBrowser = true; }
        if (arg == "--window") { runServer = true; openWindow = true; }
        if (arg == "--mcp") runMcp = true;
        if (arg == "--vqsc" || arg == "--conflicts") startConflictsView = true;
        if (arg == "--qsc" || arg == "--quickshowconflicts") fo4ide::app::appendFilterSpec(startupFilter, "preset=conflicts");
        if (arg == "--filter") {
            std::string spec;
            if (!fo4ide::app::takeValue(argc, argv, i, spec)) {
                std::cerr << "--filter requires a filter spec\n";
                fo4ide::logging::shutdown();
                return 6;
            }
            fo4ide::app::appendFilterSpec(startupFilter, spec);
        }
        if (arg == "--mo2") {
            if (i + 1 >= argc || std::string_view(argv[i + 1]).starts_with("--")) {
                std::cerr << "--mo2 requires an instance folder\n";
                fo4ide::logging::shutdown();
                return 6;
            }
            mo2Instance = argv[++i];
            if (mo2Instance.empty()) {
                std::cerr << "--mo2 requires a nonempty instance folder\n";
                fo4ide::logging::shutdown();
                return 6;
            }
        }
        if (arg == "--port") {
            const auto port = i + 1 < argc ? fo4ide::http::parsePort(argv[i + 1]) : std::nullopt;
            if (!port) {
                std::cerr << "--port requires a whole number from 0 to 65535\n";
                fo4ide::logging::shutdown();
                return 6;
            }
            requestedPort = *port;
            ++i;
        }
    }

    if (!startupFilter.empty()) {
        fo4ide::app::RecordFilterSpec spec;
        if (const auto bad = fo4ide::app::parseRecordFilterSpec(startupFilter, spec); !bad.empty()) {
            std::cerr << bad << '\n';
            fo4ide::logging::shutdown();
            return 6;
        }
    }

    fo4ide::rpc::Dispatcher attachedRpc;
    fo4ide::mcp::Registry attachedRegistry;
#ifdef _WIN32
    crashDialogEnabled.store(!runMcp && (openWindow || (!printHealth && !runServer)));
#endif
    const bool attachMode = runMcp && attachOptions.requested;
    const auto attach = attachMode ? attachMcpToGui(configDir, attachOptions, attachedRpc) : AttachOutcome{};
    if (attachMode) {
        std::cerr << (attach.attached ? "fo4ide: MCP mode: attached to running GUI, " : "fo4ide: MCP mode: in-process, GUI attach unavailable: ")
                  << attach.message << '\n';
        if (attach.attached && !registerNativeMcpTools(attachedRegistry, attachedRpc, log, currentSettings,
                                                       autoRootResolver(toolLocator, appInteropTarget))) {
            fo4ide::logging::shutdown();
            return 1;
        }
    }

    if (!mo2Instance.empty() && !attach.attached) {
        if (runMcp) {
            std::error_code ec;
            if (!std::filesystem::is_directory(mo2Instance, ec)) {
                std::cerr << "MO2 load failed: instance folder not found: " << mo2Instance << '\n';
                fo4ide::logging::shutdown();
                return 6;
            }
            mcpRegistry.setBeforeFirstCall([&rpc, mo2Instance]() -> std::optional<std::string> {
                const auto loaded = rpc.invoke({"appInterop", "OpenMo2Profile", nlohmann::json::array({mo2Instance})});
                if (loaded.ok) return std::nullopt;
                std::cerr << "MO2 load failed: " << loaded.error << '\n';
                return "MO2 load failed: " + loaded.error;
            });
        } else {
            const auto loaded = rpc.invoke({"appInterop", "OpenMo2Profile", nlohmann::json::array({mo2Instance})});
            if (!loaded.ok) {
                std::cerr << "MO2 load failed: " << loaded.error << '\n';
                fo4ide::logging::shutdown();
                return 6;
            }
        }
    }

    if (cliArgs.env.requested() && mo2Instance.empty() && !attach.attached) {
        const auto order = fo4ide::app::resolveCliLoadOrder(
            cliArgs.env, currentSettings.snapshot(), argv[0], std::string{});
        const auto failed = order.error.empty() ? fo4ide::app::loadCliLoadOrder(plugins, order) : order.error;
        if (!failed.empty()) {
            std::cerr << failed << '\n';
            fo4ide::logging::shutdown();
            return 6;
        }
    }

    if (!printHealth && !runMcp && !runServer) {
#if defined(_WIN32)
        runServer = true;
        openWindow = true;
#else
        runServer = true;
        openBrowser = true;
#endif
    }

    if (runMcp) {
        log->info("Starting native stdio MCP server");
        fo4ide::mcp::StdioServer server(attach.attached ? attachedRegistry : mcpRegistry, versionText);
        server.run(std::cin, std::cout);
        events.shutdown();
        fo4ide::logging::shutdown();
        return 0;
    }

    if (printHealth) {
        const auto response = rpc.invoke({"app", "GetHealth", nlohmann::json::array()});
        std::cout << response.toJson().dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
    }

#if defined(FO4IDE_HAS_HTTP)
    if (runServer) {
        const auto webRoot = webRootFromArgs(argc, argv);
        if (webRoot.empty()) {
            std::cerr << "web/dist was not found. Build it with: cd web && npm ci && npm run build\n";
            fo4ide::logging::shutdown();
            return 2;
        }

        const auto token = newAccessToken();
        fo4ide::http::HttpServer server(rpc, events);
        auto started = server.start({
            .host = "127.0.0.1",
            .port = requestedPort,
            .webRoot = webRoot,
            .token = token,
        });
        if (!started) {
            std::cerr << "HTTP server failed: " << started.error().message << '\n';
            fo4ide::logging::shutdown();
            return 3;
        }

        const auto baseUrl = "http://127.0.0.1:" + std::to_string(*started) + "/#/main";
        const auto url = baseUrl + "?t=" + token + (startConflictsView ? "&view=conflicts" : "") +
                          (startupFilter.empty() ? "" : "&filter=" + fo4ide::app::percentEncode(startupFilter));
        std::cout << "FO4IDE native server: " << url << '\n';
        log->info("HTTP server listening at {}", baseUrl);

        const auto endpointFile = fo4ide::app::guiEndpointPath(configDir);
        const fo4ide::app::GuiEndpoint endpoint{
            .pid = fo4ide::app::currentProcessId(),
            .port = *started,
            .token = token,
            .instance = mo2Instance,
        };
        if (auto written = fo4ide::app::writeGuiEndpoint(endpointFile, endpoint); !written) {
            log->warn("GUI endpoint file was not written: {}", written.error().message);
        }

        int exitCode = 0;
        if (openWindow) {
            fo4ide::platform::NativeWindow window;
            auto windowResult = window.run({
                .title = "FO4IDE " + versionText,
                .url = url,
                .userDataDirectory = configDir / "WebView2",
                .width = 1440,
                .height = 900,
                .onPopoutChanged = [&events](std::string_view route, bool open) {
                    nlohmann::json payload{
                        {"Type", "PopoutWindow"},
                        {"Route", std::string(route)},
                        {"Open", open}
                    };
                    events.publish(fo4ide::events::Event{"PopoutWindow", std::move(payload)});
                },
                .pendingPluginNames = [&plugins, log]() -> std::optional<std::vector<std::string>> {
                    auto names = plugins.tryPendingPluginNames();
                    if (!names) log->warn("Close requested while the plugin backend was busy; asking without plugin names");
                    return names;
                },
            });
            if (!windowResult) {
                log->error("Native window failed: {}", windowResult.error().message);
                std::cerr << "Native window failed: " << windowResult.error().message << '\n';
#ifdef _WIN32
                showWebView2Missing(windowResult.error().message);
#endif
                exitCode = 5;
            } else {
                exitCode = *windowResult;
            }
        } else {
            if (openBrowser) {
                auto opened = platformServices.openExternal(url);
                if (!opened) log->warn("Could not open browser: {}", opened.error().message);
            }
            std::signal(SIGINT, requestStop);
            std::signal(SIGTERM, requestStop);
            while (!stopRequested.load()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        server.stop();
        fo4ide::app::removeGuiEndpoint(fo4ide::app::guiEndpointPath(configDir), fo4ide::app::currentProcessId());
        events.shutdown();
        log->info("FO4IDE native host stopped");
        fo4ide::logging::shutdown();
        return exitCode;
    }
#else
    if (runServer) {
        std::cerr << "This build was configured with FO4IDE_BUILD_HTTP=OFF.\n";
        fo4ide::logging::shutdown();
        return 4;
    }
#endif

    events.shutdown();
    log->info("FO4IDE native host stopped");
    fo4ide::logging::shutdown();
    return 0;
}
