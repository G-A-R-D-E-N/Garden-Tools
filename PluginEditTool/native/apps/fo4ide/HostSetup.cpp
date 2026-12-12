#include "HostSetup.hpp"

#include <chrono>
#include <cstdlib>
#include <optional>
#include <random>
#include <utility>

#include <fo4ide/platform/NativeWindow.hpp>

std::filesystem::path configDirectory() {
#if defined(_WIN32)
    if (const char* appData = std::getenv("APPDATA"); appData && *appData) {
        return std::filesystem::path(appData) / "FO4RecordEditor";
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "FO4RecordEditor";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".config" / "FO4RecordEditor";
    }
#endif
    return std::filesystem::current_path() / ".fo4ide";
}

std::filesystem::path webRootFromArgs(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--web-root") return argv[i + 1];
    }

    const auto besideExe = std::filesystem::absolute(argv[0]).parent_path() / "web" / "dist";
    if (std::filesystem::is_directory(besideExe)) return besideExe;

    const std::filesystem::path sourceRoot(FO4IDE_SOURCE_WEB_ROOT);
    if (std::filesystem::is_directory(sourceRoot)) return sourceRoot;
    return {};
}

std::vector<std::filesystem::path> textureRootsForSettings(
    const fo4ide::settings::Settings& settings) {
    if (!settings.mo2InstancePath.empty()) {
        auto profile = fo4ide::mo2::readProfile(
            settings.mo2InstancePath, {}, settings.dataFolder);
        if (profile) {
            return std::vector<std::filesystem::path>(
                profile->assetRootsLowToHigh.rbegin(),
                profile->assetRootsLowToHigh.rend());
        }
    }

    std::vector<std::filesystem::path> roots;
    if (!settings.dataFolder.empty()) roots.push_back(settings.dataFolder);
    return roots;
}

fo4ide::app::AutoRootResolver autoRootResolver(const fo4ide::tools::Locator& locator,
                                               std::shared_ptr<fo4ide::app::AppInteropTarget> mo2) {
    struct InstallCache {
        std::filesystem::path found;
        std::optional<std::chrono::steady_clock::time_point> missedAt;
    };
    return [&locator, mo2, cache = std::make_shared<InstallCache>()] {
        if (cache->found.empty()) {
            const auto now = std::chrono::steady_clock::now();
            if (!cache->missedAt || now - *cache->missedAt >= std::chrono::minutes(1)) {
                cache->found = locator.fallout4Root();
                if (cache->found.empty()) cache->missedAt = now;
            }
        }
        std::vector<std::filesystem::path> roots{cache->found};
        if (const auto snapshot = mo2->snapshot()) {
            roots.push_back(snapshot->instance.modsFolder);
            roots.push_back(snapshot->instance.overwriteFolder);
        }
        return roots;
    };
}

AppTarget::AppTarget(fo4ide::plugin::IPluginBackend& plugins,
                     fo4ide::archive::ArchiveService& archives)
    : plugins_(plugins), archives_(archives) {}

fo4ide::Result<nlohmann::json> AppTarget::invoke(std::string_view method,
                                                 const nlohmann::json& args) {
    if (method == "GetHealth") {
        attaches_.note(args);
        const auto capabilities = plugins_.capabilities();
        auto health = nlohmann::json{
            {"ok", true},
            {"native", true},
            {"pluginBackend", capabilities.available},
            {"pluginRead", capabilities.readPlugins},
            {"pluginWrite", capabilities.writePlugins},
            {"archiveReadBackend", archives_.readBackendAvailable()},
            {"materialCodec", true},
            {"audioTools", true},
            {"embeddedWindow", fo4ide::platform::NativeWindow::available()}
        };
        health.update(attaches_.fields());
        return health;
    }
    return std::unexpected(fo4ide::Error{"UnknownMethod", "Unknown app RPC method"});
}

RefreshingSettingsTarget::RefreshingSettingsTarget(fo4ide::settings::Store& store,
                                                   fo4ide::settings::SharedSettings& settings,
                                                   fo4ide::platform::Services& platform,
                                                   fo4ide::process::Runner& runner,
                                                   fo4ide::assets::TextureResolver& textures,
                                                   fo4ide::plugin::RadiclePluginBackend& plugins,
                                                   std::filesystem::path executablePath)
    : inner_(store, settings, platform, runner, std::move(executablePath)),
      settings_(settings),
      textures_(textures),
      plugins_(plugins) {}

fo4ide::Result<nlohmann::json> RefreshingSettingsTarget::invoke(std::string_view method,
                                                                const nlohmann::json& args) {
    auto result = inner_.invoke(method, args);
    if (method == "SaveSettings" && result && result->is_string() &&
        result->get<std::string>() == "Settings saved.") {
        const auto current = settings_.snapshot();
        textures_.setSessionRoots(textureRootsForSettings(current));
        plugins_.setPrevisOutputRoot(current.previsOutputFolder);
    }
    return result;
}

RefreshingAppInteropTarget::RefreshingAppInteropTarget(std::shared_ptr<fo4ide::app::AppInteropTarget> inner,
                                                       fo4ide::settings::SharedSettings& settings,
                                                       fo4ide::assets::TextureResolver& textures)
    : inner_(std::move(inner)), settings_(settings), textures_(textures) {}

fo4ide::Result<nlohmann::json> RefreshingAppInteropTarget::invoke(std::string_view method,
                                                                  const nlohmann::json& args) {
    auto result = inner_->invoke(method, args);
    const bool profileChanged = method == "LoadDataFolder" ||
                                method == "OpenMo2Profile" ||
                                method == "LoadEnvironment" ||
                                method == "ReloadMo2Profile";
    if (profileChanged && result) {
        textures_.setSessionRoots(textureRootsForSettings(settings_.snapshot()));
    }
    return result;
}

bool registerTarget(fo4ide::rpc::Dispatcher& rpc,
                    std::string name,
                    std::shared_ptr<fo4ide::rpc::Target> target,
                    const std::shared_ptr<spdlog::logger>& log) {
    auto registered = rpc.registerTarget(std::move(name), std::move(target));
    if (registered) return true;
    log->error("RPC setup failed: {}", registered.error().message);
    return false;
}

#if defined(FO4IDE_HAS_HTTP)
std::string newAccessToken() {
    static constexpr std::string_view digits = "0123456789abcdef";
    std::random_device device;
    std::string token;
    token.reserve(32);
    for (int i = 0; i < 16; ++i) {
        const auto byte = static_cast<unsigned char>(device() & 0xFF);
        token.push_back(digits[byte >> 4]);
        token.push_back(digits[byte & 0x0F]);
    }
    return token;
}
#endif
