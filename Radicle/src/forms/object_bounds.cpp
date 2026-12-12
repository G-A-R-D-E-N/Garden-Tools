#include "fo4/forms/object_bounds.hpp"

#include "fo4/binary/raw.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

constexpr std::size_t k_bounds_size = 12;
const Signature k_armor = Signature::from_string("ARMO");

std::int16_t clamp_short(double value) {
  const double low = std::numeric_limits<std::int16_t>::min();
  const double high = std::numeric_limits<std::int16_t>::max();
  return static_cast<std::int16_t>(std::clamp(value, low, high));
}

std::vector<std::byte> bounds_bytes(const ObjectBounds& bounds) {
  std::vector<std::byte> out(k_bounds_size);
  const std::array<std::int16_t, 6> values{bounds.min_x, bounds.min_y, bounds.min_z,
                                           bounds.max_x, bounds.max_y, bounds.max_z};
  for (std::size_t index = 0; index < values.size(); ++index) {
    fo4::binary::raw::write_i16(out, index * 2, values[index]);
  }
  return out;
}

std::optional<std::string> zstring(const Subrecord& subrecord) {
  std::string text;
  for (const auto byte : subrecord.data) {
    if (byte == std::byte{0}) break;
    text.push_back(static_cast<char>(byte));
  }
  if (text.empty()) return std::nullopt;
  return text;
}

const Subrecord* first_of(const Record& record, Signature signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) return &subrecord;
  }
  return nullptr;
}

}  // namespace

std::optional<ObjectBounds> read_object_bounds(const Record& record) {
  const auto* found = first_of(record, sig_obnd);
  if (found == nullptr || found->data.size() != k_bounds_size) return std::nullopt;
  const std::span<const std::byte> data{found->data};
  using fo4::binary::raw::read_i16;
  return ObjectBounds{read_i16(data, 0), read_i16(data, 2), read_i16(data, 4),
                      read_i16(data, 6), read_i16(data, 8), read_i16(data, 10)};
}

bool takes_object_bounds(Signature record) {
  const auto constraint = schema::record_authoring_constraint(record);
  if (!constraint) return false;
  const auto rules = schema::authoring_subrecords(*constraint);
  return std::any_of(rules.begin(), rules.end(), [](const auto& rule) { return rule.signature == sig_obnd; });
}

std::optional<std::string> object_bounds_model(const Record& record) {
  if (record.header.signature == k_armor) {
    for (const auto signature : {sig_mod2, sig_mod4}) {
      if (const auto* found = first_of(record, signature)) {
        if (auto path = zstring(*found)) return path;
      }
    }
    return std::nullopt;
  }
  const auto* found = first_of(record, sig_modl);
  return found == nullptr ? std::nullopt : zstring(*found);
}

std::optional<ObjectBounds> object_bounds_from_extent(const std::array<double, 3>& low,
                                                      const std::array<double, 3>& high) {
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (!std::isfinite(low[axis]) || !std::isfinite(high[axis]) || low[axis] > high[axis]) return std::nullopt;
  }
  return ObjectBounds{clamp_short(std::floor(low[0])), clamp_short(std::floor(low[1])), clamp_short(std::floor(low[2])),
                      clamp_short(std::ceil(high[0])), clamp_short(std::ceil(high[1])), clamp_short(std::ceil(high[2]))};
}

bool same_object_bounds(const ObjectBounds& left, const ObjectBounds& right) {
  return left.min_x == right.min_x && left.min_y == right.min_y && left.min_z == right.min_z &&
         left.max_x == right.max_x && left.max_y == right.max_y && left.max_z == right.max_z;
}

ObjectBoundsWrite set_object_bounds(Plugin& plugin, const FormKey& record_key, const ObjectBounds& bounds) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return ObjectBoundsWrite::record_missing;
  require_decodable(*record);
  if (const auto current = read_object_bounds(*record); current && same_object_bounds(*current, bounds)) {
    return ObjectBoundsWrite::unchanged;
  }

  std::vector<Subrecord> out;
  out.reserve(record->subrecords.size() + 1);
  bool placed = false;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == sig_obnd) {
      if (!placed) out.push_back(Subrecord{sig_obnd, bounds_bytes(bounds), false});
      placed = true;
      continue;
    }
    if (!placed && subrecord.signature != sig_edid && subrecord.signature != sig_vmad) {
      if (!takes_object_bounds(record->header.signature)) return ObjectBoundsWrite::unsupported_record;
      out.push_back(Subrecord{sig_obnd, bounds_bytes(bounds), false});
      placed = true;
    }
    out.push_back(subrecord);
  }
  if (!placed) {
    if (!takes_object_bounds(record->header.signature)) return ObjectBoundsWrite::unsupported_record;
    out.push_back(Subrecord{sig_obnd, bounds_bytes(bounds), false});
  }

  record->subrecords = std::move(out);
  fo4::detail::mark_record_modified(plugin, *record);
  return ObjectBoundsWrite::written;
}

}  // namespace fo4::forms
