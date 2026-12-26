#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus {

struct LanguageServerOptions {
    std::string imports;
    std::vector<std::filesystem::path> baseImports;
};

// Invariant: one instance serves one client and must stay single threaded.
class LanguageServer {
public:
    explicit LanguageServer(LanguageServerOptions options = {});

    std::vector<std::string> handle(std::string_view message);

    std::optional<int> exitCode() const { return exitCode_; }

    static std::string uriToPath(std::string_view uri);
    static std::string pathToUri(std::string_view path);

private:
    struct Document {
        std::string text;
        std::string path;
        int version{0};
        std::string published{};
    };

    struct Session;

    LanguageServerOptions options_;
    std::map<std::string, Document> documents_;
    bool utf8Positions_{false};
    bool initialized_{false};
    bool shutdown_{false};
    std::optional<int> exitCode_;
};

}  // namespace fo4::papyrus
