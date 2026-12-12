#pragma once

#include <fo4/archive/ba2_reader.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::journal {

inline constexpr std::size_t kJournalMaxDirectoryEntries = 256;
inline constexpr std::size_t kJournalMaxCleanupEntries = 4096;

#if defined(FO4_TEST_HOOKS) && !defined(_WIN32)
using JournalRootSyncHook = int (*)();
void setJournalRootSyncHook(JournalRootSyncHook hook);
#endif

class JournalRoot {
public:
    explicit JournalRoot(const std::filesystem::path& path);
    ~JournalRoot();
    JournalRoot(const JournalRoot&) = delete;
    JournalRoot& operator=(const JournalRoot&) = delete;
    void writeFile(std::string_view name, std::span<const std::byte> bytes) const;
    std::vector<std::byte> readFile(std::string_view name, std::size_t maxBytes) const;
    std::vector<std::string> listFiles(std::size_t maxEntries = kJournalMaxDirectoryEntries) const;
    void publishFile(std::string_view staged, std::string_view published) const;
    void removeFile(std::string_view name) const;
#ifndef _WIN32
    int descriptor() const noexcept { return fd_; }
#else
    friend class JournalLock;
    void* nativeHandle() const noexcept { return handles_.back(); }
#endif

private:
#ifndef _WIN32
    int fd_{-1};
#else
    std::vector<void*> handles_;
#endif
};

class JournalRoot;

std::filesystem::path journalIdentity(const std::filesystem::path& plugin);
bool sameJournalIdentity(const std::filesystem::path& first, const std::filesystem::path& second);

class JournalLock {
public:
    JournalLock(const JournalRoot& root, std::string_view name);
    ~JournalLock();
    JournalLock(const JournalLock&) = delete;
    JournalLock& operator=(const JournalLock&) = delete;

private:
#ifdef _WIN32
    std::shared_ptr<void> handle_;
#else
    int fd_{-1};
#endif
};

class Ba2ReadRoot;
struct JournalPeerSnapshot {
    std::shared_ptr<const fo4::archive::Ba2ByteSource> source{};
    std::uint64_t size{0};
    std::string digest{};
};
struct JournalPeerInput {
    std::shared_ptr<const Ba2ReadRoot> root{};
    std::filesystem::path filename{};
};
JournalPeerSnapshot snapshotJournalPeer(const std::shared_ptr<const Ba2ReadRoot>& root,
                                        const std::filesystem::path& filename,
                                        std::uint64_t maxBytes = 512ull * 1024 * 1024);
std::vector<JournalPeerSnapshot> snapshotJournalPeers(const std::vector<JournalPeerInput>& inputs,
                                                       std::uint64_t maxBytes, std::size_t maxCount);
void verifyJournalPeer(const JournalPeerSnapshot& peer);

#ifdef FO4_TEST_HOOKS
using Ba2ReadHook = void (*)(std::uint64_t, std::size_t, std::uint64_t);
void setBa2ReadHook(Ba2ReadHook hook);
#endif
class Ba2ReadRoot {
public:
    static Ba2ReadRoot authorize(const std::filesystem::path& root);
    const std::filesystem::path& path() const noexcept;
    bool sameRoot(const Ba2ReadRoot& other) const;
    std::shared_ptr<const fo4::archive::Ba2ByteSource> open(
        const std::filesystem::path& relative, std::uint64_t maxBytes, bool shareDelete = false) const;
    std::vector<std::string> list(const std::filesystem::path& relativeDirectory,
                                  std::size_t maxEntries) const;
    std::optional<std::vector<std::string>> listOptional(const std::filesystem::path& relativeDirectory,
                                                          std::size_t maxEntries) const;
private:
    struct Impl;
    explicit Ba2ReadRoot(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}
    std::shared_ptr<const Impl> impl_;
};

#if defined(FO4_TEST_HOOKS) && defined(__linux__)
using JournalDestinationStageHook = void (*)();
void setJournalDestinationStageHook(JournalDestinationStageHook hook);
using JournalDirectoryEnumerationHook = void (*)();
void setJournalDirectoryEnumerationHook(JournalDirectoryEnumerationHook hook);
#endif

class JournalDirectoryLease;
#if defined(_WIN32)
class WindowsJournalDirectory;
class WindowsJournalSessionState;
struct WindowsJournalReplacementRequest;
struct WindowsJournalReplacementArtifacts;
struct WindowsJournalFileMetadata;
struct WindowsJournalFileSnapshot;
#endif

class JournalDirectoryAbsent : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct JournalDirectoryIdentity {
    std::uint64_t device{0};
    std::uint64_t inode{0};
    std::shared_ptr<JournalDirectoryLease> lease;
};

