#include <fo4ide/assets/NifService.hpp>

#include <fo4/nif/nif_import.hpp>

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
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "NifServiceInternal.hpp"

namespace fo4ide::assets {

using namespace nif_service_detail;

namespace {

fo4::nif::ImportOptions toRadicleImport(const NifImportOptions& options) {
    fo4::nif::ImportOptions out;
    out.material = options.material;
    out.tex_diffuse = options.diffuseTexture;
    out.tex_normal = options.normalTexture;
    out.box_collision = options.collision == NifCollisionShape::box;
    out.hull_collision = options.collision == NifCollisionShape::hull;
    out.mesh_collision = options.collision == NifCollisionShape::mesh;
    out.from_blender = options.fromBlender;
    out.body_mass = static_cast<float>(options.massKg);
    return out;
}

Result<std::string> importInProcess(const std::filesystem::path& objPath, const std::filesystem::path& outputPath,
                                    const NifImportOptions& options, bool overwrite) {
    std::ifstream stream(objPath, std::ios::binary);
    if (!stream) return std::unexpected(Error{"FileNotFound", "Could not open OBJ: " + objPath.string()});
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const auto nifOptions = toRadicleImport(options);
    std::vector<std::byte> bytes;
    try {
        bytes = fo4::nif::import_obj(text, nifOptions);
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifImportFailed", ex.what()});
    }
    auto verify = writeVerifiedNif(bytes, outputPath, overwrite, std::nullopt);
    if (!verify) return std::unexpected(verify.error());
    return "RESULT: import OK (in-process)\nSaved: " + outputPath.string() + "\n" + *verify;
}

#ifdef _WIN32
std::filesystem::path openedPath(HANDLE handle) {
    std::vector<wchar_t> text(32768);
    const auto length = GetFinalPathNameByHandleW(handle, text.data(), static_cast<DWORD>(text.size()), FILE_NAME_NORMALIZED);
    if (length == 0 || length >= text.size()) throw std::runtime_error("cannot resolve the glTF buffer path");
    std::wstring_view view(text.data(), length);
    if (view.starts_with(L"\\\\?\\")) view.remove_prefix(4);
    return std::filesystem::path(view);
}

std::unique_ptr<void, BOOL (*)(HANDLE)> openForRead(const std::filesystem::path& path, DWORD flags) {
    const auto handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, flags, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("glTF buffer not found: " + path.string());
    return {handle, &CloseHandle};
}

std::vector<std::byte> readBufferInside(const std::filesystem::path& folder, const std::filesystem::path& target) {
    const auto base = openForRead(folder, FILE_FLAG_BACKUP_SEMANTICS);
    const auto file = openForRead(target, FILE_ATTRIBUTE_NORMAL);
    const auto inside = openedPath(file.get()).lexically_relative(openedPath(base.get()));
    if (inside.empty() || *inside.begin() == "..") {
        throw std::runtime_error("glTF buffer '" + target.string() + "' resolves outside the glTF folder");
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size) || size.QuadPart > std::numeric_limits<DWORD>::max()) {
        throw std::runtime_error("glTF buffer is too large: " + target.string());
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    DWORD read = 0;
    if (!ReadFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) || read != bytes.size()) {
        throw std::runtime_error("cannot read glTF buffer: " + target.string());
    }
    return bytes;
}
#else
struct FileDescriptor {
    int value;
    ~FileDescriptor() { if (value >= 0) ::close(value); }
};

std::vector<std::byte> readBufferInside(const std::filesystem::path& folder, const std::filesystem::path& target) {
    const FileDescriptor file{::open(target.c_str(), O_RDONLY)};
    if (file.value < 0) throw std::runtime_error("glTF buffer not found: " + target.string());
    struct stat opened{};
    if (::fstat(file.value, &opened) != 0) throw std::runtime_error("cannot read glTF buffer: " + target.string());
    std::error_code ec;
    const auto resolved = std::filesystem::canonical(target, ec);
    struct stat current{};
    if (ec || ::stat(resolved.c_str(), &current) != 0 || current.st_dev != opened.st_dev || current.st_ino != opened.st_ino) {
        throw std::runtime_error("glTF buffer changed while it was being read: " + target.string());
    }
    const auto inside = resolved.lexically_relative(std::filesystem::canonical(folder));
    if (inside.empty() || *inside.begin() == "..") {
        throw std::runtime_error("glTF buffer '" + target.string() + "' resolves outside the glTF folder");
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(opened.st_size));
    std::size_t done = 0;
    while (done < bytes.size()) {
        const auto got = ::read(file.value, bytes.data() + done, bytes.size() - done);
        if (got <= 0) throw std::runtime_error("cannot read glTF buffer: " + target.string());
        done += static_cast<std::size_t>(got);
    }
    return bytes;
}
#endif

bool namesSameFile(const std::filesystem::path& left, const std::filesystem::path& right) {
    std::error_code ec;
    if (std::filesystem::exists(left, ec) && std::filesystem::exists(right, ec) &&
        std::filesystem::equivalent(left, right, ec)) {
        return true;
    }
    const auto canonicalLeft = std::filesystem::weakly_canonical(left, ec);
    if (ec) return false;
    const auto canonicalRight = std::filesystem::weakly_canonical(right, ec);
    return !ec && canonicalLeft == canonicalRight;
}

fo4::nif::GltfUriLoader bufferLoader(const std::filesystem::path& folder, const std::filesystem::path& outputPath) {
    return [folder, outputPath](std::string_view uri) {
        const std::filesystem::path relative{std::string(uri)};
        if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) {
            throw std::runtime_error("glTF buffer '" + std::string(uri) + "' is not a relative path");
        }
        for (const auto& part : relative) {
            if (part == "..") throw std::runtime_error("glTF buffer '" + std::string(uri) + "' climbs out of its folder with '..'");
        }
        const auto base = std::filesystem::weakly_canonical(folder);
        const auto target = std::filesystem::weakly_canonical(folder / relative);
        const auto inside = target.lexically_relative(base);
        if (inside.empty() || *inside.begin() == "..") {
            throw std::runtime_error("glTF buffer '" + std::string(uri) + "' resolves outside the glTF folder");
        }
        if (!std::filesystem::is_regular_file(target)) {
            throw std::runtime_error("glTF buffer not found: " + target.string());
        }
        if (namesSameFile(target, outputPath)) {
            throw std::runtime_error("output NIF '" + outputPath.string() + "' is the glTF buffer '" + target.string() + "'");
        }
        return readBufferInside(folder, target);
    };
}

