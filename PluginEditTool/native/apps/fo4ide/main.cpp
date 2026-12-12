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
#include <fo4ide/app/DataFilesTarget.hpp>
#include <fo4ide/assets/DataAssetIndex.hpp>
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

struct RuntimeFlags {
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
};

struct HostContext {
    fo4ide::settings::Store& settingsStore;
    fo4ide::settings::SharedSettings& currentSettings;
    fo4ide::process::ReprocRunner& processRunner;
    fo4ide::platform::NativeServices& platformServices;
    fo4ide::tools::Locator& toolLocator;
    fo4ide::assets::NifService& nifService;
    fo4ide::hkx::HkxService& hkxService;
    fo4ide::audio::AudioService& audioService;
    fo4ide::material::MaterialService& materialService;
    fo4ide::archive::ArchiveService& archiveService;
    fo4ide::assets::TextureResolver& textureResolver;
    fo4ide::events::EventBus& events;
    fo4ide::plugin::RadiclePluginBackend& plugins;
    fo4ide::rpc::Dispatcher& rpc;
    std::shared_ptr<fo4ide::app::AppInteropTarget> appInteropTarget;
    std::shared_ptr<RefreshingAppInteropTarget> refreshingAppInteropTarget;
    std::shared_ptr<fo4ide::assets::DataAssetIndex> dataAssetIndex;
    std::shared_ptr<fo4ide::app::SwfTarget> swfTarget;
    fo4ide::app::UpdateService& updateService;
    fo4ide::mcp::Registry& mcpRegistry;
    std::shared_ptr<spdlog::logger> log;
    std::string versionText;
};

std::optional<int> tryRunDoctor(int argc, char** argv, const fo4ide::app::CliArgs& cliArgs) {
    bool doctorRequested = false;
    bool doctorJson = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--doctor") doctorRequested = true;
        else if (arg == "--json") doctorJson = true;
    }
    if (!doctorRequested) return std::nullopt;
    fo4ide::settings::Store store(configDirectory() / "settings.json");
    fo4ide::app::DoctorOptions options;
    if (auto loaded = store.load()) options.settings = std::move(*loaded);
    if (!cliArgs.env.data.empty()) options.settings.dataFolder = cliArgs.env.data;
    if (argc > 0 && argv[0] != nullptr) options.executablePath = argv[0];
    const auto report = fo4ide::app::runDoctorChecks(options);
    std::cout << (doctorJson ? report.toJson().dump(2) + "\n" : report.formatText());
    return report.healthy ? 0 : 1;
}

std::optional<int> tryRunEarlyCommands(int argc, char** argv, fo4ide::app::CliArgs& cliArgs) {
    fo4ide::app::parseCliArgs(argc, argv, cliArgs);
    fo4ide::settings::Settings cliSettings;
    if (auto loaded = fo4ide::settings::Store(configDirectory() / "settings.json").load()) {
        cliSettings = std::move(*loaded);
    }
    int exitCode = 0;
    if (fo4ide::app::runCliModeIfRequested(argc, argv, cliSettings, exitCode)) return exitCode;
    if (fo4ide::app::runPluginCheckIfRequested(argc, argv, exitCode)) return exitCode;
    if (fo4ide::app::runScriptCliIfRequested(argc, argv, exitCode)) return exitCode;
    return tryRunDoctor(argc, argv, cliArgs);
}

int parseAttachOrTokenFlag(int argc, char** argv, int& i, RuntimeFlags& flags) {
    const std::string_view arg(argv[i]);
    if (arg == "--attach" || arg.starts_with("--attach=")) {
        flags.attachOptions.requested = true;
        const auto value = arg.size() > 8 ? arg.substr(9) : std::string_view{};
        if (!value.empty() && value != "auto") {
            const auto port = fo4ide::http::parsePort(value);
            if (!port || *port == 0) {
                std::cerr << "--attach requires auto or a port from 1 to 65535\n";
                return 6;
            }
            flags.attachOptions.port = *port;
        }
    }
    if (arg == "--token") {
        if (i + 1 >= argc || !fo4ide::app::isAccessToken(argv[i + 1])) {
            std::cerr << "--token requires a 32-character lowercase hex token\n";
            return 6;
        }
        flags.attachOptions.token = argv[++i];
    }
    return 0;
}

