#include "runtime_hazards_internal.hpp"

#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <array>
#include <cstdio>
#include <optional>
#include <vector>

namespace fo4::checks::hazards {
namespace {

constexpr std::size_t k_any = static_cast<std::size_t>(-1);
constexpr std::size_t k_cloud_row = 32;
constexpr std::size_t k_max_cloud_rows = 32;
constexpr std::size_t k_ambient_rows = 8;
constexpr std::uint16_t k_any_version = 0;
constexpr std::uint16_t k_marker_row_version = 125;
constexpr std::size_t k_distant_lod_size = 1040;

constexpr auto k_wthr = sig("WTHR");
constexpr auto k_imad = sig("IMAD");
constexpr auto k_efsh = sig("EFSH");

enum class Need : std::uint8_t { optional, once, at_least_once };

struct Field {
  Signature record;
  Signature sub;
  std::size_t size;
  std::size_t stride;
  Need need;
  // Older records use other layouts, so a row applies from this form version on.
  std::uint16_t since;
  const char* basis;
};

constexpr const char* k_xloc = "vanilla: all 1797 REFR.XLOC are 16 bytes";
constexpr const char* k_lgtm = "vanilla: all 72 LGTM have a 32-byte DALC";
constexpr const char* k_misc = "vanilla: all 3258 MISC.DATA are 8 bytes";
constexpr const char* k_proj_dnam = "vanilla: all 239 PROJ have one 93-byte DNAM";
constexpr const char* k_proj_data = "vanilla: all 239 PROJ.DATA are empty";
constexpr const char* k_efsh_set = "vanilla: all 70 EFSH have one each of ICON, NAM7, NAM8, DATA and DNAM";
constexpr const char* k_efsh_data = "vanilla: all 70 EFSH.DATA are empty";
constexpr const char* k_efsh_dnam = "vanilla: all 31 form version 131 EFSH.DNAM are 157 bytes";
constexpr const char* k_term = "vanilla: all 1073 TERM.SNAM are whole 24-byte rows";
constexpr const char* k_weather = "vanilla: all 53 form version 131 WTHR keep this";

constexpr Field k_fields[] = {
    {sig("REFR"), sig("XLOC"), 16, 0, Need::optional, k_any_version, k_xloc},
    {sig("LGTM"), sig("DALC"), 32, 0, Need::at_least_once, k_any_version, k_lgtm},
    {sig("MISC"), sig("DATA"), 8, 0, Need::optional, k_any_version, k_misc},
    {sig("PROJ"), sig("DNAM"), 93, 0, Need::once, k_any_version, k_proj_dnam},
    {sig("PROJ"), sig("DATA"), 0, 0, Need::optional, k_any_version, k_proj_data},
    {k_efsh, sig("ICON"), k_any, 0, Need::once, k_any_version, k_efsh_set},
    {k_efsh, sig("NAM7"), k_any, 0, Need::once, k_any_version, k_efsh_set},
    {k_efsh, sig("NAM8"), k_any, 0, Need::once, k_any_version, k_efsh_set},
    {k_efsh, sig("DATA"), k_any, 0, Need::once, k_any_version, k_efsh_set},
    {k_efsh, sig("DATA"), 0, 0, Need::optional, k_any_version, k_efsh_data},
    {k_efsh, sig("DNAM"), k_any, 0, Need::once, k_any_version, k_efsh_set},
    {k_efsh, sig("DNAM"), 157, 0, Need::optional, k_current_form_version, k_efsh_dnam},
    {sig("TERM"), sig("SNAM"), k_any, 24, Need::optional, k_marker_row_version, k_term},
    {k_wthr, sig("LNAM"), 4, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("MNAM"), 4, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("NNAM"), 4, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("RNAM"), k_any, 1, Need::at_least_once, k_current_form_version, k_weather},
    {k_wthr, sig("QNAM"), k_any, 1, Need::at_least_once, k_current_form_version, k_weather},
    {k_wthr, sig("PNAM"), k_any, k_cloud_row, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("JNAM"), k_any, k_cloud_row, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("NAM0"), 608, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("NAM4"), k_any, 4, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("FNAM"), 72, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("DATA"), 20, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("NAM1"), 4, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("IMSP"), 32, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("UNAM"), 24, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("VNAM"), 4, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("WNAM"), 4, 0, Need::once, k_current_form_version, k_weather},
    {k_wthr, sig("WGDR"), 32, 0, Need::optional, k_current_form_version, k_weather},
    {k_wthr, sig("DALC"), 32, 0, Need::optional, k_current_form_version, k_weather},
};

std::string name_of(Signature signature) {
  const auto first = static_cast<unsigned char>(signature.view()[0]);
  if (first >= 0x20)
    return signature.to_string();
  std::array<char, 8> code{};
  std::snprintf(code.data(), code.size(), "0x%02X", first);
  return code.data() + std::string(signature.view().substr(1));
}

std::vector<std::span<const std::byte>> payloads(const Record& record, Signature signature) {
  std::vector<std::span<const std::byte>> out;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == signature)
      out.emplace_back(sub.data);
  }
  return out;
}

