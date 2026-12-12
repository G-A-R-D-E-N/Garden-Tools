#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::diagnostics {

struct CrashLogPlugin {
  std::string slot;
  bool light{false};
  std::uint32_t index{0};
  std::string name;
};

struct CrashLogDll {
  std::string name;
  std::string version;
};

struct CrashLogFrame {
  std::size_t index{0};
  std::string address;
  std::string module;
  std::string offset;
  std::string text;
};

struct CrashLogObject {
  std::string section;
  std::string location;
  std::string type_name;
  std::string name;
  std::string file;
  std::string flags;
  std::optional<std::uint32_t> form_id;
  bool form_id_labelled{false};
  std::vector<std::string> paths;
  std::vector<std::string> scripts;
  std::vector<std::string> modified_by;
  std::size_t line{0};
};

struct CrashLogModule {
  std::string name;
  std::string base;
  std::string path;
};

struct CrashLogSpec {
  std::string label;
  std::string value;
};

struct CrashLogSystem {
  std::string os;
  std::string cpu;
  std::vector<std::string> gpus;
  std::string memory;
  std::vector<CrashLogSpec> entries;
};

struct CrashLog {
  bool recognized{false};
  std::string game_version;
  std::string logger;
  std::string logger_version;
  std::string exception;
  std::string access_detail;
  std::string crash_address;
  std::string crash_module;
  std::string crash_offset;
  std::vector<CrashLogFrame> call_stack;
  std::vector<CrashLogPlugin> plugins;
  std::vector<CrashLogDll> f4se_plugins;
  std::vector<CrashLogObject> objects;
  CrashLogSystem system;
  std::vector<CrashLogModule> modules;
  std::vector<std::string> warnings;
};

CrashLog parse_crash_log(std::string_view text);

std::string read_crash_log_text(const std::filesystem::path& path, std::size_t max_bytes = 16u * 1024u * 1024u);

struct LogFormId {
  std::string plugin;
  std::uint32_t local{0};
  bool light{false};
};

std::optional<LogFormId> resolve_log_form_id(const CrashLog& log, std::uint32_t raw);

}  // namespace fo4::diagnostics
