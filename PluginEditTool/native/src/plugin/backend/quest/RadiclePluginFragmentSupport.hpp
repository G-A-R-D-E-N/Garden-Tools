#pragma once

#include <fo4/plugin_core/container.hpp>
#include <fo4/schema/vmad.hpp>
#include <fo4/core/signature.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <span>

namespace fo4ide::plugin::fragmentread {

inline std::optional<std::span<const std::byte>> vmad_extras(const fo4::Record& record) {
    const auto vmad = fo4::Signature::from_string("VMAD");
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != vmad) continue;
        const std::span<const std::byte> data(subrecord.data);
        fo4::VmadScripts scripts;
        try {
            scripts = fo4::read_vmad_scripts(data);
        } catch (const std::exception&) {
            return std::nullopt;
        }
        if (scripts.unsupported) return std::nullopt;
        if (scripts.trailing_bytes >= data.size()) return std::span<const std::byte>{};
        return data.subspan(data.size() - scripts.trailing_bytes);
    }
    return std::nullopt;
}

inline std::optional<fo4::InfoVmadExtras> read_info_fragments(const fo4::Record& record) {
    const auto extras = vmad_extras(record);
    if (!extras || extras->empty()) return std::nullopt;
    const auto vmad = fo4::Signature::from_string("VMAD");
    const fo4::Subrecord* vmad_subrecord = nullptr;
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature == vmad) {
            vmad_subrecord = &subrecord;
            break;
        }
    }
    if (vmad_subrecord == nullptr) return std::nullopt;
    fo4::VmadScripts scripts;
    try {
        scripts = fo4::read_vmad_scripts(std::span<const std::byte>(vmad_subrecord->data));
    } catch (const std::exception&) {
        return std::nullopt;
    }
    auto info = fo4::read_info_vmad_extras(*extras, scripts.object_format);
    if (info.unsupported) return std::nullopt;
    return info;
}

inline std::optional<fo4::SceneVmadExtras> read_scene_fragments(const fo4::Record& record) {
    const auto extras = vmad_extras(record);
    if (!extras || extras->empty()) return std::nullopt;
    const auto vmad = fo4::Signature::from_string("VMAD");
    const fo4::Subrecord* vmad_subrecord = nullptr;
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature == vmad) {
            vmad_subrecord = &subrecord;
            break;
        }
    }
    if (vmad_subrecord == nullptr) return std::nullopt;
    fo4::VmadScripts scripts;
    try {
        scripts = fo4::read_vmad_scripts(std::span<const std::byte>(vmad_subrecord->data));
    } catch (const std::exception&) {
        return std::nullopt;
    }
    auto scene = fo4::read_scene_vmad_extras(*extras, scripts.object_format);
    if (scene.unsupported) return std::nullopt;
    return scene;
}

inline std::optional<fo4::IndexedVmadExtras> read_indexed_fragments(
    const fo4::Record& record, fo4::IndexedVmadExtras (*reader)(std::span<const std::byte>, std::int16_t)) {
    const auto extras = vmad_extras(record);
    if (!extras || extras->empty()) return std::nullopt;
    const auto vmad = fo4::Signature::from_string("VMAD");
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != vmad) continue;
        fo4::VmadScripts scripts;
        try {
            scripts = fo4::read_vmad_scripts(std::span<const std::byte>(subrecord.data));
        } catch (const std::exception&) {
            return std::nullopt;
        }
        auto indexed = reader(*extras, scripts.object_format);
        if (indexed.unsupported) return std::nullopt;
        return indexed;
    }
    return std::nullopt;
}

inline std::optional<fo4::IndexedVmadExtras> read_term_fragments(const fo4::Record& record) {
    return read_indexed_fragments(record, &fo4::read_term_vmad_extras);
}

inline std::optional<fo4::IndexedVmadExtras> read_perk_fragments(const fo4::Record& record) {
    return read_indexed_fragments(record, &fo4::read_perk_vmad_extras);
}

inline std::optional<fo4::PackVmadExtras> read_pack_fragments(const fo4::Record& record) {
    const auto extras = vmad_extras(record);
    if (!extras || extras->empty()) return std::nullopt;
    const auto vmad = fo4::Signature::from_string("VMAD");
    for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != vmad) continue;
        fo4::VmadScripts scripts;
        try {
            scripts = fo4::read_vmad_scripts(std::span<const std::byte>(subrecord.data));
        } catch (const std::exception&) {
            return std::nullopt;
        }
        auto pack = fo4::read_pack_vmad_extras(*extras, scripts.object_format);
        if (pack.unsupported) return std::nullopt;
        return pack;
    }
    return std::nullopt;
}

}
