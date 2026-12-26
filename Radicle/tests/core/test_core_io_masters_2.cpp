#include "core_test_common.hpp"
#include "fo4/io/atomic_write.hpp"
#include <system_error>
#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <winioctl.h>
  #include <aclapi.h>
  #include <sddl.h>
#else
  #include <sys/stat.h>
  #if defined(__linux__)
    #include <cerrno>
    #include <linux/filter.h>
    #include <linux/seccomp.h>
    #include <sys/prctl.h>
    #include <sys/syscall.h>
    #include <unistd.h>
  #endif
#endif
namespace sec_test_atomic_write {
namespace {
std::filesystem::path temp_root() {
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  return std::filesystem::temp_directory_path() /
         ("radicle_atomic_write_" + std::to_string(id));
}
struct Cleanup {
  std::filesystem::path root;
  ~Cleanup() {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
};
std::vector<std::byte> bytes(std::string_view text) {
  return {reinterpret_cast<const std::byte*>(text.data()),
          reinterpret_cast<const std::byte*>(text.data() + text.size())};
}
std::string read_text(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string{std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>()};
}
bool has_radicle_temp(const std::filesystem::path& parent) {
  if (!std::filesystem::exists(parent)) return false;
  for (const auto& entry : std::filesystem::directory_iterator(parent)) {
    if (entry.path().filename().string().find(".radicle-tmp") != std::string::npos) {
      return true;
    }
  }
  return false;
}
TEST(AtomicWrite, RoundTripReplacesExistingFileAtomically) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "file.bin";
  ASSERT_NO_THROW((fo4::io::write_file_atomic(target, bytes("first"))));
  ASSERT_NO_THROW((fo4::io::write_file_atomic(target, bytes("second-over-write"))));
  std::ifstream in(target, std::ios::binary);
  std::string contents{std::istreambuf_iterator<char>(in), {}};
  EXPECT_EQ(contents, "second-over-write");
  bool stray_temp_files = false;
  for (const auto& entry : std::filesystem::directory_iterator(target.parent_path())) {
    if (entry.path().filename().string().find(".radicle-tmp") != std::string::npos) {
      stray_temp_files = true;
    }
  }
  EXPECT_FALSE(stray_temp_files);
}
TEST(AtomicWrite, ReplacePrimitiveFailureLeavesExistingDestinationIntact) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "blocked";
  std::filesystem::create_directories(target / "inner");
  const auto sentinel = target / "inner" / "sentinel.txt";
  {
    std::ofstream out(sentinel, std::ios::binary);
    out << "original-content";
  }
  EXPECT_THROW((fo4::io::write_file_atomic(target, bytes("payload"))),
               std::exception);
  std::error_code ec;
  EXPECT_TRUE(std::filesystem::is_directory(target, ec));
  std::ifstream in(sentinel, std::ios::binary);
  std::string contents{std::istreambuf_iterator<char>(in), {}};
  EXPECT_EQ(contents, "original-content");
  bool stray_temp_files = false;
  for (const auto& entry : std::filesystem::directory_iterator(target.parent_path())) {
    if (entry.path().filename().string().find(".radicle-tmp") != std::string::npos) {
      stray_temp_files = true;
    }
  }
  EXPECT_FALSE(stray_temp_files);
}
TEST(AtomicWrite, CommitIfAbsentRefusesADestinationCreatedAfterStaging) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "file.nif";
  std::filesystem::create_directories(target.parent_path());
  auto staged = fo4::io::StagedFile::create(target);
  staged.write(bytes("payload"));
  staged.finish();
  {
    std::ofstream out(target, std::ios::binary);
    out << "other-process";
  }
  EXPECT_FALSE(std::move(staged).commit_if_absent());
  EXPECT_EQ(read_text(target), "other-process");
  EXPECT_FALSE(has_radicle_temp(target.parent_path()));
}
TEST(AtomicWrite, CommitIfAbsentPublishesWhenTheDestinationIsAbsent) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "file.nif";
  std::filesystem::create_directories(target.parent_path());
  auto staged = fo4::io::StagedFile::create(target);
  staged.write(bytes("payload"));
  staged.finish();
  EXPECT_TRUE(std::move(staged).commit_if_absent());
  EXPECT_EQ(read_text(target), "payload");
  EXPECT_FALSE(has_radicle_temp(target.parent_path()));
}
#if defined(__linux__)
TEST(AtomicWrite, HardLinkFailureUsesNoReplaceRenameWithoutPublishingPlaceholders) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  for (const int link_error : {EPERM, ENOTSUP, EXDEV, ENOSYS}) {
    for (const int scenario : {0, 1, 2}) {
      const auto target = root / (std::to_string(link_error) + "-" + std::to_string(scenario));
      if (scenario == 1) {
        std::ofstream out(target, std::ios::binary);
        out << "existing";
      }
      sock_filter filter[] = {
          BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
#ifdef __NR_link
          BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_link, 0, 1),
          BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | static_cast<unsigned>(link_error)),
#endif
#ifdef __NR_linkat
          BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_linkat, 0, 1),
          BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | static_cast<unsigned>(link_error)),
