#include "fo4/vehicle/vehicle_plugin.hpp"

#include "fo4/core/flags.hpp"
#include "fo4/forms/copy_as_new.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/plugin/batch_patch.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::vehicle {
namespace {

constexpr std::uint16_t k_all_entry_directions = 0x000F;
constexpr std::uint16_t k_wide_marker_version = 125;
constexpr std::array<std::string_view, 7> k_chair_only{"VMAD", "PTRN", "MODT", "MODC", "MODS", "MODF", "ATTX"};

const Record* furniture_named(const Plugin& plugin, std::string_view editor_id) {
  const Record* found = nullptr;
  visit_records(plugin, [&](const Record& record) {
    if (found == nullptr && record.header.signature == Signature::from_string("FURN") &&
        record_editor_id(record) == editor_id) {
      found = &record;
    }
  });
  return found;
}

Record* record_of(Plugin& plugin, const FormKey& key) {
  Record* found = nullptr;
  visit_records(plugin, [&](Record& record) {
    if (found == nullptr && record.form_key == key) found = &record;
  });
  return found;
}

Subrecord* subrecord_of(Record& record, std::string_view signature) {
  for (auto& subrecord : record.subrecords) {
    if (subrecord.signature == Signature::from_string(signature)) return &subrecord;
  }
  return nullptr;
}

Subrecord& required(Record& record, std::string_view signature) {
  auto* found = subrecord_of(record, signature);
  if (found == nullptr) throw std::invalid_argument("the chair record has no " + std::string(signature));
  return *found;
}

template <typename T>
void put(std::vector<std::byte>& bytes, std::size_t offset, T value) {
  if (bytes.size() < offset + sizeof(T)) throw std::invalid_argument("a chair subrecord is too short");
  std::memcpy(bytes.data() + offset, &value, sizeof(T));
}

std::vector<std::byte> zstring(std::string_view text) {
  std::vector<std::byte> out(text.size() + 1, std::byte{0});
  std::memcpy(out.data(), text.data(), text.size());
  return out;
}

void require_one_marker(Record& record) {
  const std::size_t stride = record.header.form_version >= k_wide_marker_version ? 24 : 20;
  if (required(record, "SNAM").data.size() != stride) {
    throw std::invalid_argument("the chair needs exactly one seat marker");
  }
  required(record, "FULL");
  required(record, "MODL");
  required(record, "FNPR");
}

}

FormKey write_vehicle_furniture(Plugin& destination, const Plugin& chairs, std::string_view chair_editor_id,
                                const Project& project, std::span<const std::byte> nif) {
  if (project.id.empty() || !std::all_of(project.id.begin(), project.id.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
      })) {
    throw std::invalid_argument("the vehicle ID takes letters, digits and _ only");
  }
  if (!project.driver_seat || !project.seat_drop) {
    throw std::invalid_argument("set the driver's seat and the seat drop before writing the plugin");
  }
  if (destination.header.tes4_flags.is_localized()) {
    throw std::invalid_argument("a localized plugin cannot take the vehicle's name");
  }
  const auto bounds = nif::model_object_bounds(nif::read_nif(std::vector<std::byte>(nif.begin(), nif.end())));
  if (!bounds) throw std::invalid_argument("the vehicle model has no vertices");

  FormKey key;
  const bool existing = furniture_named(destination, project.id) != nullptr;
  if (existing) {
    key = furniture_named(destination, project.id)->form_key;
  } else {
    const auto* chair = furniture_named(chairs, chair_editor_id);
    if (chair == nullptr) throw std::invalid_argument("no furniture named " + std::string(chair_editor_id));
    Record probe = *chair;
    require_one_marker(probe);
    const auto copied = forms::copy_record_as_new(destination, chairs, chair->form_key, {.editor_id = project.id});
    if (copied.status != forms::RecordCopyNewStatus::created) {
      throw std::runtime_error("the chair record could not be copied");
    }
    key = copied.new_record;
  }

  Record* record = record_of(destination, key);
  if (record == nullptr) throw std::runtime_error("internal error: the furniture record went missing");
  require_one_marker(*record);
  const auto model = zstring("VehicleMaker\\" + project.id + ".nif");
  if (existing && required(*record, "MODL").data != model) {
    throw std::invalid_argument("the plugin already has other furniture named " + project.id);
  }
  if (!existing) {
    std::vector<Subrecord> kept;
    for (const auto& subrecord : record->subrecords) {
      const bool drop = std::any_of(k_chair_only.begin(), k_chair_only.end(), [&](std::string_view signature) {
        return subrecord.signature == Signature::from_string(signature);
      });
      if (!drop) kept.push_back(subrecord);
    }
    record->subrecords = SubrecordList(std::move(kept));
    record->raw_compressed.reset();
  }

  required(*record, "FULL").data = zstring(project.name.empty() ? project.id : project.name);
  required(*record, "MODL").data = model;
  if (auto* box = subrecord_of(*record, "OBND")) {
    const std::array<std::int16_t, 6> sides{bounds->min_x, bounds->min_y, bounds->min_z,
                                            bounds->max_x, bounds->max_y, bounds->max_z};
    for (std::size_t i = 0; i < sides.size(); ++i) put(box->data, i * 2, sides[i]);
  }
  auto& marker = required(*record, "SNAM").data;
  const auto& seat = *project.driver_seat;
  put(marker, 0, seat[0]);
  put(marker, 4, seat[1]);
  put(marker, 8, seat[2] - *project.seat_drop);
  put(marker, 12, 0.0f);
  put(required(*record, "FNPR").data, 2, k_all_entry_directions);
  if (auto* disabled = subrecord_of(*record, "NAM0")) put(disabled->data, 2, std::uint16_t{0});
  detail::mark_record_modified(destination, *record);
  return key;
}

}