int parseValueFlag(int argc, char** argv, int& i, RuntimeFlags& flags) {
    const std::string_view arg(argv[i]);
    if (arg == "--filter") {
        std::string spec;
        if (!fo4ide::app::takeValue(argc, argv, i, spec)) {
            std::cerr << "--filter requires a filter spec\n";
            return 6;
        }
        fo4ide::app::appendFilterSpec(flags.startupFilter, spec);
    } else if (arg == "--mo2") {
        if (i + 1 >= argc || std::string_view(argv[i + 1]).starts_with("--") || std::string_view(argv[i + 1]).empty()) {
            std::cerr << "--mo2 requires a nonempty instance folder\n";
            return 6;
        }
        flags.mo2Instance = argv[++i];
    } else if (arg == "--port") {
        const auto port = i + 1 < argc ? fo4ide::http::parsePort(argv[i + 1]) : std::nullopt;
        if (!port) {
            std::cerr << "--port requires a whole number from 0 to 65535\n";
            return 6;
        }
        flags.requestedPort = *port;
        ++i;
    }
    return 0;
}

int parseRuntimeFlags(int argc, char** argv, RuntimeFlags& flags) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--health") flags.printHealth = true;
        if (arg == "--headless" || arg == "--serve") flags.runServer = true;
        if (arg == "--browser") { flags.runServer = true; flags.openBrowser = true; }
        if (arg == "--window") { flags.runServer = true; flags.openWindow = true; }
        if (arg == "--mcp") flags.runMcp = true;
        if (arg == "--vqsc" || arg == "--conflicts") flags.startConflictsView = true;
        if (arg == "--qsc" || arg == "--quickshowconflicts") fo4ide::app::appendFilterSpec(flags.startupFilter, "preset=conflicts");
        if (const int err = parseAttachOrTokenFlag(argc, argv, i, flags); err != 0) return err;
        if (const int err = parseValueFlag(argc, argv, i, flags); err != 0) return err;
    }
    if (!flags.startupFilter.empty()) {
        fo4ide::app::RecordFilterSpec spec;
        if (const auto bad = fo4ide::app::parseRecordFilterSpec(flags.startupFilter, spec); !bad.empty()) {
            std::cerr << bad << '\n';
            return 6;
        }
    }
    return 0;
}

void configurePluginStores(HostContext& ctx, const fo4ide::app::CliArgs& cliArgs, const std::filesystem::path& executable) {
    if (const auto falloutRoot = ctx.toolLocator.fallout4Root(); !falloutRoot.empty()) {
        ctx.plugins.setDataDirectory(falloutRoot / "Data");
    }
    if (!cliArgs.env.data.empty()) ctx.plugins.setDataDirectory(cliArgs.env.data);
    ctx.plugins.setAllowDirectSaves(cliArgs.env.allowDirectSaves);
    ctx.plugins.setPrevisOutputRoot(ctx.currentSettings.snapshot().previsOutputFolder);
    ctx.plugins.setModGroupsStore({
        [weak = std::weak_ptr(ctx.appInteropTarget)] {
            const auto target = weak.lock();
            const auto snapshot = target ? target->snapshot() : std::nullopt;
            return snapshot ? snapshot->instance.profile : std::string{};
        },
        [&settingsRef = ctx.currentSettings](const std::string& profile) {
            const auto settings = settingsRef.snapshot();
            if (!settings.extra.is_object() || !settings.extra.contains("modGroups")) return nlohmann::json::array();
            const auto& all = settings.extra.at("modGroups");
            return all.is_object() && all.contains(profile) ? all.at(profile) : nlohmann::json::array();
        },
        [&settingsRef = ctx.currentSettings, &storeRef = ctx.settingsStore](const std::string& profile, const nlohmann::json& groups) -> fo4ide::Result<void> {
            return settingsRef.update([&](fo4ide::settings::Settings& current) -> fo4ide::Result<void> {
                const auto previous = current;
                if (!current.extra.is_object()) current.extra = nlohmann::json::object();
                auto& all = current.extra["modGroups"];
                if (!all.is_object()) all = nlohmann::json::object();
                all[profile] = groups;
                auto stored = storeRef.save(current);
                if (!stored) current = previous;
                return stored;
            });
        },
    });
    ctx.appInteropTarget->setDataFolderResolver([&cliArgs, &settingsRef = ctx.currentSettings, executable]()
                                                    -> fo4ide::Result<nlohmann::json> {
        const auto saved = settingsRef.snapshot();
        auto env = cliArgs.env;
        if (!saved.dataFolder.empty()) env.data.clear();
        const auto order = fo4ide::app::resolveCliLoadOrder(env, saved, executable, {});
        if (!order.error.empty()) return std::unexpected(fo4ide::Error{"DataFolderUnavailable", order.error});
        auto pluginsJson = nlohmann::json::array();
        for (const auto& entry : order.entries) {
            pluginsJson.push_back({{"name", entry.name}, {"path", entry.path.string()},
                                   {"source", entry.source}, {"resolved", true}});
        }
        return nlohmann::json{{"dataFolder", order.dataDirectory.string()}, {"plugins", std::move(pluginsJson)}};
    });
}