#endif
#ifdef __NR_renameat2
          BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_renameat2, 0, 1),
          BPF_STMT(BPF_RET | BPF_K, scenario == 2 ? SECCOMP_RET_ERRNO | ENOSYS : SECCOMP_RET_ALLOW),
#endif
          BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
      };
      sock_fprog program{static_cast<unsigned short>(sizeof(filter) / sizeof(filter[0])), filter};
      GTEST_FLAG_SET(death_test_style, "fast");
      EXPECT_EXIT({
        auto staged = fo4::io::StagedFile::create(target);
        staged.write(bytes("payload"));
        staged.finish();
        if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 ||
            ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) != 0) _exit(2);
        try {
          const bool published = std::move(staged).commit_if_absent();
          if (scenario == 0 && published && read_text(target) == "payload") _exit(0);
          if (scenario == 1 && !published && read_text(target) == "existing") _exit(0);
        } catch (const std::exception&) {
          if (scenario == 2 && !std::filesystem::exists(target)) _exit(0);
        }
        _exit(3);
      }, ::testing::ExitedWithCode(0), "");
      EXPECT_FALSE(has_radicle_temp(root));
    }
  }
}
#endif
TEST(AtomicWrite, WritesNonAnsiFileNames) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  const auto target = root / std::filesystem::path(std::u16string{0x041C, 0x043E, 0x0434, 0x044B, u'.', u'b', u'a', u'2'});
  fo4::io::write_file_atomic(target, bytes("payload"));
  EXPECT_EQ(read_text(target), "payload");
  EXPECT_EQ(std::distance(std::filesystem::directory_iterator(root), std::filesystem::directory_iterator()), 1);
}
}
TEST(AtomicWrite, MoveTransfersHandleOwnershipExactlyOnce) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "moved.bin";
  const auto other = root / "out" / "other.bin";
  std::filesystem::create_directories(target.parent_path());
  auto first = fo4::io::StagedFile::create(target);
  first.write(bytes("payload"));
  first.finish();
  auto second = std::move(first);   // move ctor: first is empty from here on
  auto third = std::move(second);   // chained move ctor
  {
    auto spare = fo4::io::StagedFile::create(other);
    spare.write(bytes("spare"));
    spare.finish();
    std::move(spare).commit();
  }
  auto holder = fo4::io::StagedFile::create(root / "out" / "holder.bin");
  holder.write(bytes("placeholder"));
  holder.finish();
  std::move(holder).commit();       // holder's handle is closed now
  holder = std::move(third);        // move assignment: takes over target stage
  holder.verify(bytes("payload").size());
  std::move(holder).commit();
  std::ifstream in(target, std::ios::binary);
  std::string contents{std::istreambuf_iterator<char>(in), {}};
  EXPECT_EQ(contents, "payload");
  std::ifstream otherIn(other, std::ios::binary);
  std::string otherContents{std::istreambuf_iterator<char>(otherIn), {}};
  EXPECT_EQ(otherContents, "spare");
  bool stray_temp_files = false;
  for (const auto& entry : std::filesystem::directory_iterator(target.parent_path())) {
    if (entry.path().filename().string().find(".radicle-tmp") != std::string::npos) {
      stray_temp_files = true;
    }
  }
  EXPECT_FALSE(stray_temp_files);
}
TEST(AtomicWrite, MoveAssignmentDiscardsTheReplacedUncommittedStage) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "target.bin";
  const auto replacedDestination = root / "out" / "replaced.bin";
  std::filesystem::create_directories(target.parent_path());
  auto incoming = fo4::io::StagedFile::create(target);
  incoming.write(bytes("payload"));
  incoming.finish();
  auto replaced = fo4::io::StagedFile::create(replacedDestination);
  replaced.write(bytes("discarded"));
  replaced.finish();
  replaced = std::move(incoming);
  std::move(replaced).commit();
  std::ifstream in(target, std::ios::binary);
  std::string contents{std::istreambuf_iterator<char>(in), {}};
  EXPECT_EQ(contents, "payload");
  bool stray_temp_files = false;
  for (const auto& entry : std::filesystem::directory_iterator(target.parent_path())) {
    if (entry.path().filename().string().find(".radicle-tmp") != std::string::npos) {
      stray_temp_files = true;
    }
  }
  EXPECT_FALSE(stray_temp_files);
}
TEST(AtomicWrite, DependencyFirstPairCommitsBothOutputs) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  const auto dependency = root / "Patch_en.DLSTRINGS";
  const auto primary = root / "Patch.esp";
  {
    std::ofstream out(dependency, std::ios::binary);
    out << "old-sidecar";
  }
  {
    std::ofstream out(primary, std::ios::binary);
    out << "old-plugin";
  }
  ASSERT_NO_THROW((fo4::io::write_file_pair_dependency_first(
      dependency, bytes("new-sidecar-superset"), primary, bytes("new-plugin"))));
  EXPECT_EQ(read_text(dependency), "new-sidecar-superset");
  EXPECT_EQ(read_text(primary), "new-plugin");
  EXPECT_FALSE(has_radicle_temp(root));
}
TEST(AtomicWrite, DependencyFirstPairMissingDependencyFailsBeforeStaging) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  const auto dependency = root / "missing_en.DLSTRINGS";
  const auto primary = root / "Patch.esp";
  {
    std::ofstream out(primary, std::ios::binary);
    out << "old-plugin";
  }
  EXPECT_THROW((fo4::io::write_file_pair_dependency_first(
      dependency, bytes("new-sidecar"), primary, bytes("new-plugin"))),
               std::exception);
  EXPECT_FALSE(std::filesystem::exists(dependency));
  EXPECT_EQ(read_text(primary), "old-plugin");
  EXPECT_FALSE(has_radicle_temp(root));
}
#if !defined(_WIN32)
TEST(AtomicWrite, DependencyFirstPairRefusesSymlinkDependency) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  const auto real_dependency = root / "real_en.DLSTRINGS";
  const auto dependency = root / "Patch_en.DLSTRINGS";
  const auto primary = root / "Patch.esp";
  {
    std::ofstream out(real_dependency, std::ios::binary);
    out << "real-sidecar";
  }
  {
    std::ofstream out(primary, std::ios::binary);
    out << "old-plugin";
  }
  std::filesystem::create_symlink(real_dependency.filename(), dependency);
  EXPECT_THROW((fo4::io::write_file_pair_dependency_first(
      dependency, bytes("new-sidecar"), primary, bytes("new-plugin"))),
               std::exception);
  EXPECT_EQ(read_text(real_dependency), "real-sidecar");
  EXPECT_EQ(read_text(primary), "old-plugin");
  EXPECT_TRUE(std::filesystem::is_symlink(dependency));
  EXPECT_FALSE(has_radicle_temp(root));
}
#endif
TEST(AtomicWrite, DependencyFirstPairStagingFailureChangesNeitherDestination) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  const auto dependency = root / "Patch_en.DLSTRINGS";
  const auto primary = root / "missing" / "Patch.esp";
  {
    std::ofstream out(dependency, std::ios::binary);
    out << "old-sidecar";
  }
  EXPECT_THROW((fo4::io::write_file_pair_dependency_first(
      dependency, bytes("new-sidecar"), primary, bytes("new-plugin"))),
               std::exception);
  EXPECT_EQ(read_text(dependency), "old-sidecar");
  EXPECT_FALSE(std::filesystem::exists(primary));
  EXPECT_FALSE(has_radicle_temp(root));
}
TEST(AtomicWrite, DependencyFirstPairRestoresDependencyWhenPrimaryCommitFails) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  std::filesystem::create_directories(root);
  const auto dependency = root / "Patch_en.DLSTRINGS";
  const auto primary = root / "blocked-primary";
  {
    std::ofstream out(dependency, std::ios::binary);
    out << "old-sidecar";
  }
  std::filesystem::create_directories(primary / "inner");
  const auto sentinel = primary / "inner" / "sentinel.txt";
  {
    std::ofstream out(sentinel, std::ios::binary);
    out << "old-primary";
  }
  EXPECT_THROW((fo4::io::write_file_pair_dependency_first(
      dependency, bytes("new-sidecar-superset"), primary, bytes("new-plugin"))),
               std::exception);
  EXPECT_EQ(read_text(dependency), "old-sidecar");
  EXPECT_TRUE(std::filesystem::is_directory(primary));
  EXPECT_EQ(read_text(sentinel), "old-primary");
  EXPECT_FALSE(has_radicle_temp(root));
}
#if defined(_WIN32)
namespace {
struct DaclShape {
  bool is_protected = false;
  DWORD ace_count = 0;
};
DaclShape read_dacl_shape(const std::filesystem::path& path) {
  PACL dacl = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  EXPECT_EQ(::GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                    nullptr, nullptr, &dacl, nullptr, &descriptor),
            static_cast<DWORD>(ERROR_SUCCESS));
  SECURITY_DESCRIPTOR_CONTROL control = 0;
  DWORD revision = 0;
  EXPECT_TRUE(::GetSecurityDescriptorControl(descriptor, &control, &revision));
  DaclShape shape;
  shape.is_protected = (control & SE_DACL_PROTECTED) != 0;
  shape.ace_count = dacl != nullptr ? dacl->AceCount : 0;
  ::LocalFree(descriptor);
  return shape;
}
}  // namespace
TEST(AtomicWrite, WindowsPublishKeepsProtectedDaclOfReplacedFile) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "out" / "protected.bin";
  ASSERT_NO_THROW((fo4::io::write_file_atomic(target, bytes("old payload"))));
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  ASSERT_TRUE(::ConvertStringSecurityDescriptorToSecurityDescriptorW(
      L"D:P(A;;FA;;;OW)(A;;FA;;;SY)(A;;FA;;;BA)", SDDL_REVISION_1, &descriptor, nullptr));
  BOOL present = FALSE;
  BOOL defaulted = FALSE;
  PACL dacl = nullptr;
  ASSERT_TRUE(::GetSecurityDescriptorDacl(descriptor, &present, &dacl, &defaulted));
  ASSERT_EQ(::SetNamedSecurityInfoW(const_cast<wchar_t*>(target.c_str()), SE_FILE_OBJECT,
                                    DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                    nullptr, nullptr, dacl, nullptr),
            static_cast<DWORD>(ERROR_SUCCESS));
  ::LocalFree(descriptor);
  const auto before = read_dacl_shape(target);
  ASSERT_TRUE(before.is_protected);
  ASSERT_EQ(before.ace_count, 3u);
  ASSERT_NO_THROW((fo4::io::write_file_atomic(target, bytes("new payload"))));
  EXPECT_EQ(read_text(target), "new payload");
  const auto after = read_dacl_shape(target);
  EXPECT_TRUE(after.is_protected);
  EXPECT_EQ(after.ace_count, before.ace_count);
  EXPECT_FALSE(has_radicle_temp(target.parent_path()));
}
#endif
// Constraint: a replaced file must survive as .bak, with older copies pushed to .bak.1 and .bak.2 and the fourth dropped.
TEST(AtomicWrite, RotatingBackupKeepsTheNewestThreeCopiesNewestFirst) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "clip.hkx";
  std::filesystem::create_directories(root);
  for (const char* version : {"one", "two", "three", "four"}) {
    fo4::io::write_rotating_backup(target, bytes(version));
  }
  EXPECT_EQ(read_text(root / "clip.hkx.bak"), "four");
  EXPECT_EQ(read_text(root / "clip.hkx.bak.1"), "three");
  EXPECT_EQ(read_text(root / "clip.hkx.bak.2"), "two");
  EXPECT_FALSE(std::filesystem::exists(root / "clip.hkx.bak.3"));
  EXPECT_FALSE(std::filesystem::exists(target));
  EXPECT_FALSE(has_radicle_temp(root));
}
// Constraint: a backup that cannot rotate must throw and leave the destination alone, so the caller can refuse the save.
TEST(AtomicWrite, RotatingBackupThrowsWhenAnOlderSlotCannotBeMovedAndNeverTouchesTheTarget) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "clip.hkx";
  std::filesystem::create_directories(root);
  {
    std::ofstream out(target, std::ios::binary);
    out << "live";
  }
  fo4::io::write_rotating_backup(target, bytes("old"), 2);
  std::filesystem::remove(root / "clip.hkx.bak.1");
  std::filesystem::create_directories(root / "clip.hkx.bak.1" / "blocker");
  EXPECT_THROW(fo4::io::write_rotating_backup(target, bytes("newer"), 2), std::runtime_error);
  EXPECT_EQ(read_text(target), "live");
  EXPECT_EQ(read_text(root / "clip.hkx.bak"), "old");
  EXPECT_THROW(fo4::io::write_rotating_backup(target, bytes("x"), 0), std::runtime_error);
}
// Constraint: detects a retried backup of the same bytes that rotates again and so pushes older real copies out of the kept slots.
TEST(AtomicWrite, RotatingBackupOfBytesAlreadyHeldAsBakLeavesTheOlderCopiesAlone) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "clip.hkx";
  std::filesystem::create_directories(root);
  for (const char* version : {"one", "two", "three"}) fo4::io::write_rotating_backup(target, bytes(version));
  for (int retry = 0; retry < 5; ++retry) fo4::io::write_rotating_backup(target, bytes("three"));
  EXPECT_EQ(read_text(root / "clip.hkx.bak"), "three");
  EXPECT_EQ(read_text(root / "clip.hkx.bak.1"), "two");
  EXPECT_EQ(read_text(root / "clip.hkx.bak.2"), "one");
  fo4::io::write_rotating_backup(target, bytes("four"));
  EXPECT_EQ(read_text(root / "clip.hkx.bak"), "four");
  EXPECT_EQ(read_text(root / "clip.hkx.bak.2"), "two");
}
TEST(AtomicWrite, RotatingBackupWithKeepOneReplacesBak) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto target = root / "clip.hkx";
  std::filesystem::create_directories(root);
  {
    std::ofstream out(root / "clip.hkx.bak", std::ios::binary);
    out << "old";
  }
  fo4::io::write_rotating_backup(target, bytes("kept"), 1);
  EXPECT_EQ(read_text(root / "clip.hkx.bak"), "kept");
  EXPECT_FALSE(std::filesystem::exists(root / "clip.hkx.bak.1"));
}
namespace {
#if defined(_WIN32)
bool convert_empty_dir_to_junction(const std::filesystem::path& directory,
                                   const std::filesystem::path& target) {
  const HANDLE handle = ::CreateFileW(directory.c_str(), GENERIC_WRITE,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                      nullptr);
  if (handle == INVALID_HANDLE_VALUE) return false;
  struct MountPointHeader {
    ULONG reparse_tag;
    USHORT reparse_data_length;
    USHORT reserved;
    USHORT substitute_name_offset;
    USHORT substitute_name_length;
    USHORT print_name_offset;
    USHORT print_name_length;
  };
  const auto name = std::wstring(L"\\??\\") + target.native();
  const auto length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
  const std::size_t payload_bytes = length + 2 * sizeof(wchar_t);
  std::vector<std::byte> buffer(sizeof(MountPointHeader) + payload_bytes);
  MountPointHeader header{};
  header.reparse_tag = IO_REPARSE_TAG_MOUNT_POINT;
  header.reparse_data_length = static_cast<USHORT>(4 * sizeof(USHORT) + payload_bytes);
  header.substitute_name_offset = 0;
  header.substitute_name_length = length;
  header.print_name_offset = static_cast<USHORT>(length + sizeof(wchar_t));
  header.print_name_length = 0;
  std::memcpy(buffer.data(), &header, sizeof(header));
  std::memcpy(buffer.data() + sizeof(header), name.data(), length);
  DWORD written = 0;
  const bool changed = ::DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(),
                                         static_cast<DWORD>(buffer.size()), nullptr, 0, &written, nullptr) != 0;
  ::CloseHandle(handle);
  return changed;
}
#endif
}
TEST(AtomicWrite, VerifiedDirectoryWritesAndReplacesInsideNestedRelativePath) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto rel = std::filesystem::path("Space") / "Nested" / "Example.psc";
  ASSERT_NO_THROW(fo4::io::write_file_atomic_under_root(root, rel, bytes("first")));
  ASSERT_NO_THROW(fo4::io::write_file_atomic_under_root(root, rel, bytes("second")));
  EXPECT_EQ(read_text(root / rel), "second");
  EXPECT_FALSE(has_radicle_temp((root / rel).parent_path()));
}
TEST(AtomicWrite, VerifiedDirectoryRejectsExistingLinkOrJunctionParent) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  const auto outside = root / "outside";
  const auto linked = out / "Space";
  std::filesystem::create_directories(out);
  std::filesystem::create_directories(outside);
