#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/mutation.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace fo4 {

struct LocalizedSaveOptions {
  std::string language;
  const archive::AssetResolver* archives{nullptr};
  std::filesystem::path journal_root;
};

class LocalizedSave {
public:
  static LocalizedSave open(const Plugin& plugin, const std::filesystem::path& plugin_path, LocalizedSaveOptions options);

  LocalizedValueStatus set_text(Plugin& plugin, const FormKey& record, Signature subrecord, std::size_t index,
                                std::string_view utf8, std::uint32_t& out_id);
  void publish(const Plugin& plugin);

  const localization::LocalizationTables& tables() const noexcept { return tables_; }
  const std::string& language() const noexcept { return language_; }

private:
  struct Baseline {
    bool exists{false};
    std::string hash;
    std::uint64_t size{0};
  };

  std::filesystem::path plugin_path_;
  std::string language_;
  std::filesystem::path journal_root_;
  localization::LocalizationTables tables_;
  Baseline plugin_baseline_;
  std::array<Baseline, 3> table_baselines_{};
  std::array<bool, 3> dirty_{};
};

bool recover_localized_saves(const std::filesystem::path& journal_root,
                             std::span<const std::filesystem::path> plugins);

}
