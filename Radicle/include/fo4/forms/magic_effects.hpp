#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fo4::forms {

struct MagicEffectEntry {
  FormKey effect{};
  float magnitude{0.0F};
  std::uint32_t area{0};
  std::uint32_t duration{0};
};

enum class MagicEffectWrite {
  written,
  record_missing,
  unsupported_record,
  unexpected_layout,
  index_out_of_range,
  effect_not_magic_effect
};

bool record_carries_magic_effects(Signature signature);

std::size_t magic_effect_count(const Plugin& plugin, const Record& record);

std::vector<MagicEffectEntry> read_magic_effects(const Plugin& plugin, const Record& record);

MagicEffectWrite add_magic_effect(Plugin& plugin,
                                  const FormKey& key,
                                  const MagicEffectEntry& entry,
                                  std::size_t* out_index = nullptr);

MagicEffectWrite set_magic_effect(Plugin& plugin,
                                  const FormKey& key,
                                  std::size_t index,
                                  const MagicEffectEntry& entry);

MagicEffectWrite remove_magic_effect(Plugin& plugin, const FormKey& key, std::size_t index);

}
