#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus::log {

inline constexpr std::uint64_t k_max_log_bytes = 32ull * 1024ull * 1024ull;
inline constexpr std::size_t k_max_groups = 2000;
inline constexpr std::size_t k_max_frames = 64;
inline constexpr std::size_t k_max_group_refs = 16;

enum class Level : std::uint8_t {
  info,
  warning,
  error,
};

enum class Category : std::uint8_t {
  none_call,
  missing_script,
  missing_property,
  bind_failed,
  vm_suspended,
  stack_dump,
  other,
};

struct CategoryInfo {
  Category id;
  std::string_view key;
  std::string_view title;
  std::string_view hint;
};

std::span<const CategoryInfo> categories();
const CategoryInfo& category_info(Category id);

struct Frame {
  std::string descriptor;
  std::optional<std::uint32_t> form_id;
  std::string script;
  std::string function;
  std::string source_file;
  std::uint32_t line{0};
};

struct Group {
  Level level{Level::info};
  Category category{Category::other};
  std::string message;
  std::size_t count{0};
  std::size_t first_line{0};
  std::size_t last_line{0};
  std::string first_time;
  std::string last_time;
  std::vector<Frame> stack;
  std::vector<std::string> scripts;
  std::vector<std::uint32_t> form_ids;
};

struct ParsedLog {
  std::size_t lines{0};
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t info{0};
  std::size_t dropped_events{0};
  std::vector<Group> groups;
};

ParsedLog parse_papyrus_log(std::string_view text);

struct LogText {
  std::string text;
  bool truncated{false};
};

LogText read_papyrus_log_text(const std::filesystem::path& path, std::uint64_t max_bytes = k_max_log_bytes);

}  // namespace fo4::papyrus::log