void check_field(Scan& scan, const Record& record, const Field& field) {
  if (record.header.form_version < field.since)
    return;
  const auto found = payloads(record, field.sub);
  const auto name = record.header.signature.to_string() + "." + name_of(field.sub);
  const auto add = [&](const char* code, const std::string& message) {
    scan.add({code, "warning", field.basis}, record, name + " " + message);
  };
  if (found.empty()) {
    if (field.need == Need::once || field.need == Need::at_least_once)
      add("SUBRECORD_MISSING", "is missing");
    return;
  }
  if (found.size() > 1 && field.need == Need::once) {
    add("SUBRECORD_DUPLICATE", "appears " + std::to_string(found.size()) + " times; one is expected");
  }
  for (const auto data : found) {
    const auto size = std::to_string(data.size());
    if (field.size != k_any && data.size() != field.size) {
      add("SUBRECORD_SIZE", "is " + size + " bytes; " + std::to_string(field.size) + " are expected");
    }
    if (field.stride != 0 && (data.empty() || data.size() % field.stride != 0)) {
      add("SUBRECORD_ROWS",
          "is " + size + " bytes; whole rows of " + std::to_string(field.stride) + " bytes are expected");
    }
  }
}

void check_effect_icon(Scan& scan, const Record& record) {
  for (const auto data : payloads(record, sig("ICON"))) {
    std::size_t terminators = 0;
    for (const auto byte : data)
      terminators += byte == std::byte{0} ? 1u : 0u;
    if (terminators == 1 && data.back() == std::byte{0})
      continue;
    scan.add({"STRING_NOT_TERMINATED", "warning", "vanilla: all 70 EFSH.ICON are one terminated string"}, record,
             "EFSH.ICON is not one null-terminated path");
  }
}

void check_weather_tables(Scan& scan, const Record& record) {
  if (record.header.form_version < k_current_form_version)
    return;
  const Rule rule{"SUBRECORD_ROWS", "warning", k_weather};
  const auto ambient = payloads(record, sig("DALC")).size();
  if (ambient != k_ambient_rows) {
    scan.add(rule, record, "WTHR.DALC has " + std::to_string(ambient) + " rows; 8 are expected");
  }
  const auto colors = payloads(record, sig("PNAM"));
  const auto alphas = payloads(record, sig("JNAM"));
  if (colors.empty() || alphas.empty())
    return;
  const auto color_rows = colors.front().size() / k_cloud_row;
  const auto alpha_rows = alphas.front().size() / k_cloud_row;
  if (color_rows > k_max_cloud_rows) {
    scan.add(rule, record, "WTHR.PNAM has " + std::to_string(color_rows) + " cloud rows; at most 32 are expected");
  }
  if (color_rows != alpha_rows) {
    scan.add(rule, record,
             "WTHR.PNAM has " + std::to_string(color_rows) + " cloud rows but WTHR.JNAM has " +
                 std::to_string(alpha_rows));
  }
}

// RACE carries MNAM in vanilla but its schema row does not list it; placed projectiles share the REFR layout.
bool takes_map_name(Signature record) {
  if (record == sig("RACE") || is_placed_reference_signature(record))
    return true;
  const auto constraint = schema::record_authoring_constraint(record);
  if (!constraint)
    return true;
  for (const auto& rule : schema::authoring_subrecords(*constraint)) {
    if (rule.signature == sig("MNAM"))
      return true;
  }
  return false;
}