bool registerCoreTargets(HostContext& ctx, const std::filesystem::path& configDir, const char* exeArgv0) {
    auto cellTarget = std::make_shared<fo4ide::app::CellTarget>(ctx.plugins, ctx.nifService, ctx.textureResolver);
    std::vector<std::pair<const char*, std::shared_ptr<fo4ide::rpc::Target>>> targets{
        {"app", std::make_shared<AppTarget>(ctx.plugins, ctx.archiveService)},
        {"appInterop", ctx.refreshingAppInteropTarget},
        {"settings", std::make_shared<RefreshingSettingsTarget>(ctx.settingsStore, ctx.currentSettings, ctx.platformServices, ctx.processRunner, ctx.textureResolver, ctx.plugins, exeArgv0)},
        {"nif", std::make_shared<fo4ide::app::NifTarget>(ctx.nifService, ctx.textureResolver, ctx.platformServices, ctx.plugins)},
        {"hkx", std::make_shared<fo4ide::app::HkxTarget>(ctx.hkxService)},
        {"papyrus", std::make_shared<fo4ide::app::PapyrusTarget>(ctx.processRunner, ctx.toolLocator, ctx.platformServices)},
        {"audio", std::make_shared<fo4ide::app::AudioTarget>(ctx.audioService, ctx.platformServices)},
        {"fomod", std::make_shared<fo4ide::app::FomodTarget>(ctx.platformServices)},
        {"material", std::make_shared<fo4ide::app::MaterialTarget>(ctx.materialService, ctx.platformServices, ctx.toolLocator)},
        {"patcherini", std::make_shared<fo4ide::app::PatcherIniTarget>(ctx.platformServices, [&plugins = ctx.plugins, &settingsRef = ctx.currentSettings] {
            if (auto dir = plugins.dataDirectory(); !dir.empty()) return dir;
            const auto settings = settingsRef.snapshot();
            if (!settings.dataFolder.empty()) return settings.dataFolder;
            return settings.fallout4Path.empty() ? std::filesystem::path{} : settings.fallout4Path / "Data";
        })},
        {"lod", std::make_shared<fo4ide::app::LodTarget>()},
        {"archive", std::make_shared<fo4ide::app::ArchiveTarget>(ctx.archiveService, ctx.platformServices)},
        {"assetPipeline", std::make_shared<fo4ide::app::AssetPipelineTarget>(ctx.archiveService, ctx.textureResolver, ctx.plugins)},
        {"backend", std::make_shared<fo4ide::app::PluginBackendTarget>(ctx.plugins, "backend")},
        {"masters", std::make_shared<fo4ide::app::PluginBackendTarget>(ctx.plugins, "masters")},
        {"records", std::make_shared<fo4ide::app::PluginBackendTarget>(ctx.plugins, "records")},
        {"plugin", std::make_shared<fo4ide::app::PluginBackendTarget>(ctx.plugins, "plugin")},
        {"cell", cellTarget},
        {"preview", std::make_shared<fo4ide::app::PreviewTarget>(*cellTarget, &ctx.textureResolver)},
        {"assets", std::make_shared<fo4ide::app::PluginBackendTarget>(ctx.plugins, "assets")},
        {"layout", std::make_shared<fo4ide::app::LayoutTarget>(ctx.plugins, fo4ide::app::nifGeometryProvider(ctx.nifService, ctx.textureResolver))},
        {"strings", std::make_shared<fo4ide::app::PluginBackendTarget>(ctx.plugins, "strings")},
        {"graph", std::make_shared<fo4ide::app::GraphTarget>(ctx.platformServices, ctx.toolLocator)},
        {"previs", std::make_shared<fo4ide::rpc::PrevisTarget>(ctx.plugins, ctx.currentSettings)},
        {"diagnostics", std::make_shared<fo4ide::app::DiagnosticsTarget>(ctx.plugins, ctx.textureResolver)},
        {"destructible", std::make_shared<fo4ide::app::DestructibleTarget>(ctx.plugins)},
        {"papyrusLog", std::make_shared<fo4ide::app::PapyrusLogTarget>(ctx.plugins)},
        {"swf", ctx.swfTarget},
        {"dataFiles", std::make_shared<fo4ide::app::DataFilesTarget>(ctx.dataAssetIndex, [&resolver = ctx.textureResolver] { return resolver.cacheDir(); })},
        {"save", std::make_shared<fo4ide::app::SaveTarget>(ctx.platformServices, [interop = ctx.appInteropTarget] {
            if (const auto snapshot = interop->snapshot()) return snapshot->loadOrder;
            return std::vector<std::string>{};
        })},
        {"script", std::make_shared<fo4ide::app::ScriptTarget>(ctx.plugins, &ctx.events, fo4ide::app::ScriptTargetConfig{
            std::filesystem::absolute(exeArgv0).parent_path() / "scripts", configDir / "scripts"})},
        {"assistant", std::make_shared<fo4ide::app::AssistantTarget>(ctx.currentSettings, fo4ide::app::platformAssistantHttpPost())},
        {"updater", std::make_shared<fo4ide::app::UpdateTarget>(ctx.updateService, &ctx.plugins)},
    };
    for (auto& [name, target] : targets) {
        if (!registerTarget(ctx.rpc, name, std::move(target), ctx.log)) return false;
    }
    const char* debugChecksFlag = std::getenv("FO4IDE_DEBUG_CHECKS");
    if (debugChecksFlag != nullptr && std::string_view(debugChecksFlag) == "1") {
        return registerTarget(ctx.rpc, "debugChecks",
                              std::make_shared<fo4ide::app::DebugChecksTarget>(fo4ide::app::defaultRdfScript(), ctx.processRunner),
                              ctx.log);
    }
    return true;
}

