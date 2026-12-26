#include "fo4/forms/furniture_markers.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/forms/object_bounds.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "authoring_position.hpp"
#include "form_io.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <span>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::uint16_t k_current_form_version = 125;
constexpr std::size_t k_current_stride = 24, k_legacy_stride = 20, k_slot_count = 22;
constexpr std::uint32_t k_slot_mask = (std::uint32_t{1} << k_slot_count) - 1;
const Signature k_mswp = Signature::from_string("MSWP");
const Signature k_armor = Signature::from_string("ARMO");

struct Slot { bool unique{true}; std::optional<std::size_t> at; };

Slot locate(const Record& record, Signature sig) {
  Slot s;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != sig) {
      continue;
    }
    if (s.at) {
      s.unique = false;
    }
    else {
      s.at = i;
    }
  }
  return s;
}

const Subrecord* first_of(const Record& r, Signature sig) {
  for (const auto& s : r.subrecords) {
    if (s.signature == sig) {
      return &s;
    }
  }
  return nullptr;
}

std::vector<std::byte> marker_payload(std::span<const FurnitureMarkerEdit> markers, std::size_t stride) {
  std::vector<std::byte> out(markers.size() * stride, std::byte{0});
  for (std::size_t i = 0; i < markers.size(); ++i) {
    const auto base = i * stride;
    fio::write_le(out, base, markers[i].offset_x);
    fio::write_le(out, base + 4, markers[i].offset_y);
    fio::write_le(out, base + 8, markers[i].offset_z);
    fio::write_le(out, base + 12, markers[i].rotation_z);
    if (stride == k_current_stride) {
      out[base + 20] = std::byte{markers[i].entry_types}
      ;
    }
  }
  return out;
}

bool is_mswp_member(Signature s) {
  return s == sig_bnam || s == sig_snam || s == sig_fnam || s == sig_cnam;
}

std::optional<std::string> strict_zstring(const Subrecord& sub) {
  if (sub.data.empty() || sub.data.back() != std::byte{0}) {
    return std::nullopt;
  }
  std::string t;
  t.reserve(sub.data.size() - 1);
  for (std::size_t i = 0; i + 1 < sub.data.size(); ++i) {
    const auto c = static_cast<char>(std::to_integer<unsigned char>(sub.data[i]));
    if (c == '\0') {
      return std::nullopt;
    }
    t.push_back(c);
  }
  return t;
}

Subrecord zstring_sub(Signature sig, std::string_view text) {
  return Subrecord{sig, encode_zstring(text), false}
  ;
}

std::string folded(std::string_view path) {
  auto out = fio::to_lower_ascii(path);
  std::replace(out.begin(), out.end(), '/', '\\');
  return out;
}

bool nul_free(const std::optional<std::string>& t) {
  return !t || t->find('\0') == std::string::npos;
}

MaterialSwapWrite validate_swap(const MaterialSwapContents& c) {
  if (c.substitutions.size() > k_max_material_substitutions) {
    return MaterialSwapWrite::too_many_substitutions;
  }
  if (!nul_free(c.tree_folder)) {
    return MaterialSwapWrite::invalid_path;
  }
  std::set<std::string> seen;
  for (const auto& e : c.substitutions) {
    if (e.original.empty() || e.original.find('\0') != std::string::npos || !nul_free(e.replacement) || !nul_free(e.folder)) {
      return MaterialSwapWrite::invalid_path;
    }
    if (e.color_remapping_index && !std::isfinite(*e.color_remapping_index)) {
      return MaterialSwapWrite::invalid_color_remap;
    }
    if (!seen.insert(folded(e.original)).second) {
      return MaterialSwapWrite::duplicate_original;
    }
  }
  return MaterialSwapWrite::written;
}

std::int16_t clamp_short(double v) {
  return static_cast<std::int16_t>(std::clamp(v, double(std::numeric_limits<std::int16_t>::min()), double(std::numeric_limits<std::int16_t>::max())));
}

std::optional<std::string> non_empty_zstring(const Subrecord& s) {
  auto t = fio::read_zstring_lossy(s.data);
  return t.empty() ? std::nullopt : std::optional<std::string>{std::move(t)};
}

}  // namespace

