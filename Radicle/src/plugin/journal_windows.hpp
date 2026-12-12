#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winternl.h>
#include <fo4/plugin/journal.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::journal {

enum class WindowsJournalFileInformationClass : int { ExtendedAttributes = 7, Rename = 10 };

constexpr NTSTATUS kWindowsDeletePendingStatus = static_cast<NTSTATUS>(0xC0000056L);

extern "C" NTSYSAPI NTSTATUS NTAPI NtQueryInformationFile(
    HANDLE file, PIO_STATUS_BLOCK status, PVOID information, ULONG length, WindowsJournalFileInformationClass infoClass);

extern "C" NTSYSAPI NTSTATUS NTAPI NtSetInformationFile(
    HANDLE file, PIO_STATUS_BLOCK status, PVOID information, ULONG length, WindowsJournalFileInformationClass infoClass);

struct WindowsJournalRenameInfo {
    BOOLEAN ReplaceIfExists;
    HANDLE RootDirectory;
    ULONG FileNameLength;
    WCHAR FileName[1];
};

class JournalDestination;
struct WindowsJournalReplacementArtifacts;
struct WindowsJournalReplacementRequest;
struct WindowsJournalReplacementExpectation;
enum class WindowsJournalReplacementState;
void validateWindowsJournalFileName(std::string_view name);

struct WindowsJournalFileIdentity {
    std::uint64_t volume{};
    std::array<std::byte, 16> file{};
    bool operator==(const WindowsJournalFileIdentity&) const = default;
};

struct WindowsJournalFileMetadata {
    std::string security{};
    std::uint32_t attributes{};
    std::int64_t creationTime{};
    bool operator==(const WindowsJournalFileMetadata&) const = default;
};

struct WindowsJournalFileSnapshot {
    WindowsJournalFileIdentity identity{};
    std::vector<std::byte> bytes{};
    std::optional<WindowsJournalFileMetadata> metadata{};
};

#ifdef FO4_TEST_HOOKS
enum class WindowsJournalReplacementStep { validated, originalBackedUp, stagedPublished };
using WindowsJournalReplacementHook = void (*)(WindowsJournalReplacementStep);
void setWindowsJournalReplacementHook(WindowsJournalReplacementHook hook);
#endif

class WindowsJournalDirectory {
public:
    explicit WindowsJournalDirectory(void* directory);
    ~WindowsJournalDirectory();
    WindowsJournalDirectory(const WindowsJournalDirectory&) = delete;
    WindowsJournalDirectory& operator=(const WindowsJournalDirectory&) = delete;
    void writeFile(std::string_view name, std::span<const std::byte> bytes) const;
    std::vector<std::byte> readFile(std::string_view name, std::size_t maxBytes) const;
    WindowsJournalFileSnapshot snapshotFile(std::string_view name, std::size_t maxBytes) const;
    std::optional<WindowsJournalFileSnapshot> trySnapshotFile(std::string_view name, std::size_t maxBytes) const;
    WindowsJournalFileIdentity directoryIdentity() const;
    std::vector<std::string> listFiles(std::size_t maxEntries = 256) const;
    std::shared_ptr<void> lockFile(std::string_view name) const;
    void publishFile(std::string_view staged, std::string_view published) const;
    void publishSnapshot(std::string_view staged, const WindowsJournalFileSnapshot& expected, std::string_view published) const;
    void removeFile(std::string_view name) const;
    void replaceFileRecoverably(std::string_view destination, const WindowsJournalFileSnapshot& original,
                                std::string_view staged, const WindowsJournalFileSnapshot& replacement,
                                std::string_view backup) const;
    void persistReplacementIntent(const WindowsJournalReplacementRequest& request,
                                  const WindowsJournalFileSnapshot& original, const WindowsJournalFileSnapshot& replacement) const;
    void persistReplacementIntent(const WindowsJournalReplacementRequest& request, std::nullopt_t,
                                  const WindowsJournalFileSnapshot& replacement) const;
    WindowsJournalReplacementState inspectReplacement(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementExpectation& expected) const;
    void persistReplacementIntent(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementExpectation& expected, const JournalDestination& destination) const;
    WindowsJournalReplacementState inspectReplacement(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementExpectation& expected, const JournalDestination& destination) const;
    void resumeReplacement(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementExpectation& expected, JournalDestination& destination) const;
    void resumeReplacement(const WindowsJournalReplacementRequest& request) const;
    void resumeReplacement(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementExpectation& expected) const;

private:
    friend class WindowsJournalSessionState;
    void removeSnapshot(std::string_view name, const WindowsJournalFileSnapshot& expected) const;
    WindowsJournalReplacementState processReplacement(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementExpectation* expected, bool apply,
        const WindowsJournalReplacementArtifacts* artifacts = nullptr) const;
    std::shared_ptr<void> lockReplacement() const;
    void* directory_{};
};

