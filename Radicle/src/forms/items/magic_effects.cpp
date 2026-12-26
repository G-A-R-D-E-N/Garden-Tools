#include "fo4/forms/magic_effects.hpp"

#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <exception>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fo4::forms {
namespace {

std::string row_path(Signature signature, std::string_view leaf) {
  return signature.to_string() + "\\" + std::string(leaf);
}

void require(FieldStatus status, std::string_view what) {
  if (status != FieldStatus::ok) {
    throw std::runtime_error("effect row " + std::string(what) + " failed");
  }
}

bool is_magic_effect_target(const Plugin& plugin, const FormKey& effect) {
  try {
    const auto context = plugin_form_id_context(plugin);
    const auto raw = encode_plugin_form_id(effect, context);
    if (raw.is_null()) {
      return false;
    }
    if (effect.owner() != context.current_plugin) {
      return true;
    }
    const auto* record = find_record(plugin, resolve_plugin_form_id(raw, context));
    return record != nullptr && record->header.signature == sig_mgef;
  } catch (const FormIdError&) {
    return false;
  }
}

std::size_t occurrences(const Plugin& plugin, const Record& record, std::string_view leaf) {
  const auto path = row_path(record.header.signature, leaf);
  std::string text;
  for (std::size_t count = 0;; ++count) {
    const auto status = read_record_field(plugin, record, path, count, text);
    if (status == FieldStatus::occurrence_missing) {
      return count;
    }
    require(status, leaf);
  }
}

MagicEffectWrite inspect(const Plugin& plugin, const FormKey& key, std::size_t& size) {
  size = 0;
  const auto* record = find_record(plugin, key);
  if (record == nullptr) {
    return MagicEffectWrite::record_missing;
  }
  if (!record_carries_magic_effects(record->header.signature)) {
    return MagicEffectWrite::unsupported_record;
  }
  try {
    size = magic_effect_count(plugin, *record);
  } catch (const std::exception&) {
    return MagicEffectWrite::unexpected_layout;
  }
  return MagicEffectWrite::written;
}

Signature signature_of(const Plugin& plugin, const FormKey& key) {
  return find_record(plugin, key)->header.signature;
}

void write_entry(Plugin& plugin,
                 const FormKey& key,
                 Signature signature,
                 std::size_t index,
                 const MagicEffectEntry& entry) {
  const auto put = [&](std::string_view leaf, const std::string& text) {
    require(write_record_field(plugin, key, row_path(signature, leaf), index, text), leaf);
  };
  put("EffectBaseEffect", entry.effect.to_string());
  put("EffectMagnitude", std::format("{}", entry.magnitude));
  put("EffectArea", std::to_string(entry.area));
  put("EffectDuration", std::to_string(entry.duration));
}

}

bool record_carries_magic_effects(Signature signature) {
  return signature == sig_alch || signature == sig_ench || signature == sig_ingr ||
         signature == sig_spel;
}

std::size_t magic_effect_count(const Plugin& plugin, const Record& record) {
  const auto size = occurrences(plugin, record, "EffectBaseEffect");
  if (size != occurrences(plugin, record, "EffectMagnitude")) {
    throw std::runtime_error("effect block of " + record.form_key.to_string() +
                             " is not a contiguous EFID/EFIT list");
  }
  return size;
}

std::vector<MagicEffectEntry> read_magic_effects(const Plugin& plugin, const Record& record) {
  const auto signature = record.header.signature;
  if (!record_carries_magic_effects(signature)) {
    throw std::runtime_error("record does not carry magic effects: " + signature.to_string());
  }
  const auto size = magic_effect_count(plugin, record);
  const auto field = [&](std::string_view leaf, std::size_t index) {
    std::string text;
    require(read_record_field(plugin, record, row_path(signature, leaf), index, text), leaf);
    return text;
  };
  std::vector<MagicEffectEntry> result;
  result.reserve(size);
  for (std::size_t index = 0; index < size; ++index) {
    MagicEffectEntry entry;
    const auto effect = field("EffectBaseEffect", index);
    if (!effect.empty()) {
      entry.effect = FormKey::parse(effect);
    }
    entry.magnitude = static_cast<float>(std::stod(field("EffectMagnitude", index)));
    entry.area = static_cast<std::uint32_t>(std::stoul(field("EffectArea", index)));
    entry.duration = static_cast<std::uint32_t>(std::stoul(field("EffectDuration", index)));
    result.push_back(entry);
  }
  return result;
}

MagicEffectWrite add_magic_effect(Plugin& plugin,
                                  const FormKey& key,
                                  const MagicEffectEntry& entry,
                                  std::size_t* out_index) {
  assign_record_form_keys(plugin);
  std::size_t size = 0;
  if (const auto status = inspect(plugin, key, size); status != MagicEffectWrite::written) {
    return status;
  }
  if (!is_magic_effect_target(plugin, entry.effect)) {
    return MagicEffectWrite::effect_not_magic_effect;
  }
  const auto signature = signature_of(plugin, key);
  require(insert_record_list_element(plugin, key, row_path(signature, "Effects"), size, nullptr),
          "insert");
  write_entry(plugin, key, signature, size, entry);
  if (out_index != nullptr) {
    *out_index = size;
  }
  return MagicEffectWrite::written;
}

MagicEffectWrite set_magic_effect(Plugin& plugin,
                                  const FormKey& key,
                                  std::size_t index,
                                  const MagicEffectEntry& entry) {
  assign_record_form_keys(plugin);
  std::size_t size = 0;
  if (const auto status = inspect(plugin, key, size); status != MagicEffectWrite::written) {
    return status;
  }
  if (index >= size) {
    return MagicEffectWrite::index_out_of_range;
  }
  if (!is_magic_effect_target(plugin, entry.effect)) {
    return MagicEffectWrite::effect_not_magic_effect;
  }
  write_entry(plugin, key, signature_of(plugin, key), index, entry);
  return MagicEffectWrite::written;
}

MagicEffectWrite remove_magic_effect(Plugin& plugin, const FormKey& key, std::size_t index) {
  assign_record_form_keys(plugin);
  std::size_t size = 0;
  if (const auto status = inspect(plugin, key, size); status != MagicEffectWrite::written) {
    return status;
  }
  if (index >= size) {
    return MagicEffectWrite::index_out_of_range;
  }
  require(remove_record_list_element(plugin, key, row_path(signature_of(plugin, key), "Effects"), index),
          "remove");
  return MagicEffectWrite::written;
}

}
