#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fo4::core {

class IniDocument {
public:
  struct Entry {
    std::string key;
    std::string value;
  };

  struct Section {
    std::string name;
    std::vector<Entry> entries;
    std::unordered_map<std::string, std::size_t> key_index;
  };

  void parse_and_merge(std::string_view text);
  static IniDocument parse(std::string_view text);
  void merge(const IniDocument& overrides);
  bool load_file(const std::filesystem::path& path, std::string& error);
  bool load_cascade(const std::vector<std::filesystem::path>& paths, std::string& error);
  bool load_fo4_cascade(const std::filesystem::path& config_dir, std::string& error);

  void set(std::string_view section, std::string_view key, std::string_view value);

  bool has_section(std::string_view section) const;
  bool has(std::string_view section, std::string_view key) const;

  std::optional<std::string_view> get_string(std::string_view section, std::string_view key) const;
  std::string get_string_or(std::string_view section, std::string_view key, std::string_view fallback) const;

  std::optional<std::int64_t> get_int(std::string_view section, std::string_view key) const;
  std::optional<double> get_float(std::string_view section, std::string_view key) const;
  std::optional<bool> get_bool(std::string_view section, std::string_view key) const;

  std::size_t section_count() const noexcept { return sections_.size(); }
  std::size_t entry_count() const noexcept;
  bool empty() const noexcept { return sections_.empty(); }
  void clear() noexcept;

  std::vector<std::string> sections() const;
  std::vector<std::pair<std::string, std::string>> entries(std::string_view section) const;

private:
  static std::string normalize_key(std::string_view text);
  const Section* find_section(std::string_view section) const;
  Section& ensure_section(std::string_view section);

  std::vector<Section> sections_;
  std::unordered_map<std::string, std::size_t> section_index_;
};

}  // namespace fo4::core
