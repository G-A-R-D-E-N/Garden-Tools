#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>
#include <fo4ide/process/ProcessRunner.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

namespace fo4ide::archive {

class IArchiveBackend {
public:
    virtual ~IArchiveBackend() = default;
    virtual bool available() const noexcept = 0;
    virtual Result<nlohmann::json> invoke(std::string_view operation,
                                          const nlohmann::json& arguments) = 0;
};

// Placeholder backend used when no real archive implementation is wired up.
// It is genuinely null: every operation reports ArchiveBackendUnavailable.
class NullArchiveBackend final : public IArchiveBackend {
public:
    NullArchiveBackend() = default;

    bool available() const noexcept override { return false; }
    Result<nlohmann::json> invoke(std::string_view operation,
                                  const nlohmann::json& arguments) override;
};

struct ModExportPlugin {
    std::string name;
    std::filesystem::path sourcePath;
};

struct ModExportAsset {
    std::filesystem::path sourcePath;
    std::string relativePath;
};

enum class PackCompression { perType, all, none };

struct PackOptions {
    bool shareData{false};
    std::uint64_t splitMb{0};
    PackCompression compression{PackCompression::perType};

    bool needsNative() const noexcept {
        return shareData || splitMb != 0 || compression == PackCompression::perType;
    }
};

struct ArchiveEdit {
    std::string relativePath;
    std::filesystem::path sourcePath;
    bool remove{false};
};

struct ModExportRequest {
    std::string modName;
    std::filesystem::path outputDir;
    std::string format{"ba2"};
    bool compress{true};
    bool shareData{true};
    std::uint64_t splitMb{0};
    std::optional<PackCompression> compressionMode;
    bool overwrite{false};
    bool forceGameDataOverride{false};
    std::vector<ModExportPlugin> plugins;
    std::vector<ModExportAsset> assets;
};

class ArchiveService {
public:
    ArchiveService(process::Runner& runner,
                   const tools::Locator& tools,
                   IArchiveBackend& backend);

    Result<nlohmann::json> list(const std::filesystem::path& archivePath,
                                std::string filter,
                                int limit,
                                std::string filterMode);
    Result<std::string> extractFile(const std::filesystem::path& archivePath,
                                    std::string innerPath,
                                    const std::filesystem::path& outputPath,
                                    bool overwrite = false,
                                    bool forceGameDataOverride = false);
    Result<std::string> extractSelected(const std::filesystem::path& archivePath,
                                        const std::vector<std::string>& innerPaths,
                                        const std::filesystem::path& outputDirectory,
                                        bool overwrite = false,
                                        bool protectNames = false,
                                        bool forceGameDataOverride = false);
    Result<std::string> extractAll(const std::filesystem::path& archivePath,
                                   const std::filesystem::path& outputDirectory,
                                   std::string filter,
                                   int limit,
                                   std::string filterMode,
                                   bool overwrite = false,
                                   bool protectNames = false,
                                   bool forceGameDataOverride = false);
    Result<nlohmann::json> previewEntry(const std::filesystem::path& archivePath,
                                        std::string innerPath);
    Result<nlohmann::json> rewriteVersion(const std::filesystem::path& archivePath,
                                          std::filesystem::path outputBa2,
                                          std::uint32_t version,
                                          bool overwrite = false,
                                          bool forceGameDataOverride = false) const;
    Result<nlohmann::json> compare(const std::filesystem::path& archiveA,
                                   const std::filesystem::path& archiveB);
    Result<nlohmann::json> scanTextures(const std::vector<std::filesystem::path>& roots,
                                        const std::filesystem::path& modFolder,
                                        const std::filesystem::path& pluginPath,
                                        int limit,
                                        int largeDimension);
    Result<std::string> pack(const std::vector<std::filesystem::path>& sources,
                             std::filesystem::path outputBa2,
                             std::string format,
                             const std::filesystem::path& rootDirectory,
                             bool compress,
                             bool forceGameDataOverride = false,
                             bool overwrite = false,
                             std::optional<PackOptions> options = std::nullopt) const;
    Result<nlohmann::json> archiveInfo(const std::filesystem::path& archivePath) const;
    Result<nlohmann::json> findIdentical(const std::filesystem::path& archivePath) const;
    Result<std::string> edit(const std::filesystem::path& archivePath,
                             const std::vector<ArchiveEdit>& edits,
                             std::filesystem::path outputBa2,
                             const PackOptions& options,
                             bool forceGameDataOverride = false,
                             bool overwrite = false) const;
    Result<nlohmann::json> exportMod(const ModExportRequest& request) const;
    Result<nlohmann::json> listFolderFiles(const std::filesystem::path& folderPath,
                                           const std::filesystem::path& rootDirectory = {}) const;

    bool readBackendAvailable() const noexcept;

    void setRunningProcessProbe(std::function<std::vector<std::string>()> probe);

private:
    process::Runner& runner_;
    const tools::Locator& tools_;
    IArchiveBackend& backend_;
    std::function<std::vector<std::string>()> runningProcesses_;
};

}