#if defined(_WIN32)
  std::filesystem::create_directories(linked);
  ASSERT_TRUE(convert_empty_dir_to_junction(linked, outside));
#else
  std::error_code ec;
  std::filesystem::create_directory_symlink(outside, linked, ec);
  ASSERT_FALSE(ec) << "Cannot create directory symlink: " << ec.message();
#endif
  EXPECT_THROW(fo4::io::write_file_atomic_under_root(out, std::filesystem::path("Space") / "Example.psc",
                                                     bytes("escape")),
               std::runtime_error);
  EXPECT_FALSE(std::filesystem::exists(outside / "Example.psc"));
#if defined(_WIN32)
  EXPECT_NE(::RemoveDirectoryW(linked.c_str()), 0);
#endif
}
TEST(AtomicWrite, VerifiedDirectoryIgnoresParentReplacementAfterOpen) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  const auto moved = root / "moved";
  const auto outside = root / "outside";
  const auto parent = out / "Space";
  std::filesystem::create_directories(out);
  std::filesystem::create_directories(outside);
  auto dir = fo4::io::VerifiedDirectory::open_or_create(out, "Space");
  std::filesystem::rename(parent, moved);
#if defined(_WIN32)
  std::filesystem::create_directories(parent);
  ASSERT_TRUE(convert_empty_dir_to_junction(parent, outside));