class JournalDestination {
public:
    JournalDestination(const std::filesystem::path& root,
                       const std::vector<std::string>& directories,
                       std::string file, bool createDirectories = false,
                       std::optional<JournalDirectoryIdentity> expectedRoot = std::nullopt);
    ~JournalDestination();
    JournalDestination(const JournalDestination&) = delete;
    JournalDestination& operator=(const JournalDestination&) = delete;
    std::optional<std::vector<std::byte>> read(std::size_t maxBytes) const;
#if defined(_WIN32)
    WindowsJournalFileMetadata metadata() const;
#endif
    void replace(bool originalExists, std::string_view originalHash, std::uint64_t originalSize,
                 std::span<const std::byte> bytes, std::string_view stageName);
    static JournalDirectoryIdentity captureRoot(const std::filesystem::path& root);
    static std::vector<std::string> listDirectory(const std::filesystem::path& root,
                                                   const std::vector<std::string>& directories,
                                                   const JournalDirectoryIdentity& identity);

private:
#if defined(_WIN32)
    friend class WindowsJournalDirectory;
    friend class WindowsJournalSessionState;
    WindowsJournalFileMetadata stagingMetadata() const;
    void* stagingParent() const;
    static WindowsJournalFileSnapshot stagingSnapshot(void* file, std::size_t maxBytes);
    WindowsJournalReplacementArtifacts replacementArtifacts(const WindowsJournalReplacementRequest& request,
        std::uint64_t originalSize, std::uint64_t finalSize, bool inheritedStage = false) const;
    void renameReplacementArtifact(const WindowsJournalReplacementRequest& request,
        const WindowsJournalReplacementArtifacts& expected, bool backupOriginal);
#endif
    JournalDestination(const std::filesystem::path& root, const std::vector<std::string>& directories,
                       std::string file, bool createDirectories,
                       std::optional<JournalDirectoryIdentity> expectedRoot, bool captureOnly);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct JournalArchiveReference;
struct JournalApprovedReadRoot;

struct JournalReadStringFile {
    std::string filename{};
    std::uint64_t size{0};
    std::string sha256{};
};

struct JournalReadStringInventory {
    std::filesystem::path rootSelector{};
    std::vector<std::string> directories{};
    bool exists{false};
    std::vector<JournalReadStringFile> files{};
};

std::string encodeJournalReadStringInventories(const std::vector<JournalReadStringInventory>& inventories,
                                              const std::filesystem::path& plugin);
std::vector<JournalReadStringInventory> decodeJournalReadStringInventories(std::string_view json,
                                                                           const std::filesystem::path& plugin);
std::vector<JournalReadStringInventory> captureJournalReadStringInventories(
    const std::vector<JournalArchiveReference>& directories, const std::vector<JournalApprovedReadRoot>& approved,
    const std::filesystem::path& plugin);
JournalReadStringInventory journalReadStringInventoryFromFiles(
    const std::filesystem::path& rootSelector, std::vector<std::string> directories, bool exists,
    std::vector<JournalReadStringFile> files, const std::filesystem::path& plugin);
void verifyJournalReadStringInventories(const std::vector<JournalReadStringInventory>& inventories,
                                        const std::vector<JournalApprovedReadRoot>& approved,
                                        const std::filesystem::path& plugin);

class Ba2ReadRoot;

inline constexpr std::uint64_t kJournalMaxFileBytes = 512ull * 1024 * 1024;
inline constexpr std::uint64_t kJournalMaxTotalBytes = 2ull * 1024 * 1024 * 1024;
inline constexpr std::size_t kJournalMaxManifestBytes = 1024 * 1024;
inline constexpr std::uint64_t kJournalMaxArchiveBytes = 64ull * 1024 * 1024 * 1024;
inline constexpr std::size_t kJournalMaxArchiveProviders = 128;

struct JournalManifestEntry {
    std::string kind{};
    std::string name{};
    std::string payload{};
    bool originalExists{false};
    std::string originalHash{};
    std::uint64_t originalSize{0};
    std::string finalHash{};
    std::uint64_t finalSize{0};
    std::filesystem::path rootSelector{};
    std::vector<std::string> directories{};
    bool verifyOnly{false};
};

struct JournalSourceSet {
    std::string kind{};
    std::filesystem::path rootSelector{};
    std::vector<std::string> directories{};
    std::vector<std::string> names{};
    bool exists{true};
};

struct JournalArchiveProvider {
    std::string filename{};
    std::uint64_t size{0};
    std::string sha256{};
};

struct JournalArchiveInventory {
    std::filesystem::path rootSelector{};
    std::vector<std::string> directories{};
    std::vector<JournalArchiveProvider> providers{};
};

struct JournalArchiveReference {
    std::filesystem::path rootSelector{};
    std::vector<std::string> directories{};
    std::string filename{};
};

struct JournalManifest {
    std::uint32_t version{1};
    std::string transaction{};
    std::filesystem::path plugin{};
    std::vector<JournalManifestEntry> files{};
    std::vector<JournalSourceSet> sources{};
    std::vector<JournalArchiveInventory> archives{};
    std::vector<JournalArchiveReference> archiveOrder{};
    std::vector<JournalReadStringInventory> readStrings{};
};

struct JournalApprovedRoot {
    std::filesystem::path path{};
    JournalDirectoryIdentity identity{};
};

struct JournalApprovedReadRoot {
    std::filesystem::path path{};
    std::shared_ptr<const Ba2ReadRoot> lease{};
};

struct JournalRoots {
    std::filesystem::path plugin{};
    std::vector<JournalApprovedRoot> approvedRoots{};
    std::vector<JournalApprovedReadRoot> approvedReadRoots{};
    std::vector<JournalArchiveReference> archiveDirectories{};
    std::vector<JournalArchiveReference> archiveProviderOrder{};
    std::vector<JournalArchiveReference> readStringDirectories{};
    std::optional<std::filesystem::path> stringsDirectory{};
    std::optional<std::filesystem::path> scriptSourceDirectory{};
    std::optional<std::filesystem::path> scriptCompiledDirectory{};
    std::optional<JournalDirectoryIdentity> pluginDirectoryIdentity{};
    std::optional<JournalDirectoryIdentity> stringsDirectoryIdentity{};
    std::optional<JournalDirectoryIdentity> scriptSourceDirectoryIdentity{};
    std::optional<JournalDirectoryIdentity> scriptCompiledDirectoryIdentity{};
};

const JournalApprovedRoot& approvedJournalRoot(const JournalManifestEntry& entry, const JournalRoots& roots);
bool isJournalStringName(std::string_view filename, const std::filesystem::path& plugin);
JournalManifest decodeJournalManifest(std::string_view text);
std::vector<std::filesystem::path> resolveJournalTargets(const JournalManifest& manifest,
                                                        const JournalRoots& roots);

#ifdef FO4_TEST_HOOKS
using JournalCommitHook = void (*)(std::size_t);
void setJournalCommitHook(JournalCommitHook hook);
#endif
#ifdef _WIN32
enum class WindowsJournalSessionStep { prepared, preflightComplete, stageCreated, stageReceipted, stageExposed,
    completionPublished, backupRemoved, stagingDirectoryRemoved, manifestRemoved, privateRecordRemoved };
using WindowsJournalSessionHook = void (*)(WindowsJournalSessionStep, std::size_t,
    const std::filesystem::path&, const std::filesystem::path&);
#ifdef FO4_TEST_HOOKS
void setWindowsJournalSessionHook(WindowsJournalSessionHook hook);
#endif
#endif

struct JournalInput {
    std::string kind{};
    std::string name{};
    bool originalExists{false};
    std::string originalHash{};
    std::uint64_t originalSize{0};
    std::vector<std::byte> finalBytes{};
    std::filesystem::path rootSelector{};
    std::vector<std::string> directories{};
    bool verifyOnly{false};
};

std::vector<JournalArchiveReference> journalArchiveOrder(
    const std::shared_ptr<const Ba2ReadRoot>& dataRoot,
    const std::shared_ptr<const Ba2ReadRoot>& modRoot,
    const std::vector<std::string>& plugins, std::string_view ownPlugin);

class JournalRecoveryRequired : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class JournalRecoveryProfileInvalid : public JournalRecoveryRequired {
public:
    using JournalRecoveryRequired::JournalRecoveryRequired;
};

class JournalRecoveryReadRootChanged : public JournalRecoveryRequired {
public:
    using JournalRecoveryRequired::JournalRecoveryRequired;
};

struct JournalReadConfiguration {
    std::vector<JournalApprovedReadRoot> approvedReadRoots{};
    std::vector<JournalArchiveReference> archiveDirectories{};
    std::vector<JournalArchiveReference> archiveProviderOrder{};
    std::vector<JournalPeerSnapshot> peers{};
    std::vector<JournalArchiveReference> readStringDirectories{};
};

using JournalPrepareRecovery = std::function<void(const JournalManifest&, const std::vector<std::byte>&, JournalReadConfiguration&)>;

bool journalHasRecoveryFiles(const std::filesystem::path& root);
std::filesystem::path defaultJournalRoot();
std::vector<std::filesystem::path> legacyJournalRoots();
std::filesystem::path journalRecoveryRoot(const std::filesystem::path& root);
void prepareJournalParent(const std::filesystem::path& root);

class Session {
public:
    explicit Session(const std::filesystem::path& root);
    void publish(const JournalRoots& roots, const std::vector<JournalInput>& files,
                 const std::vector<JournalSourceSet>& sources = {},
                 const std::vector<JournalArchiveInventory>& archives = {},
                 const std::vector<JournalReadStringInventory>& readStrings = {});
    bool recover(const std::vector<JournalRoots>& approved, const JournalPrepareRecovery& prepare = {});

private:
    void replay(std::string_view manifestName, const JournalRoots& roots,
                const std::vector<JournalPeerSnapshot>& peers = {});
    JournalRoot root_;
    JournalLock lock_;
};

}
