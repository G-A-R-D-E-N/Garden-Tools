#include "fo4/mods/vfs.hpp"

#include "fo4/io/path_text.hpp"

#include <array>
#include <mutex>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fo4::mods {

#ifdef _WIN32

namespace {

namespace fs = std::filesystem;

// Constraint: these mirror include/usvfs/usvfs.h, usvfsparameters.h and logging.h of usvfs v0.5.7.2.
constexpr unsigned k_link_create_target = 0x00000004;
constexpr unsigned k_link_recursive = 0x00000008;
constexpr std::uint8_t k_log_warning = 2;
constexpr std::uint8_t k_crash_dumps_none = 0;

struct Usvfs {
  void* (*create_parameters)(){};
  void (*free_parameters)(void*){};
  void (*set_instance_name)(void*, const char*){};
  void (*set_debug_mode)(void*, BOOL){};
  void (*set_log_level)(void*, std::uint8_t){};
  void (*set_crash_dump_type)(void*, std::uint8_t){};
  void(WINAPI* init_logging)(bool){};
  BOOL(WINAPI* create_vfs)(const void*){};
  void(WINAPI* disconnect_vfs)(){};
  BOOL(WINAPI* link_directory)(LPCWSTR, LPCWSTR, unsigned){};
  BOOL(WINAPI* link_file)(LPCWSTR, LPCWSTR, unsigned){};
  BOOL(WINAPI* process_list)(size_t*, LPDWORD){};
  BOOL(WINAPI* create_process)
  (LPCWSTR, LPWSTR, LPSECURITY_ATTRIBUTES, LPSECURITY_ATTRIBUTES, BOOL, DWORD, LPVOID, LPCWSTR, LPSTARTUPINFOW,
   LPPROCESS_INFORMATION){};
};

struct State {
  std::mutex mutex;
  Usvfs api;
  bool loaded{false};
  bool connected{false};
};

State& state() {
  static State instance;
  return instance;
}

template <typename Function>
void resolve(HMODULE module, const char* name, Function& out) {
  out = reinterpret_cast<Function>(reinterpret_cast<void*>(::GetProcAddress(module, name)));
  if (out == nullptr) throw std::runtime_error(std::string("usvfs_x64.dll does not export ") + name);
}

void load(State& vfs, const fs::path& usvfs_dir) {
  if (vfs.loaded) return;
  const auto dll = fs::absolute(usvfs_dir) / "usvfs_x64.dll";
  if (!fs::is_regular_file(dll)) {
    throw std::invalid_argument("usvfs is not installed with this build: " + io::utf8(dll));
  }
  const auto module = ::LoadLibraryExW(dll.c_str(), nullptr,
                                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (module == nullptr) {
    throw std::runtime_error("usvfs_x64.dll did not load (error " + std::to_string(::GetLastError()) + ")");
  }
  Usvfs api;
  resolve(module, "usvfsCreateParameters", api.create_parameters);
  resolve(module, "usvfsFreeParameters", api.free_parameters);
  resolve(module, "usvfsSetInstanceName", api.set_instance_name);
  resolve(module, "usvfsSetDebugMode", api.set_debug_mode);
  resolve(module, "usvfsSetLogLevel", api.set_log_level);
  resolve(module, "usvfsSetCrashDumpType", api.set_crash_dump_type);
  resolve(module, "usvfsInitLogging", api.init_logging);
  resolve(module, "usvfsCreateVFS", api.create_vfs);
  resolve(module, "usvfsDisconnectVFS", api.disconnect_vfs);
  resolve(module, "usvfsVirtualLinkDirectoryStatic", api.link_directory);
  resolve(module, "usvfsVirtualLinkFile", api.link_file);
  resolve(module, "usvfsGetVFSProcessList", api.process_list);
  resolve(module, "usvfsCreateProcessHooked", api.create_process);
  vfs.api = api;
  vfs.loaded = true;
}

bool still_running(DWORD process_id) {
  const auto handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
  if (handle == nullptr) return false;
  DWORD code = 0;
  const bool running = ::GetExitCodeProcess(handle, &code) != 0 && code == STILL_ACTIVE;
  ::CloseHandle(handle);
  return running;
}

std::size_t attached(const State& vfs) {
  if (!vfs.connected) return 0;
  std::array<DWORD, 1024> ids{};
  size_t count = ids.size();
  if (vfs.api.process_list(&count, ids.data()) == 0) return 0;
  std::size_t running = 0;
  for (size_t index = 0; index < count && index < ids.size(); ++index) {
    if (ids[index] != ::GetCurrentProcessId() && still_running(ids[index])) ++running;
  }
  return running;
}

void create_vfs(State& vfs) {
  if (vfs.connected) {
    vfs.api.disconnect_vfs();
    vfs.connected = false;
  }
  void* parameters = vfs.api.create_parameters();
  if (parameters == nullptr) throw std::runtime_error("usvfs did not create its parameters");
  const auto name = "fo4ide-" + std::to_string(::GetCurrentProcessId());
  vfs.api.set_instance_name(parameters, name.c_str());
  vfs.api.set_debug_mode(parameters, FALSE);
  vfs.api.set_log_level(parameters, k_log_warning);
  vfs.api.set_crash_dump_type(parameters, k_crash_dumps_none);
  vfs.api.init_logging(false);
  const bool created = vfs.api.create_vfs(parameters) != 0;
  vfs.api.free_parameters(parameters);
  if (!created) throw std::runtime_error("usvfs could not create the virtual file system");
  vfs.connected = true;
}

}  // namespace

std::uint32_t launch_in_vfs(const VfsPlan& plan, const fs::path& usvfs_dir) {
  auto& vfs = state();
  const std::lock_guard lock(vfs.mutex);
  load(vfs, usvfs_dir);
  if (attached(vfs) != 0) {
    throw std::invalid_argument("a game started through the virtual file system is still running");
  }
  create_vfs(vfs);
  for (const auto& link : plan.links) {
    const auto source = link.source.native();
    const auto destination = fs::path(link.destination).make_preferred().native();
    const unsigned flags =
        (link.directory ? k_link_recursive : 0u) | (link.create_target ? k_link_create_target : 0u);
    const auto linked = link.directory ? vfs.api.link_directory(source.c_str(), destination.c_str(), flags)
                                       : vfs.api.link_file(source.c_str(), destination.c_str(), flags);
    if (linked == 0) {
      vfs.api.disconnect_vfs();
      vfs.connected = false;
      throw std::runtime_error("usvfs could not map " + io::utf8(link.source));
    }
  }

  const auto executable = plan.launch.executable.native();
  const auto working = plan.launch.working_dir.native();
  std::wstring command = L"\"" + executable + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (vfs.api.create_process(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                             working.c_str(), &startup, &process) == 0) {
    const auto error = ::GetLastError();
    vfs.api.disconnect_vfs();
    vfs.connected = false;
    throw std::runtime_error("usvfs could not start the game (error " + std::to_string(error) + ")");
  }
  const auto id = static_cast<std::uint32_t>(process.dwProcessId);
  ::CloseHandle(process.hThread);
  ::CloseHandle(process.hProcess);
  return id;
}

std::size_t vfs_process_count() {
  auto& vfs = state();
  const std::lock_guard lock(vfs.mutex);
  return attached(vfs);
}

#else

std::uint32_t launch_in_vfs(const VfsPlan&, const std::filesystem::path&) {
  throw std::invalid_argument("the virtual file system needs Windows");
}

std::size_t vfs_process_count() { return 0; }

#endif

}  // namespace fo4::mods