FurnitureMarkersWrite set_furniture_markers(Plugin& plugin, const FormKey& record_key, std::span<const FurnitureMarkerEdit> markers) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (!record) {
    return FurnitureMarkersWrite::record_missing;
  }
  if (record->header.signature != sig_furn) {
    return FurnitureMarkersWrite::unsupported_record;
  }
  require_decodable(*record);
  if (markers.size() > k_slot_count) {
    return FurnitureMarkersWrite::too_many_markers;
  }

  const auto snam = locate(*record, sig_snam), mnam = locate(*record, sig_mnam);
  if (!snam.unique || !mnam.unique || (mnam.at && record->subrecords[*mnam.at].data.size() != 4)) {
    return FurnitureMarkersWrite::unexpected_layout;
  }
  std::uint32_t word = (mnam.at ? fio::read_le<std::uint32_t>(record->subrecords[*mnam.at].data, 0) : 0u) & ~k_slot_mask;
  for (std::size_t i = 0; i < markers.size(); ++i) {
    if (markers[i].enabled) {
      word |= std::uint32_t{1}
      << i;
    }
  }

  Record edited = *record;
  auto& subs = edited.subrecords;
  if (mnam.at) {
    fio::write_le(subs[*mnam.at].data, 0, word);
  }
  else if (word != 0) {
    const auto pos = detail::authoring_position(edited, sig_mnam);
    if (!pos) {
      return FurnitureMarkersWrite::no_insertion_point;
    }
    subs.insert(subs.begin() + static_cast<std::ptrdiff_t>(*pos), Subrecord{sig_mnam, fio::le_bytes(word), false});
  }
  const auto cur = locate(edited, sig_snam);
  if (markers.empty()) {
    if (cur.at) {
      subs.erase(subs.begin() + static_cast<std::ptrdiff_t>(*cur.at));
    }
  } else {
    auto payload = marker_payload(markers, record->header.form_version >= k_current_form_version ? k_current_stride : k_legacy_stride);
    if (cur.at) {
      subs[*cur.at].data = std::move(payload);
    }
    else {
      const auto pos = detail::authoring_position(edited, sig_snam);
      if (!pos) {
        return FurnitureMarkersWrite::no_insertion_point;
      }
      subs.insert(subs.begin() + static_cast<std::ptrdiff_t>(*pos), Subrecord{sig_snam, std::move(payload), false});
    }
  }
  *record = std::move(edited);
  fo4::detail::mark_record_modified(plugin, *record);
  return FurnitureMarkersWrite::written;
}

std::optional<MaterialSwapContents> read_material_swap(const Record& record) {
  MaterialSwapContents out;
  bool in_subs = false, has_rep = false, has_dir = false, has_remap = false;
  for (const auto& s : record.subrecords) {
    if (s.signature == sig_bnam) {
      auto orig = strict_zstring(s);
      if (!orig) {
        return std::nullopt;
      }
      out.substitutions.push_back({std::move(*orig), std::nullopt, std::nullopt, std::nullopt});
      in_subs = true; has_rep = has_dir = has_remap = false;
    } else if (!in_subs) {
      if (s.signature != sig_fnam) {
        continue;
      }
      if (out.tree_folder || !(out.tree_folder = strict_zstring(s))) {
        return std::nullopt;
      }
    } else if (s.signature == sig_snam) {
      if (std::exchange(has_rep, true) || !(out.substitutions.back().replacement = strict_zstring(s))) {
        return std::nullopt;
      }
    } else if (s.signature == sig_fnam) {
      if (std::exchange(has_dir, true) || !(out.substitutions.back().folder = strict_zstring(s))) {
        return std::nullopt;
      }
    } else if (s.signature == sig_cnam) {
      if (std::exchange(has_remap, true) || s.data.size() != 4) {
        return std::nullopt;
      }
      out.substitutions.back().color_remapping_index = fio::read_le<float>(s.data, 0);
    } else {
      return std::nullopt;
    }
  }
  return out;
}

MaterialSwapWrite set_material_swap(Plugin& plugin, const FormKey& record_key, const MaterialSwapContents& contents) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (!record) {
    return MaterialSwapWrite::record_missing;
  }
  if (record->header.signature != k_mswp) {
    return MaterialSwapWrite::unsupported_record;
  }
  require_decodable(*record);
  if (const auto st = validate_swap(contents); st != MaterialSwapWrite::written) {
    return st;
  }

  const auto& src = record->subrecords;
  const auto first = std::find_if(src.begin(), src.end(), [](const Subrecord& s) { return s.signature == sig_bnam; });
  if (!std::all_of(first, src.end(), [](const Subrecord& s) { return is_mswp_member(s.signature); }) ||
      std::count_if(src.begin(), first, [](const Subrecord& s) { return s.signature == sig_fnam; }) > 1) {
    return MaterialSwapWrite::unexpected_layout;
  }
  Record edited = *record;
  auto& subs = edited.subrecords;
  subs.erase(subs.begin() + (first - src.begin()), subs.end());
  const auto old = std::find_if(subs.begin(), subs.end(), [](const Subrecord& s) { return s.signature == sig_fnam; });
  const auto at = old - subs.begin();
  if (old != subs.end()) {
    subs.erase(old);
  }
  if (contents.tree_folder) {
    subs.insert(subs.begin() + at, zstring_sub(sig_fnam, *contents.tree_folder));
  }
  for (const auto& e : contents.substitutions) {
    subs.push_back(zstring_sub(sig_bnam, e.original));
    if (e.replacement) {
      subs.push_back(zstring_sub(sig_snam, *e.replacement));
    }
    if (e.folder) {
      subs.push_back(zstring_sub(sig_fnam, *e.folder));
    }
    if (e.color_remapping_index) {
      subs.push_back(Subrecord{sig_cnam, fio::le_bytes(*e.color_remapping_index), false});
    }
  }
  *record = std::move(edited);
  fo4::detail::mark_record_modified(plugin, *record);
  return MaterialSwapWrite::written;
}

