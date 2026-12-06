#include "fo4/forms/weapon_damage.hpp"

#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/formlink_lists.hpp"

#include <charconv>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace fo4::forms {

std::vector<WeaponDamageType> read_weapon_damage_types(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr || record->header.signature != sig_weap) {
    throw std::runtime_error("FormKey does not resolve to a WEAP record in this plugin: " + key.to_string());
  }
  const auto curve_row = schema::formlink_field_descriptor("WEAP\\DamageCurveTable");
  if (!curve_row) {
    throw std::runtime_error("WEAP damage rows are missing from the schema");
  }
  const bool curve = record->header.form_version >= curve_row->min_form_version;
  const std::string type_path = curve ? "WEAP\\DamageTypeWithCurve" : "WEAP\\DamageType";
  const std::string amount_path = curve ? "WEAP\\DamageAmountWithCurve" : "WEAP\\DamageAmount";
  const auto type_row = schema::formlink_field_descriptor(type_path);
  if (!type_row || type_row->address.stride == 0) {
    throw std::runtime_error("WEAP damage rows are missing from the schema");
  }
  for (const auto& sub : record->subrecords) {
    if (sub.signature == type_row->subrecord && sub.data.size() % type_row->address.stride != 0) {
      throw std::runtime_error("WEAP DAMA payload is not a whole number of entries: " + key.to_string());
    }
  }

  const auto read = [&](const std::string& path, std::size_t index, std::string& text) {
    return read_record_field(plugin, *record, path, index, text);
  };
  const auto link_key = [](const std::string& text) {
    return text.empty() ? FormKey{} : FormKey::parse(text);
  };
  const auto master_count = plugin_form_id_context(plugin).masters.size();
  const auto check_link = [&](const schema::FormLinkFieldDescriptor& row, std::size_t index) {
    const auto raw = record_formlink_field_raw(*record, row, index);
    if (raw && !raw->is_none() && raw->index_byte() > master_count) {
      throw std::runtime_error("WEAP DAMA link is outside the master table: " + key.to_string());
    }
  };

  std::vector<WeaponDamageType> result;
  for (std::size_t index = 0;; ++index) {
    std::string type_text;
    const auto status = read(type_path, index, type_text);
    if (status == FieldStatus::occurrence_missing) {
      break;
    }
    if (status != FieldStatus::ok) {
      throw std::runtime_error("WEAP DAMA entry cannot be read: " + type_path);
    }
    std::string amount_text;
    std::uint32_t amount = 0;
    if (read(amount_path, index, amount_text) != FieldStatus::ok ||
        std::from_chars(amount_text.data(), amount_text.data() + amount_text.size(), amount).ec != std::errc{}) {
      throw std::runtime_error("WEAP DAMA entry cannot be read: " + amount_path);
    }
    std::string curve_text;
    if (curve && read("WEAP\\DamageCurveTable", index, curve_text) != FieldStatus::ok) {
      throw std::runtime_error("WEAP DAMA entry cannot be read: WEAP\\DamageCurveTable");
    }
    check_link(*type_row, index);
    if (curve) {
      check_link(*curve_row, index);
    }
    result.push_back(WeaponDamageType{link_key(type_text), amount, link_key(curve_text)});
  }
  return result;
}

}