std::shared_ptr<fo4ide::app::DebugToolsTarget> makeDebugToolsTarget(HostContext& ctx, const std::filesystem::path& configDir, const char* exeArgv0) {
    fo4ide::app::DebugToolsEnv env;
    env.mcp = [&reg = ctx.mcpRegistry] { return nlohmann::json{{"toolCount", reg.definitions().size()}}; };
    env.logFile = configDir / "logs" / "FO4IDE.log";
    env.call = [&rpc = ctx.rpc](const std::string& target, const std::string& method,
                                const nlohmann::json& args) -> fo4ide::Result<nlohmann::json> {
        auto response = rpc.invoke(fo4ide::rpc::Request{target, method, args});
        if (!response.ok) return std::unexpected(fo4ide::Error{response.type, response.error});
        return std::move(response.value);
    };
    env.settings = [&s = ctx.currentSettings] { return nlohmann::json(s.snapshot()); };
    env.snapshot = [interop = ctx.appInteropTarget] { return interop->snapshot(); };
    env.gameRoot = [&loc = ctx.toolLocator] { return loc.fallout4Root(); };
    env.assets = [&res = ctx.textureResolver] { return res.assetResolver(); };
#ifdef FO4IDE_VERSION
    env.fo4ideVersion = FO4IDE_VERSION;
#endif
    env.exeDir = std::filesystem::absolute(exeArgv0).parent_path();
    return std::make_shared<fo4ide::app::DebugToolsTarget>(std::move(env));
}

