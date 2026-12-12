#include "RadiclePluginQuestInternal.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <fo4/localization/strings.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin::questinternal {

std::vector<std::byte> readLocalizedFileBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) throw std::runtime_error("could not open localized string file");
    const auto end = stream.tellg();
    if (end < 0) throw std::runtime_error("could not determine localized string file size");
    std::vector<std::byte> bytes(static_cast<std::size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        if (!stream) throw std::runtime_error("could not read localized string file");
    }
    return bytes;
}

std::optional<Error> encodeLocalizedText(std::string_view language,
                                          std::string_view text,
                                          std::vector<std::byte>& bytes) {
    bytes.clear();
    if (!fo4::text::is_valid_utf8(text)) {
        return Error{
            "LocalizedLogEncodingUnsupported",
            "localized CNAM text is not valid UTF-8"
        };
    }
    const auto stored = language == "en" ? *fo4::text::utf8_to_record_text(text) : std::string(text);
    bytes.reserve(stored.size());
    for (const char ch : stored) bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    return std::nullopt;
}

std::optional<Error> loadLocalizedQuestTables(const nlohmann::json& arguments,
                                              const std::filesystem::path& pluginPath,
                                              const std::filesystem::path& directory,
                                              LocalizedQuestTables& result,
                                              bool allowAbsent) {
    if (!arguments.is_array() || arguments.size() <= 3 || !arguments[3].is_object()) {
        return Error{
            "LocalizedLogTextUnsupported",
            "localized QUST CNAM authoring requires language and stringsDirectory"
        };
    }
    const auto& context = arguments[3];
    if (!context.contains("language") || !context["language"].is_string() ||
        !context.contains("stringsDirectory") || !context["stringsDirectory"].is_string()) {
        return Error{
            "InvalidLocalizedQuestContext",
            "localized QUST context requires string language and stringsDirectory"
        };
    }
    const auto language = fo4::text::fold(context["language"].get<std::string>());
    static constexpr std::array<std::string_view, 11> supportedLanguages{
        "en", "de", "it", "es", "esmx", "fr", "pl", "ptbr", "cn", "ru", "ja"};
    if (std::find(supportedLanguages.begin(), supportedLanguages.end(), language) ==
            supportedLanguages.end()) {
        return Error{
            "InvalidLocalizedQuestContext",
            "localized QUST context has an unsupported language token: " + language
        };
    }
    result.language = language;

    const auto stem = fo4::io::utf8(pluginPath.stem()) + "_" + language;
    const auto load = [&](fo4::localization::StringTableKind kind,
                          std::string_view extension,
                          fo4::localization::LocalizedStringTable& table)
        -> std::optional<Error> {
        const auto path = directory / fo4::io::from_utf8(stem + std::string(extension));
        if (kind == fo4::localization::StringTableKind::strings) result.stringsPath = path;
        else if (kind == fo4::localization::StringTableKind::dlstrings) result.dlstringsPath = path;
        else result.ilstringsPath = path;
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(path, ec);
        if (allowAbsent && (ec == std::errc::no_such_file_or_directory ||
                            (!ec && status.type() == std::filesystem::file_type::not_found))) {
            table = {kind, {}};
            return std::nullopt;
        }
        if (ec || std::filesystem::is_symlink(status) ||
            !std::filesystem::is_regular_file(status)) {
            return Error{
                "LocalizedLogTableUnavailable",
                "localized sibling table is unavailable: " + path.string()
            };
        }
        try {
            const auto originalBytes = readLocalizedFileBytes(path);
            table = fo4::localization::read_string_table(originalBytes, kind);
#ifdef FO4IDE_TEST_HOOKS
            if (kind == fo4::localization::StringTableKind::ilstrings &&
                localizedQuestAfterTableParseHook != nullptr) {
                localizedQuestAfterTableParseHook();
            }
#endif
            if (kind == fo4::localization::StringTableKind::strings) {
                result.stringsExist = true;
                result.originalStringsBytes = originalBytes;
            } else if (kind == fo4::localization::StringTableKind::dlstrings) {
                result.dlstringsExist = true;
                result.originalDlstringsBytes = originalBytes;
            } else {
                result.ilstringsExist = true;
                result.originalIlstringsBytes = originalBytes;
            }
        } catch (const std::exception& error) {
            return Error{
                "LocalizedLogTableInvalid",
                "could not read or snapshot localized sibling table " + path.string() + ": " +
                    error.what()
            };
        }
        return std::nullopt;
    };

    if (const auto error = load(fo4::localization::StringTableKind::strings,
                               ".STRINGS", result.strings)) {
        return error;
    }
    if (const auto error = load(fo4::localization::StringTableKind::dlstrings,
                               ".DLSTRINGS", result.dlstrings)) {
        return error;
    }
    if (const auto error = load(fo4::localization::StringTableKind::ilstrings,
                               ".ILSTRINGS", result.ilstrings)) {
        return error;
    }

    std::uint32_t maximum = 0;
    for (const auto* table : {&result.strings, &result.dlstrings, &result.ilstrings}) {
        for (const auto& entry : table->entries) maximum = std::max(maximum, entry.id);
    }
    if (maximum == std::numeric_limits<std::uint32_t>::max()) {
        return Error{
            "LocalizedLogTableFull",
            "localized string-table ID space is exhausted"
        };
    }
    result.nextId = maximum + 1;
    return std::nullopt;
}

}
