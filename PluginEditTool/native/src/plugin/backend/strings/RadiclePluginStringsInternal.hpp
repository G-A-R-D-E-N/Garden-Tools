#pragma once

#include "../../common/RadiclePluginSupport.hpp"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/localization/strings.hpp>

namespace fo4ide::plugin::stringsinternal {

struct ExistingFile {
    bool exists{false};
    std::vector<std::byte> bytes;
};

inline Result<ExistingFile> readExistingFile(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory ||
        (!ec && !std::filesystem::exists(status))) {
        return ExistingFile{};
    }
    if (ec || std::filesystem::is_symlink(status) || !std::filesystem::is_regular_file(status)) {
        return std::unexpected(Error{
            "StringTableDestinationUnsafe",
            "string table destination must be an existing regular non-symlink file: " + path.string()
        });
    }
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) {
        return std::unexpected(Error{"StringTableUnavailable", "could not open string table: " + path.string()});
    }
    const auto end = stream.tellg();
    if (end < 0) {
        return std::unexpected(Error{"StringTableUnavailable", "could not determine string table size: " + path.string()});
    }
    ExistingFile result;
    result.exists = true;
    result.bytes.resize(static_cast<std::size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!result.bytes.empty()) {
        stream.read(reinterpret_cast<char*>(result.bytes.data()),
                    static_cast<std::streamsize>(result.bytes.size()));
        if (!stream) {
            return std::unexpected(Error{"StringTableUnavailable", "could not read string table: " + path.string()});
        }
    }
    return result;
}

inline fo4::localization::StringTableKind tableKind(fo4::env::StringSource source) {
    switch (source) {
        case fo4::env::StringSource::dl:
            return fo4::localization::StringTableKind::dlstrings;
        case fo4::env::StringSource::il:
            return fo4::localization::StringTableKind::ilstrings;
        case fo4::env::StringSource::normal:
            break;
    }
    return fo4::localization::StringTableKind::strings;
}

inline fo4::localization::LocalizedStringTable effectiveTable(
    const std::vector<fo4::env::PluginStringTable>& tables,
    fo4::env::StringSource source) {
    for (const auto& found : tables) {
        if (found.source == source) return found.table;
    }
    return fo4::localization::LocalizedStringTable{tableKind(source), {}};
}

inline Result<std::string> encodeStringText(std::string_view language, std::string_view text) {
    auto encoded = fo4::localization::encode_string_text(language, text);
    if (!encoded) {
        return std::unexpected(Error{
            "StringNotEncodable",
            "String text has a NUL byte or is not valid UTF-8"
        });
    }
    return std::move(*encoded);
}

inline Error pendingLocalizationError() {
    return Error{
        "StringEditBlockedByPendingLocalization",
        "Save or discard the pending localized quest edit before editing or saving its string tables"
    };
}

}