int applyStartupLoadOrder(HostContext& ctx, const fo4ide::app::CliArgs& cliArgs, const RuntimeFlags& flags, bool attached, const char* exeArgv0) {
    if (!flags.mo2Instance.empty() && !attached) {
        if (flags.runMcp) {
            std::error_code ec;
            if (!std::filesystem::is_directory(flags.mo2Instance, ec)) {
                std::cerr << "MO2 load failed: instance folder not found: " << flags.mo2Instance << '\n';
                return 6;
            }
            ctx.mcpRegistry.setBeforeFirstCall([&rpc = ctx.rpc, mo2 = flags.mo2Instance]() -> std::optional<std::string> {
                const auto loaded = rpc.invoke({"appInterop", "OpenMo2Profile", nlohmann::json::array({mo2})});
                if (loaded.ok) return std::nullopt;
                std::cerr << "MO2 load failed: " << loaded.error << '\n';
                return "MO2 load failed: " + loaded.error;
            });
        } else {
            const auto loaded = ctx.rpc.invoke({"appInterop", "OpenMo2Profile", nlohmann::json::array({flags.mo2Instance})});
            if (!loaded.ok) {
                std::cerr << "MO2 load failed: " << loaded.error << '\n';
                return 6;
            }
        }
    }
    if (cliArgs.env.requested() && flags.mo2Instance.empty() && !attached) {
        const auto order = fo4ide::app::resolveCliLoadOrder(cliArgs.env, ctx.currentSettings.snapshot(), exeArgv0, std::string{});
        const auto failed = order.error.empty() ? fo4ide::app::loadCliLoadOrder(ctx.plugins, order) : order.error;
        if (!failed.empty()) {
            std::cerr << failed << '\n';
            return 6;
        }
    }
    return 0;
}