#else
  std::error_code ec;
  std::filesystem::create_directory_symlink(outside, parent, ec);
  ASSERT_FALSE(ec) << "Cannot create directory symlink: " << ec.message();
#endif
  ASSERT_NO_THROW(dir.write_file_atomic("Example.psc", bytes("anchored-payload")));
  EXPECT_TRUE(std::filesystem::equivalent(dir.canonical_path(), moved));
  EXPECT_FALSE(std::filesystem::exists(outside / "Example.psc"));
  EXPECT_EQ(read_text(moved / "Example.psc"), "anchored-payload");
  EXPECT_FALSE(has_radicle_temp(moved));
  EXPECT_FALSE(has_radicle_temp(outside));
#if defined(_WIN32)
  EXPECT_NE(::RemoveDirectoryW(parent.c_str()), 0);
#endif
}
TEST(AtomicWrite, VerifiedDirectoryRejectsSymlinkOrJunctionRoot) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto outside = root / "outside";
  const auto linked_root = root / "linked_root";
  std::filesystem::create_directories(outside);
#if defined(_WIN32)
  std::filesystem::create_directories(linked_root);
  ASSERT_TRUE(convert_empty_dir_to_junction(linked_root, outside));
#else
  std::error_code ec;
  std::filesystem::create_directory_symlink(outside, linked_root, ec);
  ASSERT_FALSE(ec) << "Cannot create directory symlink: " << ec.message();
