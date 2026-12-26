#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace fo4::core {

enum class ExeSettingType : std::int32_t {
  boolean = 0,
  character = 1,
  unsigned_character = 2,
  integer = 3,
  unsigned_integer = 4,
  floating = 5,
  string = 6,
  rgb = 7,
  rgba = 8,
};

struct ExeSetting {
  ExeSettingType type{};
  double number{};
  std::string text;
  bool operator==(const ExeSetting&) const = default;
};

class ExeSettings {
 public:
  // Invariant: empty when the image is not a PE32+ holding setting objects.
  static std::optional<ExeSettings> parse(std::span<const std::byte> image);

  // Invariant: null when absent or when objects sharing the name disagree.
  const ExeSetting* find(std::string_view name) const;

 private:
  std::map<std::string, std::optional<ExeSetting>, std::less<>> settings_;
};

}  // namespace fo4::core
