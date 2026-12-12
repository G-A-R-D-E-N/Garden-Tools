#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <fo4ide/core/Result.hpp>

namespace fo4ide::platform {

struct WindowOptions {
    std::string title{"FO4IDE"};
    std::string url;
    std::filesystem::path userDataDirectory;
    int width{1440};
    int height{900};
    std::function<void(std::string_view route, bool open)> onPopoutChanged;
    // Constraint: runs on the window's UI thread, so it must not block; nullopt means the unsaved state is unknown.
    std::function<std::optional<std::vector<std::string>>()> pendingPluginNames;
};

class NativeWindow {
public:
    static bool available() noexcept;
    Result<int> run(const WindowOptions& options);
};

}