void check_map_names(Scan& scan, const Record& record) {
  const auto signature = record.header.signature;
  for (const auto data : payloads(record, sig("MNAM"))) {
    if (!takes_map_name(signature)) {
      scan.add({"MNAM_UNEXPECTED", "warning", "vanilla: MNAM is on 24 record types, none of them this one"}, record,
               signature.to_string() + " does not use an MNAM subrecord");
    } else if (data.size() == k_distant_lod_size && signature != sig("STAT")) {
      scan.add({"MNAM_DISTANT_LOD", "warning", "vanilla: all 3947 MNAM of 1040 bytes are on STAT"}, record,
               "MNAM is a 1040-byte distant LOD table, which only STAT holds");
    }
  }
}

struct ImageArray {
  Signature sub;
  std::size_t stride;
  // Offset of the row count in DNAM.
  std::size_t count_at;
  bool required;
  bool stored_as_rows;
};

std::vector<ImageArray> image_arrays() {
  std::vector<ImageArray> arrays{
      {sig("TNAM"), 20, 176, true, true},  {sig("BNAM"), 8, 180, false, false}, {sig("VNAM"), 8, 184, false, false},
      {sig("RNAM"), 8, 188, true, true},   {sig("SNAM"), 8, 192, true, true},   {sig("UNAM"), 8, 196, true, true},
      {sig("WNAM"), 8, 212, true, true},   {sig("XNAM"), 8, 216, true, true},   {sig("YNAM"), 8, 220, true, true},
      {sig("NAM1"), 8, 228, true, true},   {sig("NAM2"), 8, 232, true, true},   {sig("NAM3"), 20, 236, true, true},
      {sig("NAM4"), 8, 240, false, false}, {sig("NAM5"), 8, 244, false, true},  {sig("NAM6"), 8, 248, false, true}};
  const auto add_curves = [&](unsigned first, std::size_t count_at) {
    for (unsigned code = first; code < first + 0x15u; ++code) {
      const std::string name{static_cast<char>(code), 'I', 'A', 'D'};
      arrays.push_back({Signature::from_string(name), 8, count_at + (code - first) * 8, true, true});
    }
  };
  add_curves(0x00u, 8);
  add_curves(0x40u, 12);
  return arrays;
}

void check_image_space(Scan& scan, const Record& record) {
  static const auto arrays = image_arrays();
  const auto headers = payloads(record, sig("DNAM"));
  for (const auto& array : arrays) {
    if (array.stored_as_rows) {
      check_field(scan, record,
                  {k_imad, array.sub, k_any, array.stride, array.required ? Need::at_least_once : Need::optional,
                   k_any_version, "vanilla: all 269 IMAD keep this"});
    }
    if (headers.size() != 1 || headers.front().size() < array.count_at + 4)
      continue;
    std::size_t rows = 0;
    bool whole = true;
    const auto found = payloads(record, array.sub);
    for (const auto data : found) {
      whole = whole && !data.empty() && data.size() % array.stride == 0;
      rows += data.size() / array.stride;
    }
    if (!whole) {
      scan.add({"ARRAY_COUNT_MISMATCH", "warning", "vanilla: 15229 of 15229 IMAD.DNAM row counts match"}, record,
               "IMAD." + name_of(array.sub) + " contains an incomplete or empty row");
      continue;
    }
    const auto declared = u32_at(headers.front(), array.count_at);
    if (declared == rows)
      continue;
    scan.add({"ARRAY_COUNT_MISMATCH", "warning", "vanilla: 15229 of 15229 IMAD.DNAM row counts match"}, record,
             "IMAD.DNAM counts " + std::to_string(declared) + " rows for " + name_of(array.sub) +
                 " but the array has " + std::to_string(rows));
  }
}

}  // namespace

void check_layout(Scan& scan, const Record& record) {
  const auto signature = record.header.signature;
  for (const auto& field : k_fields) {
    if (field.record == signature)
      check_field(scan, record, field);
  }
  if (signature == k_efsh)
    check_effect_icon(scan, record);
  if (signature == k_wthr)
    check_weather_tables(scan, record);
  if (signature == k_imad)
    check_image_space(scan, record);
  check_map_names(scan, record);
}

}  // namespace fo4::checks::hazards
