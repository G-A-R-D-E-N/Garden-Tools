#include <fo4/papyrus/source_search.hpp>

#include <fo4/papyrus/file_walk.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/text/encoding.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string_view>
#include <system_error>

namespace fo4::papyrus {

namespace {

constexpr std::uintmax_t k_max_source_bytes = 4u * 1024u * 1024u;
constexpr std::size_t k_cancel_line_interval = 256;
constexpr std::size_t k_max_line_chars = 240;

char fold(char ch) noexcept {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool contains(std::string_view line, std::string_view needle) {
    return std::search(line.begin(), line.end(), needle.begin(), needle.end(),
                       [](char a, char b) { return fold(a) == fold(b); }) != line.end();
}

std::string trimmed(std::string_view line) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    const auto last = line.find_last_not_of(" \t\r");
    auto text = std::string(line.substr(first, last - first + 1));
    if (text.size() > k_max_line_chars) {
        std::size_t cut = k_max_line_chars;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0u) == 0x80u) --cut;
        text.resize(cut);
    }
    return text;
}

std::string relative_key(const std::filesystem::path& root, const std::filesystem::path& file) {
    std::error_code error;
    auto relative = std::filesystem::relative(file, root, error);
    auto key = (error ? file : relative).generic_string();
    std::transform(key.begin(), key.end(), key.begin(), [](char ch) { return fold(ch); });
    return key;
}

}

SourceSearchResult search_papyrus_sources(std::span<const std::filesystem::path> roots,
                                          const std::string& text,
                                          std::size_t limit,
                                          const std::function<bool()>& cancelled) {
    if (text.empty()) throw std::invalid_argument("source search needs text to look for");
    if (limit == 0) throw std::invalid_argument("source search limit must be positive");

    SourceSearchResult result;
    std::set<std::string> seen;
    for (const auto& root : roots) {
        for (const auto& file : enumeratePapyrusFiles(root)) {
            if (cancelled && cancelled()) {
                result.cancelled = true;
                return result;
            }
            if (!seen.insert(relative_key(root, file)).second) continue;
            std::error_code sizeError;
            const auto size = std::filesystem::file_size(file, sizeError);
            if (sizeError || size > k_max_source_bytes) continue;
            std::ifstream in(file, std::ios::binary);
            if (!in) continue;
            ++result.files_scanned;

            std::string line;
            std::size_t number = 0;
            while (std::getline(in, line)) {
                ++number;
                if (number % k_cancel_line_interval == 0 && cancelled && cancelled()) {
                    result.cancelled = true;
                    return result;
                }
                if (!contains(line, text)) continue;
                if (result.hits.size() == limit) {
                    result.truncated = true;
                    return result;
                }
                auto shown = trimmed(line);
                if (!fo4::text::is_valid_utf8(shown)) shown = fo4::text::windows1252_to_utf8(shown);
                result.hits.push_back({file, fo4::io::utf8(file.stem()), number, std::move(shown)});
            }
        }
    }
    return result;
}

}