#if defined(FO4IDE_HAS_HTTP)
int runHttpServerHost(HostContext& ctx, const RuntimeFlags& flags, const std::filesystem::path& configDir, int argc, char** argv) {
    const auto webRoot = webRootFromArgs(argc, argv);
    if (webRoot.empty()) {
        std::cerr << "web/dist was not found. Build it with: cd web && npm ci && npm run build\n";
        return 2;
    }
    const auto token = newAccessToken();
    fo4ide::http::HttpServer server(ctx.rpc, ctx.events);
    auto started = server.start({.host = "127.0.0.1", .port = flags.requestedPort, .webRoot = webRoot, .token = token});
    if (!started) {
        std::cerr << "HTTP server failed: " << started.error().message << '\n';
        return 3;
    }
    const auto baseUrl = "http://127.0.0.1:" + std::to_string(*started) + "/#/main";
    const auto url = baseUrl + "?t=" + token + (flags.startConflictsView ? "&view=conflicts" : "") +
                      (flags.startupFilter.empty() ? "" : "&filter=" + fo4ide::app::percentEncode(flags.startupFilter));
    std::cout << "FO4IDE native server: " << url << '\n';
    ctx.log->info("HTTP server listening at {}", baseUrl);

    const auto endpointFile = fo4ide::app::guiEndpointPath(configDir);
    const fo4ide::app::GuiEndpoint endpoint{.pid = fo4ide::app::currentProcessId(), .port = *started, .token = token, .instance = flags.mo2Instance};
    if (auto written = fo4ide::app::writeGuiEndpoint(endpointFile, endpoint); !written) {
        ctx.log->warn("GUI endpoint file was not written: {}", written.error().message);
    }

    int exitCode = 0;
    if (flags.openWindow) {
        fo4ide::platform::NativeWindow window;
        auto windowResult = window.run({
            .title = "FO4IDE " + ctx.versionText,
            .url = url,
            .userDataDirectory = configDir / "WebView2",
            .width = 1440,
            .height = 900,
            .onPopoutChanged = [&events = ctx.events](std::string_view route, bool open) {
                nlohmann::json payload{{"Type", "PopoutWindow"}, {"Route", std::string(route)}, {"Open", open}};
                events.publish(fo4ide::events::Event{"PopoutWindow", std::move(payload)});
            },
            .pendingPluginNames = [&plugins = ctx.plugins, log = ctx.log]() -> std::optional<std::vector<std::string>> {
                auto names = plugins.tryPendingPluginNames();
                if (!names) log->warn("Close requested while the plugin backend was busy; asking without plugin names");
                return names;
            },
        });
        if (!windowResult) {
            ctx.log->error("Native window failed: {}", windowResult.error().message);
            std::cerr << "Native window failed: " << windowResult.error().message << '\n';
#ifdef _WIN32
            showWebView2Missing(windowResult.error().message);
#endif
            exitCode = 5;
        } else {
            exitCode = *windowResult;
        }
    } else {
        if (flags.openBrowser) {
            if (auto opened = ctx.platformServices.openExternal(url); !opened) {
                ctx.log->warn("Could not open browser: {}", opened.error().message);
            }
        }
        std::signal(SIGINT, requestStop);
        std::signal(SIGTERM, requestStop);
        while (!stopRequested.load()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    server.stop();
    fo4ide::app::removeGuiEndpoint(fo4ide::app::guiEndpointPath(configDir), fo4ide::app::currentProcessId());
    return exitCode;
}
#endif

bool setupAttachAndDefaultMode(HostContext& ctx, RuntimeFlags& flags, const std::filesystem::path& configDir,
                               fo4ide::rpc::Dispatcher& attachedRpc, fo4ide::mcp::Registry& attachedRegistry,
                               AttachOutcome& attach) {
#ifdef _WIN32
    crashDialogEnabled.store(!flags.runMcp && (flags.openWindow || (!flags.printHealth && !flags.runServer)));
#endif
    const bool attachMode = flags.runMcp && flags.attachOptions.requested;
    if (attachMode) {
        attach = attachMcpToGui(configDir, flags.attachOptions, attachedRpc);
        std::cerr << (attach.attached ? "fo4ide: MCP mode: attached to running GUI, " : "fo4ide: MCP mode: in-process, GUI attach unavailable: ")
                  << attach.message << '\n';
        if (attach.attached && !registerNativeMcpTools(attachedRegistry, attachedRpc, ctx.log, ctx.currentSettings,
                                                       autoRootResolver(ctx.toolLocator, ctx.appInteropTarget))) {
            return false;
        }
    }
    if (!flags.printHealth && !flags.runMcp && !flags.runServer) {
        flags.runServer = true;
#if defined(_WIN32)
        flags.openWindow = true;
#else
        flags.openBrowser = true;
#endif
    }
    return true;
}

int runSelectedMode(HostContext& ctx, const RuntimeFlags& flags, const std::filesystem::path& configDir,
                    fo4ide::mcp::Registry& activeMcpRegistry, int argc, char** argv) {
    if (flags.runMcp) {
        ctx.log->info("Starting native stdio MCP server");
        fo4ide::mcp::StdioServer server(activeMcpRegistry, ctx.versionText);
        server.run(std::cin, std::cout);
        return 0;
    }
    if (flags.printHealth) {
        const auto response = ctx.rpc.invoke({"app", "GetHealth", nlohmann::json::array()});
        std::cout << response.toJson().dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
    }
    if (!flags.runServer) return 0;
#if defined(FO4IDE_HAS_HTTP)
    return runHttpServerHost(ctx, flags, configDir, argc, argv);
#else
    std::cerr << "This build was configured with FO4IDE_BUILD_HTTP=OFF.\n";
    return 4;
#endif
}

}

int main(int argc, char** argv) {
    fo4ide::app::CliArgs cliArgs;
    if (const auto early = tryRunEarlyCommands(argc, argv, cliArgs)) return *early;

    const auto configDir = configDirectory();
    if (auto logInit = fo4ide::logging::initialize({.directory = configDir / "logs"}); !logInit) {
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
    if (auto loaded = settingsStore.load()) loadedSettings = std::move(*loaded);
    else log->warn("Settings load failed: {}", loaded.error().message);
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
    fo4ide::rpc::Dispatcher rpc;
    auto appInteropTarget = std::make_shared<fo4ide::app::AppInteropTarget>(settingsStore, currentSettings, platformServices, plugins);
    auto refreshingAppInteropTarget = std::make_shared<RefreshingAppInteropTarget>(appInteropTarget, currentSettings, textureResolver);
    auto dataAssetIndex = std::make_shared<fo4ide::assets::DataAssetIndex>(
        [&textureResolver] { return textureResolver.assetResolver(); },
        [&textureResolver] { return textureResolver.rootsEpoch(); });
    auto swfTarget = std::make_shared<fo4ide::app::SwfTarget>([&currentSettings] { return fo4ide::app::swfRootsFor(currentSettings.snapshot()); }, platformServices);
    swfTarget->setDataIndex(dataAssetIndex);

    fo4ide::app::UpdateService::Config updateConfig;
    updateConfig.exeDir = std::filesystem::absolute(argv[0]).parent_path();
#ifdef FO4IDE_VERSION
    updateConfig.fallbackVersion = FO4IDE_VERSION;
#endif
    updateConfig.fallbackRadicleAbi = std::to_string(radicle_abi_major()) + "." + std::to_string(radicle_abi_minor());
    const auto buildInfo = fo4ide::app::readBuildInfo(updateConfig.exeDir, updateConfig.fallbackVersion, updateConfig.fallbackRadicleAbi);
    const std::string versionText = buildInfo.version.empty() ? "unknown" : buildInfo.version;
    updateConfig.repositoryProvider = [&currentSettings] { return currentSettings.snapshot().updateRepository; };
    updateConfig.requestShutdown = [] { stopRequested.store(true); std::_Exit(0); };
    fo4ide::app::UpdateService updateService(std::move(updateConfig));
    fo4ide::mcp::Registry mcpRegistry;

    HostContext ctx{settingsStore, currentSettings, processRunner, platformServices, toolLocator, nifService, hkxService,
                    audioService, materialService, archiveService, textureResolver, events, plugins, rpc,
                    appInteropTarget, refreshingAppInteropTarget, dataAssetIndex, swfTarget, updateService,
                    mcpRegistry, log, versionText};
    configurePluginStores(ctx, cliArgs, std::filesystem::path(argv[0]));
    if (!registerCoreTargets(ctx, configDir, argv[0])) { fo4ide::logging::shutdown(); return 1; }

    hkxService.setImplicitReadFilter(fo4ide::app::readAllowedFilter(currentSettings, autoRootResolver(toolLocator, appInteropTarget)));
    auto debugToolsTarget = makeDebugToolsTarget(ctx, configDir, argv[0]);
    struct DebugToolsShutdown {
        std::shared_ptr<fo4ide::app::DebugToolsTarget> target;
        ~DebugToolsShutdown() { target->shutdown(); }
    } debugToolsShutdown{debugToolsTarget};
    if (!registerTarget(rpc, "debugTools", debugToolsTarget, log) ||
        !registerNativeMcpTools(mcpRegistry, rpc, log, currentSettings, autoRootResolver(toolLocator, appInteropTarget))) {
        fo4ide::logging::shutdown();
        return 1;
    }

    RuntimeFlags flags;
    if (const int err = parseRuntimeFlags(argc, argv, flags); err != 0) { fo4ide::logging::shutdown(); return err; }

    fo4ide::rpc::Dispatcher attachedRpc;
    fo4ide::mcp::Registry attachedRegistry;
    AttachOutcome attach;
    if (!setupAttachAndDefaultMode(ctx, flags, configDir, attachedRpc, attachedRegistry, attach)) {
        fo4ide::logging::shutdown();
        return 1;
    }
    if (const int err = applyStartupLoadOrder(ctx, cliArgs, flags, attach.attached, argv[0]); err != 0) {
        fo4ide::logging::shutdown();
        return err;
    }

    const int exitCode = runSelectedMode(ctx, flags, configDir, attach.attached ? attachedRegistry : mcpRegistry, argc, argv);
    events.shutdown();
    log->info("FO4IDE native host stopped");
    fo4ide::logging::shutdown();
    return exitCode;
}