#endif
  EXPECT_THROW(fo4::io::VerifiedDirectory::open_or_create(linked_root, "Space"), std::runtime_error);
  EXPECT_FALSE(std::filesystem::exists(outside / "Space"));
#if defined(_WIN32)
  EXPECT_NE(::RemoveDirectoryW(linked_root.c_str()), 0);
#endif
}
TEST(AtomicWrite, VerifiedDirectoryRejectsFileInParentPath) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  const auto blocker = out / "Space";
  std::filesystem::create_directories(out);
  {
    std::ofstream stream(blocker, std::ios::binary);
    stream << "regular-file";
  }
  EXPECT_THROW(fo4::io::VerifiedDirectory::open_or_create(out, "Space"), std::runtime_error);
  EXPECT_THROW(fo4::io::write_file_atomic_under_root(out, std::filesystem::path("Space") / "Example.psc",
                                                     bytes("payload")),
               std::runtime_error);
  EXPECT_EQ(read_text(blocker), "regular-file");
  EXPECT_FALSE(has_radicle_temp(out));
}
TEST(AtomicWrite, VerifiedDirectoryRefusesDirectoryDestination) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  auto dir = fo4::io::VerifiedDirectory::open_or_create(out, "Space");
  const auto target = out / "Space" / "Example.psc";
  std::filesystem::create_directories(target);
  const auto sentinel = target / "keep.txt";
  {
    std::ofstream stream(sentinel, std::ios::binary);
    stream << "keep";
  }
  EXPECT_THROW(dir.write_file_atomic("Example.psc", bytes("overwrite")), std::runtime_error);
  EXPECT_TRUE(std::filesystem::is_directory(target));
  EXPECT_EQ(read_text(sentinel), "keep");
  EXPECT_FALSE(has_radicle_temp(out / "Space"));
}
TEST(AtomicWrite, VerifiedDirectoryRefusesSymlinkOrReparseDestination) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  const auto outside = root / "outside";
  std::filesystem::create_directories(outside);
  auto dir = fo4::io::VerifiedDirectory::open_or_create(out, "Space");
  const auto target = out / "Space" / "Example.psc";
