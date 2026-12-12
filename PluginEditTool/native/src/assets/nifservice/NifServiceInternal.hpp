#pragma once

#include <fo4ide/assets/NifService.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/io/sha256.hpp>
#include <fo4/nif/controller_keys.hpp>
#include <fo4/nif/nif_assembly.hpp>
#include <fo4ide/assets/NifRender.hpp>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fo4ide::assets::nif_service_detail {

inline std::vector<char> readFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::vector<char>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

inline fo4::nif::NifFile readNif(const std::filesystem::path& path) {
    const auto raw = readFile(path);
    return fo4::nif::read_nif(std::as_bytes(std::span(raw)));
}

inline Result<void> requireUnchangedSource(const std::filesystem::path& nifPath,
                                    std::span<const std::byte> source,
                                    std::string_view expectedSource) {
    if (expectedSource.empty() || fo4::io::sha256_hex(source) == expectedSource) return {};
    return std::unexpected(Error{"NifChanged", "Not saved: " + nifPath.string() +
        " changed on disk after it was loaded -- reload it before saving"});
}

inline fo4::io::StagedFile stageNif(const std::vector<std::byte>& bytes, const std::filesystem::path& target) {
    if (!target.parent_path().empty()) std::filesystem::create_directories(target.parent_path());
    auto staged = fo4::io::StagedFile::create(target);
    staged.write(bytes);
    staged.finish();
    staged.verify(bytes.size());
    return staged;
}

inline Error outputExists(const std::filesystem::path& target) {
    return outputExistsError(target);
}

inline Result<void> refuseExisting(const std::filesystem::path& target, bool overwrite) {
    std::error_code present;
    if (!overwrite && std::filesystem::exists(target, present)) return std::unexpected(outputExists(target));
    return {};
}

inline Result<void> publishNif(fo4::io::StagedFile&& staged, const std::filesystem::path& target, bool overwrite) {
    if (overwrite) {
        std::move(staged).commit();
        return {};
    }
    if (!std::move(staged).commit_if_absent()) return std::unexpected(outputExists(target));
    return {};
}

inline void backupReplacedNif(const std::filesystem::path& target) {
    std::error_code present;
    if (!std::filesystem::is_regular_file(target, present)) return;
    std::ifstream stream(target, std::ios::binary);
    if (!stream) throw std::runtime_error("could not read " + target.string() + " to back it up");
    const std::vector<char> raw((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    fo4::io::write_rotating_backup(target, std::as_bytes(std::span(raw)), 3);
}

inline Result<std::string> writeVerifiedNif(const std::vector<std::byte>& bytes, const std::filesystem::path& target,
                                     bool overwrite, const std::optional<std::filesystem::path>& baseline,
                                     std::string_view expectedSource = {}) {
    try {
        auto staged = stageNif(bytes, target);
        const auto fresh = renderNewVerifyFailures(staged.path(), baseline);
        if (!fresh.empty()) {
            std::string list;
            for (const auto& failure : fresh) list += (list.empty() ? "" : "; ") + failure;
            return std::unexpected(Error{"NifVerifyFailed", "Not written: the NIF would fail verification: " + list});
        }
        auto verify = renderVerify(staged.path());
        static std::mutex writeMutex;
        std::scoped_lock lock(writeMutex);
        if (baseline && !expectedSource.empty()) {
            const auto raw = readFile(*baseline);
            if (auto unchanged = requireUnchangedSource(*baseline, std::as_bytes(std::span(raw)), expectedSource); !unchanged) {
                return std::unexpected(unchanged.error());
            }
        }
        if (overwrite) backupReplacedNif(target);
        if (auto published = publishNif(std::move(staged), target, overwrite); !published) {
            return std::unexpected(published.error());
        }
        return verify;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"NifEditFailed", error.what()});
    }
}

inline std::vector<fo4::nif::Pose> readPoseLibrary(const std::filesystem::path& path) {
    const auto raw = readFile(path);
    return fo4::nif::read_pose_library(std::string_view(raw.data(), raw.size()));
}

inline std::size_t keyNumbers(std::uint32_t type, std::size_t components, bool quaternion) {
    if (type == fo4::nif::k_key_quadratic) return quaternion ? components : components * 3;
    if (type == fo4::nif::k_key_tbc) return components + 3;
    return components;
}

}