std::optional<ObjectBounds> read_object_bounds(const Record& record) {
  const auto* f = first_of(record, sig_obnd);
  if (!f || f->data.size() != 12) {
    return std::nullopt;
  }
  return ObjectBounds{fio::read_le<std::int16_t>(f->data, 0), fio::read_le<std::int16_t>(f->data, 2), fio::read_le<std::int16_t>(f->data, 4),
                      fio::read_le<std::int16_t>(f->data, 6), fio::read_le<std::int16_t>(f->data, 8), fio::read_le<std::int16_t>(f->data, 10)};
}

bool takes_object_bounds(Signature record) {
  const auto c = schema::record_authoring_constraint(record);
  if (!c) {
    return false;
  }
  const auto rules = schema::authoring_subrecords(*c);
  return std::any_of(rules.begin(), rules.end(), [](const auto& r) { return r.signature == sig_obnd; });
}

std::optional<std::string> object_bounds_model(const Record& record) {
  if (record.header.signature == k_armor) {
    for (const auto s : {sig_mod2, sig_mod4}) {
      if (const auto* f = first_of(record, s)) {
        if (auto p = non_empty_zstring(*f)) {
          return p;
        }
      }
    }
    return std::nullopt;
  }
  const auto* f = first_of(record, sig_modl);
  return f ? non_empty_zstring(*f) : std::nullopt;
}

std::optional<ObjectBounds> object_bounds_from_extent(const std::array<double, 3>& low, const std::array<double, 3>& high) {
  for (std::size_t a = 0; a < 3; ++a) {
    if (!std::isfinite(low[a]) || !std::isfinite(high[a]) || low[a] > high[a]) {
      return std::nullopt;
    }
  }
  return ObjectBounds{clamp_short(std::floor(low[0])), clamp_short(std::floor(low[1])), clamp_short(std::floor(low[2])),
                      clamp_short(std::ceil(high[0])), clamp_short(std::ceil(high[1])), clamp_short(std::ceil(high[2]))};
}

bool same_object_bounds(const ObjectBounds& l, const ObjectBounds& r) {
  return l.min_x == r.min_x && l.min_y == r.min_y && l.min_z == r.min_z && l.max_x == r.max_x && l.max_y == r.max_y && l.max_z == r.max_z;
}

ObjectBoundsWrite set_object_bounds(Plugin& plugin, const FormKey& record_key, const ObjectBounds& bounds) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (!record) {
    return ObjectBoundsWrite::record_missing;
  }
  require_decodable(*record);
  if (const auto cur = read_object_bounds(*record); cur && same_object_bounds(*cur, bounds)) {
    return ObjectBoundsWrite::unchanged;
  }
  const auto bytes = fio::encode_bounds_12({bounds.min_x, bounds.min_y, bounds.min_z, bounds.max_x, bounds.max_y, bounds.max_z});
  std::vector<Subrecord> out;
  out.reserve(record->subrecords.size() + 1);
  bool placed = false;
  for (const auto& s : record->subrecords) {
    if (s.signature == sig_obnd) {
      if (!placed) {
        out.push_back(Subrecord{sig_obnd, bytes, false});
      }
      placed = true;
      continue;
    }
    if (!placed && s.signature != sig_edid && s.signature != sig_vmad) {
      if (!takes_object_bounds(record->header.signature)) {
        return ObjectBoundsWrite::unsupported_record;
      }
      out.push_back(Subrecord{sig_obnd, bytes, false});
      placed = true;
    }
    out.push_back(s);
  }
  if (!placed) {
    if (!takes_object_bounds(record->header.signature)) {
      return ObjectBoundsWrite::unsupported_record;
    }
    out.push_back(Subrecord{sig_obnd, bytes, false});
  }
  record->subrecords = std::move(out);
  fo4::detail::mark_record_modified(plugin, *record);
  return ObjectBoundsWrite::written;
}

}  // namespace fo4::forms