#if defined(_WIN32)
  std::filesystem::create_directories(target);
  ASSERT_TRUE(convert_empty_dir_to_junction(target, outside));
#else
  const auto outside_file = outside / "real.psc";
  {
    std::ofstream stream(outside_file, std::ios::binary);
    stream << "original";
  }
  std::error_code ec;
  std::filesystem::create_symlink(outside_file, target, ec);
  ASSERT_FALSE(ec) << "Cannot create file symlink: " << ec.message();
#endif
  EXPECT_THROW(dir.write_file_atomic("Example.psc", bytes("overwrite")), std::runtime_error);
  EXPECT_FALSE(has_radicle_temp(out / "Space"));
#if defined(_WIN32)
  EXPECT_NE(::RemoveDirectoryW(target.c_str()), 0);
#else
  EXPECT_EQ(read_text(outside_file), "original");
  EXPECT_TRUE(std::filesystem::is_symlink(target));
#endif
}
TEST(AtomicWrite, VerifiedDirectoryRejectsInvalidRelativePathsAndFilenames) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  auto dir = fo4::io::VerifiedDirectory::open_or_create(out, "Space");
  EXPECT_THROW(fo4::io::VerifiedDirectory::open_or_create(out, std::filesystem::path("..") / "escape"),
               std::runtime_error);
  EXPECT_THROW(fo4::io::VerifiedDirectory::open_or_create(out, out), std::runtime_error);
  EXPECT_THROW(dir.write_file_atomic("", bytes("x")), std::runtime_error);
  EXPECT_THROW(dir.write_file_atomic("..", bytes("x")), std::runtime_error);
  EXPECT_THROW(dir.write_file_atomic(std::filesystem::path("sub") / "file.psc", bytes("x")),
               std::runtime_error);
}
#if !defined(_WIN32)
TEST(AtomicWrite, VerifiedDirectoryPreservesFileModeAndReportsFileIdentity) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  auto dir = fo4::io::VerifiedDirectory::open_or_create(out, "Space");
  const auto target = out / "Space" / "Example.psc";
  EXPECT_FALSE(dir.file_identity("Example.psc").has_value());
  ASSERT_NO_THROW(dir.write_file_atomic("Example.psc", bytes("first")));
  ASSERT_EQ(::chmod(target.c_str(), 0600), 0);
  const auto id_before = dir.file_identity("Example.psc");
  ASSERT_TRUE(id_before.has_value());
  ASSERT_NO_THROW(dir.write_file_atomic("Example.psc", bytes("second")));
  EXPECT_EQ(read_text(target), "second");
  struct stat st {};
  ASSERT_EQ(::stat(target.c_str(), &st), 0);
  EXPECT_EQ(static_cast<mode_t>(st.st_mode & 07777u), static_cast<mode_t>(0600));
  EXPECT_TRUE(dir.file_identity("Example.psc").has_value());
}
#endif
#if defined(_WIN32)
TEST(AtomicWrite, VerifiedDirectoryRefusesInPlaceJunctionConversionAfterOpen) {
  const auto root = temp_root();
  Cleanup cleanup{root};
  const auto out = root / "output";
  const auto outside = root / "outside";
  const auto parent = out / "Space";
  std::filesystem::create_directories(out);
  std::filesystem::create_directories(outside);
  auto dir = fo4::io::VerifiedDirectory::open_or_create(out, "Space");
  ASSERT_TRUE(convert_empty_dir_to_junction(parent, outside));
  EXPECT_THROW(dir.write_file_atomic("Example.psc", bytes("blocked")), std::runtime_error);
  EXPECT_FALSE(std::filesystem::exists(outside / "Example.psc"));
  EXPECT_NE(::RemoveDirectoryW(parent.c_str()), 0);
}
#endif
}  // namespace sec_test_atomic_write
namespace sec_test_formkey_load {
namespace {
std::filesystem::path testdata(const char* name) {
  return std::filesystem::path{FO4_TESTDATA_DIR} / name;
}
}  // namespace
TEST(FormKeyLoad, LocalRecordResolvesAgainstThePluginItself) {
  auto plugin = fo4::read_plugin_file(testdata("FW_HeatherSurvivalPatch.esp"));
  const auto* mgef = fo4::find_record(plugin, fo4::RawFormId{0x03000800});
  ASSERT_NE(mgef, nullptr);
  EXPECT_EQ(mgef->form_key, fo4::FormKey::parse("000800:FW_HeatherSurvivalPatch.esp"));
}
TEST(FormKeyLoad, OverrideResolvesAgainstTheOwningMaster) {
  auto plugin = fo4::read_plugin_file(testdata("FW_HeatherSurvivalPatch.esp"));
  const auto* tea = fo4::find_record(plugin, fo4::RawFormId{0x010EC5B7});
  ASSERT_NE(tea, nullptr);
  EXPECT_EQ(tea->form_key, fo4::FormKey::parse("0EC5B7:llamaCompanionHeatherv2.esp"));
}
TEST(FormKeyLoad, EspSmallFileSetsCurrentKindLight) {
  fo4::test::ByteWriter out;
  const auto tes4 =
      fo4::test::begin_record(out, "TES4", fo4::RecordFlags::small_file, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  auto plugin = fo4::read_plugin(out.bytes, "FlaggedLight.esp");
  EXPECT_FALSE(plugin.key.looks_light());
  EXPECT_TRUE(plugin.header.tes4_flags.is_small_file());
  const auto ctx = fo4::plugin_form_id_context(plugin);
  EXPECT_EQ(ctx.current_kind, fo4::PluginKind::light);
  EXPECT_EQ(ctx.masters[0].kind, fo4::PluginKind::full);
}
TEST(FormKeyLoad, EslExtensionWithoutLightFlagSetsCurrentKindLight) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  auto plugin = fo4::read_plugin(out.bytes, "Extension.esl");
  EXPECT_FALSE(plugin.header.tes4_flags.is_small_file());
  EXPECT_EQ(fo4::plugin_form_id_context(plugin).current_kind, fo4::PluginKind::light);
}
TEST(FormKeyLoad, FindRecordByFormKey) {
  auto plugin = fo4::read_plugin_file(testdata("FW_HeatherSurvivalPatch.esp"));
  const auto* spell =
      fo4::find_record(plugin, fo4::FormKey::parse("000801:FW_HeatherSurvivalPatch.esp"));
  ASSERT_NE(spell, nullptr);
  EXPECT_EQ(spell->header.signature.to_string(), "SPEL");
}
}  // namespace sec_test_formkey_load
