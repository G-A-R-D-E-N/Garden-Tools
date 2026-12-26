#include "fo4/forms/record_flag_bits.hpp"

#include <algorithm>
#include <exception>
#include <span>
#include <string>

#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/record_flags.hpp"

namespace fo4 {
namespace {

constexpr std::uint32_t k_deleted_bit = 5;
constexpr std::uint32_t k_persistent_bit = 10;
constexpr std::uint32_t k_partial_form_bit = 14;
constexpr std::uint32_t k_compressed_bit = 18;

bool is_storage_bit(std::uint32_t bit) noexcept { return bit == k_partial_form_bit || bit == k_compressed_bit; }

std::string base_signature_of(const env::Environment& env, const FormKey& key, std::string_view plugin_name) {
  try {
    const auto index = env.find_plugin(plugin_name);
    const env::RecordRef* ref = nullptr;
    if (index) {
      for (const auto& version : env.versions(key)) {
        if (version.plugin == *index) ref = &version;
      }
    }
    if (ref == nullptr) return {};
    const auto data = env::decode_placed_reference(env, *ref);
    if (!data.base || data.base->owner().empty()) return {};
    const auto info = env::describe_base_object(env, *data.base);
    return info ? info->signature.to_string() : std::string{};
  } catch (const std::exception&) {
    return {};
  }
}

RecordFlagBitStatus map_status(RecordFlagStatus status) noexcept {
  switch (status) {
    case RecordFlagStatus::changed: return RecordFlagBitStatus::changed;
    case RecordFlagStatus::unchanged: return RecordFlagBitStatus::unchanged;
    case RecordFlagStatus::record_missing: return RecordFlagBitStatus::record_missing;
    case RecordFlagStatus::header_record: return RecordFlagBitStatus::header_record;
    case RecordFlagStatus::deleted_bit: return RecordFlagBitStatus::deleted_bit;
    case RecordFlagStatus::target_cell_missing: return RecordFlagBitStatus::target_cell_missing;
  }
  return RecordFlagBitStatus::record_missing;
}

}  // namespace

bool record_flag_bit_editable(Signature signature, std::uint32_t bit) noexcept {
  return bit != k_deleted_bit && !is_storage_bit(bit) &&
         !(is_placed_reference_signature(signature) && bit == k_persistent_bit);
}

RecordFlagBitStatus set_record_flag_bit(Plugin& plugin, const env::Environment* env, const FormKey& record_key,
                                        std::uint32_t bit, bool value) {
  if (bit > 31) return RecordFlagBitStatus::bit_out_of_range;
  if (bit == k_deleted_bit) return RecordFlagBitStatus::deleted_bit;
  if (is_storage_bit(bit)) return RecordFlagBitStatus::storage_bit;
  const auto* record = find_record(plugin, record_key);
  if (record == nullptr) return RecordFlagBitStatus::record_missing;
  if (record->header.signature == sig_tes4) return RecordFlagBitStatus::header_record;
  const auto signature = record->header.signature;
  if (!record_flag_bit_editable(signature, bit)) return RecordFlagBitStatus::persistent_bit_on_placed;

  const auto signature_text = signature.to_string();
  std::span<const schema::FlagRow> rows;
  if (is_placed_reference_signature(signature)) {
    const auto base = env == nullptr ? std::string{} : base_signature_of(*env, record_key, plugin.key.filename());
    rows = schema::placed_ref_flag_rows(signature_text, base);
  } else {
    rows = schema::record_header_flag_rows(signature_text);
  }
  if (std::none_of(rows.begin(), rows.end(), [bit](const auto& row) { return row.bit == bit; })) {
    return RecordFlagBitStatus::not_a_named_flag;
  }

  const std::uint32_t mask = 1u << bit;
  const auto flags = record->header.flags.value();
  return map_status(set_record_flags(plugin, record_key, value ? (flags | mask) : (flags & ~mask)));
}

}  // namespace fo4