Result<std::string> importGltfInProcess(const std::filesystem::path& gltfPath, const std::filesystem::path& outputPath,
                                        const NifImportOptions& options, bool overwrite) {
    if (namesSameFile(outputPath, gltfPath)) {
        return std::unexpected(Error{"InvalidPath", "Output NIF path is the glTF source: " + outputPath.string()});
    }
    if (!options.skeleton.empty() && namesSameFile(outputPath, options.skeleton)) {
        return std::unexpected(Error{"InvalidPath", "Output NIF path is the skeleton NIF: " + outputPath.string()});
    }
    const auto raw = readFile(gltfPath);
    auto nifOptions = toRadicleImport(options);
    if (!options.skeleton.empty()) {
        const auto skeleton = readFile(options.skeleton);
        const auto bytes = std::as_bytes(std::span(skeleton));
        nifOptions.skeleton.assign(bytes.begin(), bytes.end());
    }
    std::vector<std::byte> bytes;
    try {
        bytes = fo4::nif::import_gltf(std::as_bytes(std::span(raw)), nifOptions, bufferLoader(gltfPath.parent_path(), outputPath));
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifImportFailed", ex.what()});
    }
    auto verify = writeVerifiedNif(bytes, outputPath, overwrite, std::nullopt);
    if (!verify) return std::unexpected(verify.error());
    return "RESULT: import glTF OK (in-process)\nSaved: " + outputPath.string() + "\n" + *verify;
}

}

Result<std::string> NifService::importObj(const std::filesystem::path& objPath,
                                          const std::filesystem::path& outputPath,
                                          const NifImportOptions& options,
                                          bool overwrite) const {
    if (auto valid = requireFile(objPath, "OBJ"); !valid) return std::unexpected(valid.error());
    if (outputPath.empty()) return std::unexpected(Error{"InvalidPath", "Output NIF path is empty"});
    if (auto absent = refuseExisting(outputPath, overwrite); !absent) return std::unexpected(absent.error());
    return importInProcess(objPath, outputPath, options, overwrite);
}

Result<std::string> NifService::importGltf(const std::filesystem::path& gltfPath,
                                           const std::filesystem::path& outputPath,
                                           const NifImportOptions& options,
                                           bool overwrite) const {
    if (auto valid = requireFile(gltfPath, "glTF"); !valid) return std::unexpected(valid.error());
    if (!options.skeleton.empty()) {
        if (auto valid = requireFile(options.skeleton, "skeleton NIF"); !valid) return std::unexpected(valid.error());
    }
    if (outputPath.empty()) return std::unexpected(Error{"InvalidPath", "Output NIF path is empty"});
    if (auto absent = refuseExisting(outputPath, overwrite); !absent) return std::unexpected(absent.error());
    return importGltfInProcess(gltfPath, outputPath, options, overwrite);
}

}
