#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>
#include <fo4ide/fomod/Model.hpp>

namespace fo4ide::fomod {

inline std::string lowerAscii(std::string text) {
    for (char& c : text) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    return text;
}

inline std::filesystem::path utf8Path(const std::string& text) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

inline std::string utf8Text(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

Result<ModuleConfig> parseModuleConfig(std::string_view utf8);
Result<Info> parseInfo(std::string_view utf8);

std::string writeModuleConfig(const ModuleConfig& config, Encoding encoding = Encoding::Utf8);
std::string writeInfo(const Info& info, Encoding encoding = Encoding::Utf8);

struct DecodedText {
    std::string utf8;
    Encoding encoding{Encoding::Utf8};
    std::string note;
};

Result<DecodedText> decodeBytes(std::string_view bytes);
std::string encodeBytes(std::string_view utf8, Encoding encoding);

std::optional<std::filesystem::path> resolveInFolder(const std::filesystem::path& root, std::string_view relative);
std::optional<std::string> unsafeRelativePath(std::string_view relative);

struct FomodFiles {
    std::filesystem::path folder;
    std::filesystem::path infoFile;
    std::filesystem::path moduleFile;
};

FomodFiles locateFomodFiles(const std::filesystem::path& modFolder);

struct ReadOutcome {
    FomodDocument document;
    std::vector<std::string> errors;
    std::vector<std::string> notes;
    FomodFiles files;
};

Result<ReadOutcome> readFomodFolder(const std::filesystem::path& modFolder);

struct WriteOutcome {
    std::vector<std::filesystem::path> written;
    std::vector<std::filesystem::path> backups;
    std::string infoXml;
    std::string moduleXml;
};

Result<WriteOutcome> writeFomodFolder(const std::filesystem::path& modFolder, const FomodDocument& document,
                                      bool dryRun);

std::vector<Finding> validateFomod(const FomodDocument& document, const std::filesystem::path& modFolder);

nlohmann::json toJson(const Dependency& value);
nlohmann::json toJson(const ModuleConfig& value);
nlohmann::json toJson(const Info& value);
nlohmann::json toJson(const Finding& value);
nlohmann::json toJson(const FomodDocument& value);

Result<FomodDocument> documentFromJson(const nlohmann::json& json);

}
