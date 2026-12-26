#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fo4::audio {

// Constraint: CMUdict format, one "word PH1 PH2" entry per line; ";;;" and "#" start comments.
class Pronunciations {
public:
  // Constraint: keeps only words in `dialogue`; a non-empty file with no usable entry throws std::invalid_argument.
  static Pronunciations read(std::string_view dictionary, std::string_view dialogue);

  const std::vector<std::uint32_t>* find(std::string_view word) const;

  std::size_t size() const { return words_.size(); }

private:
  std::unordered_map<std::string, std::vector<std::uint32_t>> words_;
};

}  // namespace fo4::audio
