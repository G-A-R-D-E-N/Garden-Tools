#pragma once

#include <fo4/archive/ba2_open.hpp>

#include <cstddef>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fo4ide::archive::detail {

inline const fo4::archive::Ba2GeneralEntry* findEntry(const fo4::archive::Ba2GeneralArchive& archive,
                                               std::string_view path) {
    return fo4::archive::find_ba2_general_entry(archive, path);
}

inline const fo4::archive::Ba2TextureEntry* findEntry(const fo4::archive::Ba2TextureArchive& archive,
                                               std::string_view path) {
    return fo4::archive::find_ba2_texture_entry(archive, path);
}

template <typename Entry>
std::vector<std::byte> extractEntry(const Entry& entry) {
    if constexpr (std::is_same_v<Entry, fo4::archive::Ba2GeneralEntry>) {
        return fo4::archive::extract_ba2_general_entry(entry);
    } else {
        return fo4::archive::extract_ba2_texture_entry(entry);
    }
}


}