inline constexpr std::uint64_t kWindowsReplacementMaxFileBytes = 512ull * 1024 * 1024;

struct WindowsJournalReplacementRequest {
    std::string transaction{};
    std::uint32_t entry{};
    std::string destination{};
    std::string staged{};
    std::string backup{};
};

struct WindowsJournalReplacementExpectation {
    WindowsJournalFileIdentity directory{};
    bool originalExists{};
    std::uint64_t originalSize{};
    std::string originalHash{};
    std::uint64_t finalSize{};
    std::string finalHash{};
    std::optional<WindowsJournalFileMetadata> metadata{};
};

struct WindowsJournalReplacementArtifacts {
    WindowsJournalFileIdentity directory{};
    std::optional<WindowsJournalFileSnapshot> destination{};
    std::optional<WindowsJournalFileSnapshot> staged{};
    std::optional<WindowsJournalFileSnapshot> backup{};
};

enum class WindowsJournalReplacementState { prepared, backedUp, applied };

#ifdef FO4_TEST_HOOKS
enum class WindowsJournalIntentStep { intentWritten, intentPublished, doneWritten, donePublished, replacementPublished, originalBackedUp };
using WindowsJournalIntentHook = void (*)(WindowsJournalIntentStep);
void setWindowsJournalIntentHook(WindowsJournalIntentHook hook);
#endif

class WindowsJournalSessionState {
public:
    using Targets = std::vector<std::unique_ptr<JournalDestination>>;
    static std::filesystem::path pluginIdentity(const JournalRoots& roots);
    static bool samePath(const std::filesystem::path& first, const std::filesystem::path& second);
    static std::string completionDocument(const WindowsJournalDirectory& journal, std::string_view name);
    static std::string authorize(const WindowsJournalDirectory& journal, std::string_view document,
        const JournalManifest& manifest, const std::vector<std::filesystem::path>& paths, const Targets& targets);
    static void inspect(const WindowsJournalDirectory& journal, std::string_view document,
        const JournalManifest& manifest, const std::vector<std::filesystem::path>& paths, const Targets& targets);
    static void prepare(const WindowsJournalDirectory& journal, std::string_view document,
        const JournalManifest& manifest, const std::vector<std::filesystem::path>& paths, const Targets& targets,
        WindowsJournalSessionHook hook, const std::function<void()>& revalidate);
    static void apply(const WindowsJournalDirectory& journal, const JournalManifest& manifest,
        const std::vector<std::filesystem::path>& paths, const Targets& targets,
        const std::function<void()>& revalidate, const std::function<void(std::size_t)>& committed);
    static bool cleanup(const WindowsJournalDirectory& journal, std::string_view document, const JournalManifest& manifest,
        const std::vector<std::filesystem::path>& paths, const Targets& targets, WindowsJournalSessionHook hook,
        const std::function<void()>& revalidate, bool inspectOnly = false);
};

}
#endif
