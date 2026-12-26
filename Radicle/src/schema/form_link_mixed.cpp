#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/proj_expl_hazd_sizes.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <span>
#include "fo4/binary/raw.hpp"

namespace fo4 {

using fo4::binary::checked::read_u16;
using fo4::binary::checked::read_u32;

bool consume_counted_fixed(std::span<const std::byte> data,
                           std::size_t& cursor,
                           std::size_t element_size,
                           auto&& visit_element) {
  if (cursor > data.size() || data.size() - cursor < 4 || element_size == 0) {
    return false;
  }
  const auto count = static_cast<std::size_t>(read_u32(data, cursor));
  cursor += 4;
  if (count > (data.size() - cursor) / element_size) return false;
  for (std::size_t index = 0; index < count; ++index) {
    visit_element(cursor + index * element_size);
  }
  cursor += count * element_size;
  return true;
}

std::optional<std::vector<std::size_t>> nvnm_formid_offsets(
    std::span<const std::byte> data) {
  if (data.size() < 16) return std::nullopt;

  std::vector<std::size_t> offsets;
  offsets.push_back(8);
  if (read_u32(data, 8) == 0) offsets.push_back(12);

  std::size_t cursor = 16;
  const auto skip = [](std::size_t) {};
  if (!consume_counted_fixed(data, cursor, 12, skip)) return std::nullopt;
  if (!consume_counted_fixed(data, cursor, 21, skip)) return std::nullopt;
  if (!consume_counted_fixed(data, cursor, 11, [&](std::size_t base) {
        offsets.push_back(base + 4);
      })) {
    return std::nullopt;
  }
  if (!consume_counted_fixed(data, cursor, 10, [&](std::size_t base) {
        offsets.push_back(base + 6);
      })) {
    return std::nullopt;
  }
  if (!consume_counted_fixed(data, cursor, 8, skip)) return std::nullopt;
  if (!consume_counted_fixed(data, cursor, 4, skip)) return std::nullopt;
  if (!consume_counted_fixed(data, cursor, 18, skip)) return std::nullopt;

  if (cursor > data.size() || data.size() - cursor < 36) return std::nullopt;
  const auto divisor = static_cast<std::size_t>(read_u32(data, cursor));
  if (divisor > 12) return std::nullopt;
  cursor += 36;

  const auto cell_count = divisor * divisor;
  for (std::size_t cell = 0; cell < cell_count; ++cell) {
    if (!consume_counted_fixed(data, cursor, 2, skip)) return std::nullopt;
  }
  if (cursor != data.size()) return std::nullopt;
  return offsets;
}

std::optional<std::vector<std::size_t>> nvmi_formid_offsets(
    std::span<const std::byte> data) {
  if (data.size() < 24) return std::nullopt;

  std::vector<std::size_t> offsets{0};
  std::size_t cursor = 24;
  if (!consume_counted_fixed(data, cursor, 4, [&](std::size_t base) {
        offsets.push_back(base);
      })) {
    return std::nullopt;
  }
  if (!consume_counted_fixed(data, cursor, 4, [&](std::size_t base) {
        offsets.push_back(base);
      })) {
    return std::nullopt;
  }
  if (!consume_counted_fixed(data, cursor, 8, [&](std::size_t base) {
        offsets.push_back(base + 4);
      })) {
    return std::nullopt;
  }

  if (cursor >= data.size()) return std::nullopt;
  const auto has_island = std::to_integer<std::uint8_t>(data[cursor++]);
  if (has_island > 1) return std::nullopt;
  if (has_island != 0) {
    if (cursor > data.size() || data.size() - cursor < 24) return std::nullopt;
    cursor += 24;
    const auto skip = [](std::size_t) {};
    if (!consume_counted_fixed(data, cursor, 6, skip)) return std::nullopt;
    if (!consume_counted_fixed(data, cursor, 12, skip)) return std::nullopt;
  }

  if (cursor > data.size() || data.size() - cursor != 12) return std::nullopt;
  offsets.push_back(cursor + 4);
  if (read_u32(data, cursor + 4) == 0) offsets.push_back(cursor + 8);
  cursor += 12;
  if (cursor != data.size()) return std::nullopt;
  return offsets;
}

std::optional<std::vector<std::size_t>> nvpp_formid_offsets(
    std::span<const std::byte> data) {
  std::vector<std::size_t> offsets;
  if (data.size() < 4) return std::nullopt;

  std::size_t cursor = 0;
  const auto path_count = static_cast<std::size_t>(read_u32(data, cursor));
  cursor += 4;
  if (path_count > (data.size() - cursor) / 4) return std::nullopt;
  for (std::size_t path = 0; path < path_count; ++path) {
    if (!consume_counted_fixed(data, cursor, 4, [&](std::size_t base) {
          offsets.push_back(base);
        })) {
      return std::nullopt;
    }
  }

  if (!consume_counted_fixed(data, cursor, 8, [&](std::size_t base) {
        offsets.push_back(base);
      })) {
    return std::nullopt;
  }
  if (cursor != data.size()) return std::nullopt;
  return offsets;
}

std::optional<std::vector<std::size_t>> mnam_formid_offsets(
    std::span<const std::byte> data) {
  std::vector<std::size_t> offsets;
  std::size_t cursor = 0;
  while (cursor < data.size()) {
    if (data.size() - cursor < 6) return std::nullopt;
    offsets.push_back(cursor);
    cursor += 4;
    const auto triangle_count = static_cast<std::size_t>(read_u16(data, cursor));
    cursor += 2;
    if (triangle_count > (data.size() - cursor) / 2) return std::nullopt;
    cursor += triangle_count * 2;
  }
  return offsets;
}

std::optional<std::vector<std::size_t>> navmesh_mixed_formid_offsets(
    const Record& record, const Subrecord& sub) {
  if (record.header.signature == sig_navm && sub.signature == sig_nvnm) {
    if (record.header.form_version < 128 || sub.data.size() < 4 || read_u32(sub.data, 0) != 15) {
      return std::nullopt;
    }
    return nvnm_formid_offsets(sub.data);
  }
  if (record.header.signature == sig_navm && sub.signature == sig_mnam) {
    return mnam_formid_offsets(sub.data);
  }
  if (record.header.signature == sig_navi && sub.signature == sig_nvmi) {
    return nvmi_formid_offsets(sub.data);
  }
  if (record.header.signature == sig_navi && sub.signature == sig_nvpp) {
    return nvpp_formid_offsets(sub.data);
  }
  if (record.header.signature == sig_navi && sub.signature == sig_nvsi) {
    if (sub.data.size() % 4 != 0) return std::nullopt;
    std::vector<std::size_t> offsets;
    offsets.reserve(sub.data.size() / 4);
    for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) {
      offsets.push_back(offset);
    }
    return offsets;
  }
  return std::vector<std::size_t>{};
}

bool is_navmesh_mixed_payload(const Record& record, const Subrecord& sub) {
  return (record.header.signature == sig_navm &&
          (sub.signature == sig_nvnm || sub.signature == sig_mnam)) ||
         (record.header.signature == sig_navi &&
          (sub.signature == sig_nvmi || sub.signature == sig_nvpp || sub.signature == sig_nvsi));
}

std::optional<std::vector<std::size_t>> perk_formid_offsets(const Record& record,
                                                           const Subrecord& sub) {
  if (record.header.signature != sig_perk) return std::nullopt;
  if (sub.signature != sig_epfd && sub.signature != sig_data) return std::nullopt;

  int function_type = -1;
  const Subrecord* prke = nullptr;
  const Subrecord* effect_data = nullptr;
  for (const auto& candidate : record.subrecords) {
    if (candidate.signature == sig_epft && !candidate.data.empty()) {
      function_type = std::to_integer<int>(candidate.data.front());
    } else if (candidate.signature == sig_prke) {
      prke = &candidate;
      effect_data = nullptr;
      function_type = -1;
    } else if (candidate.signature == sig_data && prke != nullptr && effect_data == nullptr) {
      effect_data = &candidate;
    }
    if (&candidate == &sub) break;
  }
  const int effect_type = prke != nullptr && !prke->data.empty()
                              ? std::to_integer<int>(prke->data.front())
                              : -1;
  const auto size = sub.data.size();

  if (sub.signature == sig_data) {
    const bool quest_stage = effect_type == 0 && size == 6;
    const bool ability = effect_type == 1 && size == 4;
    if (effect_data != &sub || !(quest_stage || ability)) return std::nullopt;
    return std::vector<std::size_t>{0};
  }

  const bool actor_value_formid = size >= 8 && function_type == 8;
  const bool epft_formid =
      size == 4 && (function_type == 3 || function_type == 4 || function_type == 5);
  if (!actor_value_formid && !epft_formid) return std::nullopt;
  return std::vector<std::size_t>{0};
}
std::optional<std::vector<std::size_t>> struct_payload_formid_offsets(const Record& record,
                                                                     const Subrecord& sub,
                                                                     bool strict_remap) {
  const auto signature = record.header.signature;
  const auto size = sub.data.size();
  auto malformed = [&]() -> std::optional<std::vector<std::size_t>> {
    if (strict_remap) throw FormIdError("cannot safely remap malformed structured payload");
    return std::vector<std::size_t>{};
  };
  auto within = [&](std::initializer_list<std::size_t> slots) {
    std::vector<std::size_t> offsets;
    for (const auto offset : slots) {
      if (offset + 4 <= size) offsets.push_back(offset);
    }
    return offsets;
  };

  if (signature == sig_expl && sub.signature == sig_data) {
    if (size != 52 && size != 56 && size != 60 && size != 64 &&
        size != schema::k_expl_data_size) {
      return malformed();
    }
    return within({0, 4, 8, 12, 16, 20});
  }
  if (signature == sig_proj && sub.signature == sig_dnam) {
    if (size != schema::k_proj_dnam_size) return malformed();
    return within({16, 20, 32, 36, 52, 56, 60, 80, 84, 89});
  }
  if (signature == sig_hazd && sub.signature == sig_dnam) {
    if (size != schema::k_hazd_dnam_size) return malformed();
    return within({24, 28, 32, 36});
  }
  return std::nullopt;
}

std::optional<std::vector<std::size_t>> obts_formid_offsets(const Subrecord& sub, std::uint16_t form_version) {
  const std::size_t header = form_version < 91 ? 0x10 : 0x12;
  if (sub.data.size() < header) return std::nullopt;

  const auto includes = read_u32(sub.data, 0x00);
  const auto properties = read_u32(sub.data, 0x04);
  const auto keywords = std::to_integer<std::uint8_t>(sub.data[0x0F]);

  const auto expected = header + std::size_t{keywords} * 4 +
                        std::size_t{includes} * 7 + std::size_t{properties} * 24;
  if (expected != sub.data.size()) return std::nullopt;

  std::vector<std::size_t> offsets;
  offsets.reserve(std::size_t{keywords} + includes);
  for (std::uint8_t i = 0; i < keywords; ++i) offsets.push_back(0x10 + std::size_t{i} * 4);
  const auto include_base = header + std::size_t{keywords} * 4;
  for (std::uint32_t i = 0; i < includes; ++i) {
    offsets.push_back(include_base + std::size_t{i} * 7);
  }
  const auto property_base = include_base + std::size_t{includes} * 7;
  for (std::uint32_t i = 0; i < properties; ++i) {
    const auto row = property_base + std::size_t{i} * 24;
    const auto value_type = std::to_integer<std::uint8_t>(sub.data[row]);
    if (value_type == 4 || value_type == 6) offsets.push_back(row + 12);
  }
  return offsets;
}

std::optional<std::vector<std::size_t>> packed_formid_array_offsets(const Record& record,
                                                                   const Subrecord& sub,
                                                                   bool strict_remap) {
  const auto rec = record.header.signature;
  const auto sig = sub.signature;
  if (!((rec == sig_omod && (sig == sig_mnam || sig == sig_fnam)) ||
        (rec == sig_equp && sig == sig_pnam) || (rec == sig_musc && sig == sig_tnam) ||
        ((rec == sig_fstp || rec == sig_fsts) && sig == sig_data) ||
        (rec == sig_otft && sig == sig_inam) || (rec == sig_coll && sig == sig_cnam) ||
        (rec == sig_race && sig == sig_hclf) || (rec == sig_cell && sig == sig_xclr) ||
        (rec == sig_cobj && sig == sig_fnam) || (rec == sig_armo && sig == sig_modl) ||
        (rec == sig_arma && sig == sig_modl) || (rec == sig_npc_ && sig == sig_tpta) ||
        (rec == sig_ovis && sig == sig_indx))) {
    return std::nullopt;
  }
  if (sub.data.size() % 4 != 0) {
    if (strict_remap) {
      throw FormIdError("cannot safely remap malformed packed FormID array " + rec.to_string() +
                        " " + sig.to_string());
    }
    return std::vector<std::size_t>{};
  }
  std::vector<std::size_t> offsets;
  offsets.reserve(sub.data.size() / 4);
  for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) {
    offsets.push_back(offset);
  }
  return offsets;
}

bool is_placed_reference_signature(Signature signature) noexcept {
  for (const auto* text : {"REFR", "ACHR", "PGRE", "PHZD", "PMIS", "PARW", "PBAR", "PBEA", "PCON", "PFLA"}) {
    if (signature == Signature::from_string(text)) return true;
  }
  return false;
}

std::optional<std::vector<std::size_t>> fixed_stride_formid_offsets(
    const Subrecord& sub, std::uint16_t form_version, std::span<const FixedStrideLayout> layouts,
    bool strict_remap) {
  for (const auto& layout : layouts) {
    if (sub.signature != Signature::from_string(layout.signature) ||
        form_version < layout.min_form_version) {
      continue;
    }
    const auto size = sub.data.size();
    const bool valid = layout.exact ? size == layout.stride || (layout.short_size != 0 && size == layout.short_size)
                                    : size % layout.stride == 0;
    if (!valid) {
      if (strict_remap) {
        throw FormIdError("cannot safely remap malformed " + sub.signature.to_string() + " payload");
      }
      return std::vector<std::size_t>{};
    }
    std::vector<std::size_t> offsets;
    for (std::size_t base = 0; base < sub.data.size(); base += layout.stride) {
      for (const auto slot : layout.slots) {
        if (base + slot + 4 <= size) offsets.push_back(base + slot);
      }
    }
    return offsets;
  }
  return std::nullopt;
}

const FixedStrideLayout k_placed_reference_layouts[] = {
    {"XPOD", 8, {0, 4}, false, 0},
    {"XORD", 4, {0}, false, 0},
    {"XLRT", 4, {0}, false, 0},
    {"XPWR", 8, {0}, true, 4},
    {"XAPR", 8, {0}, true, 0},
    {"XPLK", 8, {0}, true, 4},
    {"XWPN", 12, {0, 4, 8}, true, 0},
};

constexpr std::uint16_t k_damage_curve_form_version = 152;

const FixedStrideLayout k_repeated_struct_layouts[] = {
    {"PRPS", 8, {0}, false, 0},
    {"DAMC", 8, {0}, false, 0},
    {"DAMA", 12, {0, 8}, false, 0, k_damage_curve_form_version},
    {"DAMA", 8, {0}, false, 0},
};

std::optional<std::vector<std::size_t>> placed_reference_formid_offsets(const Record& record,
                                                                       const Subrecord& sub,
                                                                       bool strict_remap) {
  if (!is_placed_reference_signature(record.header.signature)) return std::nullopt;
  return fixed_stride_formid_offsets(sub, record.header.form_version, k_placed_reference_layouts,
                                     strict_remap);
}

const FixedStrideLayout k_faction_layouts[] = {
    {"XNAM", 12, {0}, true, 0},
};

std::optional<std::vector<std::size_t>> faction_plvd_formid_offsets(const Subrecord& sub,
                                                                   bool strict_remap) {
  const auto size = sub.data.size();
  if (size != 12 && size != 16) {
    if (strict_remap) throw FormIdError("cannot safely remap malformed FACT PLVD payload");
    return std::vector<std::size_t>{};
  }
  const auto type = read_u32(sub.data, 0);
  const bool form_id = type == 0 || type == 1 || type == 4 || type == 6;
  return form_id ? std::vector<std::size_t>{4} : std::vector<std::size_t>{};
}

std::optional<std::vector<std::size_t>> faction_formid_offsets(const Record& record,
                                                              const Subrecord& sub,
                                                              bool strict_remap) {
  if (record.header.signature != Signature::from_string("FACT")) return std::nullopt;
  if (sub.signature == sig_plvd) return faction_plvd_formid_offsets(sub, strict_remap);
  return fixed_stride_formid_offsets(sub, record.header.form_version, k_faction_layouts,
                                     strict_remap);
}

const FixedStrideLayout k_npc_layouts[] = {
    {"SNAM", 5, {0}, true, 0},
    {"PRKR", 5, {0}, true, 0},
};

std::optional<std::vector<std::size_t>> npc_formid_offsets(const Record& record,
                                                          const Subrecord& sub,
                                                          bool strict_remap) {
  if (record.header.signature != Signature::from_string("NPC_")) return std::nullopt;
  return fixed_stride_formid_offsets(sub, record.header.form_version, k_npc_layouts, strict_remap);
}

const FixedStrideLayout k_leveled_list_layouts[] = {
    {"LLKC", 8, {0}, false, 0},
};

std::optional<std::vector<std::size_t>> leveled_list_formid_offsets(const Record& record,
                                                                   const Subrecord& sub,
                                                                   bool strict_remap) {
  const auto signature = record.header.signature;
  if (signature != Signature::from_string("LVLI") && signature != Signature::from_string("LVLN")) {
    return std::nullopt;
  }
  return fixed_stride_formid_offsets(sub, record.header.form_version, k_leveled_list_layouts,
                                     strict_remap);
}

const FixedStrideLayout k_weapon_layouts[] = {
    {"DNAM", 132, {0, 40, 44, 73, 77, 81, 85, 89, 93, 97, 101}, true, 0},
    {"FNAM", 41, {29}, true, 0, 126},
    {"FNAM", 33, {29}, true, 0, 102},
    {"FNAM", 29, {25}, true, 0, 85},
    {"FNAM", 25, {21}, true, 0, 80},
    {"FNAM", 21, {}, true, 0},
    {"CRDT", 12, {8}, true, 0, 117},
    {"CRDT", 10, {6}, true, 0, 46},
    {"CRDT", 16, {12}, true, 0},
};

std::optional<std::vector<std::size_t>> weapon_formid_offsets(const Record& record,
                                                             const Subrecord& sub,
                                                             bool strict_remap) {
  if (record.header.signature != Signature::from_string("WEAP")) return std::nullopt;
  if (sub.signature == sig_dnam && record.header.form_version < 123) {
    if (record.header.form_version >= 87 && sub.data.size() >= 101) {
      return std::vector<std::size_t>{0, 40, 44, 73, 77, 81, 85, 89, 93, 97};
    }
    if (strict_remap) throw FormIdError("cannot safely remap WEAP DNAM of this form version");
    return sub.data.size() >= 4 ? std::vector<std::size_t>{0} : std::vector<std::size_t>{};
  }
  return fixed_stride_formid_offsets(sub, record.header.form_version, k_weapon_layouts,
                                     strict_remap);
}

struct RecordStrideLayout {
  const char* record;
  FixedStrideLayout layout;
};

const RecordStrideLayout k_record_stride_layouts[] = {
    {"KSSM", {"RNAM", 8, {4}, false, 0}},
    {"MGEF", {"SNDD", 8, {4}, false, 0}},
    {"SCSN", {"CNAM", 8, {0}, false, 0}},
    {"COBJ", {"FVPA", 8, {0}, false, 0}},
    {"MISC", {"CVPA", 8, {0}, false, 0}},
    {"FURN", {"SNAM", 24, {16}, false, 0, 125}},
    {"FURN", {"SNAM", 20, {16}, false, 0}},
    {"TERM", {"SNAM", 24, {16}, false, 0, 125}},
    {"TERM", {"SNAM", 20, {16}, false, 0}},
    {"ALCH", {"ENIT", 20, {8, 16}, true, 0}},
    {"DMGT", {"DNAM", 8, {0, 4}, false, 0, 78}},
    {"DMGT", {"DNAM", 4, {}, false, 0}},
    {"RACE", {"RBPC", 4, {0}, false, 0, 78}},
    {"EFSH", {"DNAM", 157, {108}, true, 0, 106}},
    {"EFSH", {"DNAM", 395, {241, 305}, true, 0}},
};

std::optional<std::vector<std::size_t>> record_stride_form_id_offsets(const Record& record,
                                                                    const Subrecord& sub,
                                                                    bool strict_remap) {
  for (const auto& entry : k_record_stride_layouts) {
    if (record.header.signature != Signature::from_string(entry.record)) continue;
    auto offsets = fixed_stride_formid_offsets(
        sub, record.header.form_version,
        std::span<const FixedStrideLayout>(&entry.layout, 1), strict_remap);
    if (offsets) return offsets;
  }
  return std::nullopt;
}

std::optional<std::vector<std::size_t>> book_teaches_formid_offsets(const Record& record,
                                                                   const Subrecord& sub,
                                                                   bool strict_remap) {
  if (record.header.signature != sig_book || sub.signature != sig_dnam) return std::nullopt;
  if (sub.data.size() != 13) {
    if (strict_remap) throw FormIdError("cannot safely remap malformed BOOK DNAM payload");
    return std::vector<std::size_t>{};
  }
  const auto flags = std::to_integer<std::uint8_t>(sub.data[0]);
  const bool form_id = (flags & 0x15) != 0;
  return form_id ? std::vector<std::size_t>{1} : std::vector<std::size_t>{};
}

std::optional<std::vector<std::size_t>> omod_data_layout_offsets(const Subrecord& sub,
                                                                std::uint16_t form_version) {
  const auto& data = sub.data;
  const auto layout = omod_data_layout(form_version);
  std::size_t cursor = layout.attach_point + 4;
  if (data.size() < cursor) return std::nullopt;

  const auto includes = layout.counts ? read_u32(data, *layout.counts) : 0u;
  const auto properties = layout.counts ? read_u32(data, *layout.counts + 4) : 0u;
  std::vector<std::size_t> offsets{layout.attach_point};
  const auto keyword = [&](std::size_t base) { offsets.push_back(base); };
  if (!consume_counted_fixed(data, cursor, 4, keyword)) return std::nullopt;
  if (form_version >= 57 && !consume_counted_fixed(data, cursor, 8, keyword)) return std::nullopt;
  const std::size_t include_size = form_version > 48 ? 7 : 4;
  const std::size_t property_size = form_version >= 88 ? 24 : 20;
  if (cursor > data.size() || (data.size() - cursor) / include_size < includes) return std::nullopt;
  for (std::size_t include = 0; include < includes; ++include) {
    offsets.push_back(cursor + include * include_size);
  }
  cursor += std::size_t{includes} * include_size;
  if (cursor > data.size() || data.size() - cursor != std::size_t{properties} * property_size) {
    return std::nullopt;
  }
  for (std::size_t row = cursor; row < data.size(); row += property_size) {
    const auto value_type = std::to_integer<std::uint8_t>(data[row]);
    if (value_type == 4 || value_type == 6) offsets.push_back(row + 12);
  }
  return offsets;
}

std::optional<std::vector<std::size_t>> omod_data_formid_offsets(const Record& record,
                                                                const Subrecord& sub,
                                                                bool strict_remap) {
  if (record.header.signature != sig_omod || sub.signature != sig_data) return std::nullopt;
  if (auto offsets = omod_data_layout_offsets(sub, record.header.form_version)) return offsets;
  if (strict_remap) throw FormIdError("cannot safely remap malformed OMOD DATA payload");
  return std::vector<std::size_t>{};
}

bool mgef_assoc_item_is_formid(std::uint32_t archetype) {
  switch (archetype) {
    case 12: case 17: case 18: case 25: case 34: case 35:
    case 36: case 39: case 40: case 45: case 46:
      return true;
    default:
      return false;
  }
}

std::optional<std::vector<std::size_t>> mgef_assoc_item_formid_offsets(const Record& record,
                                                                      const Subrecord& sub) {
  if (record.header.signature != sig_mgef || sub.signature != sig_data || sub.data.size() != 152) {
    return std::nullopt;
  }
  if (!mgef_assoc_item_is_formid(read_u32(sub.data, 64))) return std::vector<std::size_t>{};
  return std::vector<std::size_t>{8};
}

std::optional<std::vector<std::size_t>> mixed_formid_offsets(const Record& record,
                                                            const Subrecord& sub,
                                                            bool strict_remap) {
  if (auto behavior = behavior_formid_offsets(record, sub, strict_remap)) return behavior;
  if (auto book = book_teaches_formid_offsets(record, sub, strict_remap)) return book;
  if (auto omod = omod_data_formid_offsets(record, sub, strict_remap)) return omod;
  if (auto perk = perk_formid_offsets(record, sub)) return perk;
  if (auto packed = packed_formid_array_offsets(record, sub, strict_remap)) return packed;
  if (auto repeated = fixed_stride_formid_offsets(sub, record.header.form_version,
                                                  k_repeated_struct_layouts, strict_remap)) {
    return repeated;
  }
  if (auto record_stride = record_stride_form_id_offsets(record, sub, strict_remap)) {
    return record_stride;
  }
  if (auto faction = faction_formid_offsets(record, sub, strict_remap)) return faction;
  if (auto weapon = weapon_formid_offsets(record, sub, strict_remap)) return weapon;
  if (auto npc = npc_formid_offsets(record, sub, strict_remap)) return npc;
  if (auto leveled = leveled_list_formid_offsets(record, sub, strict_remap)) return leveled;
  if (auto records = record_struct_formid_offsets(record, sub, strict_remap)) return records;
  return placed_reference_formid_offsets(record, sub, strict_remap);
}

}

namespace fo4 {

OmodDataLayout omod_data_layout(std::uint16_t form_version) {
  OmodDataLayout layout;
  std::size_t cursor = form_version < 53 ? 4 : 0;
  if (form_version >= 48) {
    layout.counts = cursor;
    cursor += 8;
  }
  if (form_version < 52) cursor += 4;
  if (form_version >= 48) cursor += 2;
  if (form_version >= 63) {
    layout.form_type = cursor;
    cursor += 4;
  } else if (form_version >= 53) {
    cursor += 1;
  }
  if (form_version >= 90) layout.max_rank = cursor++;
  if (form_version >= 107) layout.level_tier = cursor++;
  layout.attach_point = cursor;
  return layout;
}

namespace {

std::optional<std::vector<std::size_t>> malformed(bool strict_remap, const char* message) {
  if (strict_remap) throw FormIdError(message);
  return std::vector<std::size_t>{};
}

struct RecordFixedLayout {
  const char* record;
  FixedStrideLayout layout;
};

const RecordFixedLayout k_record_fixed_layouts[] = {
    {"LCTN", {"ACPR", 12, {0, 4}, false, 0}},
    {"LCTN", {"LCPR", 12, {0, 4}, false, 0}},
    {"LCTN", {"RCPR", 4, {0}, false, 0}},
    {"LCTN", {"ACUN", 12, {0, 4, 8}, false, 0}},
    {"LCTN", {"LCUN", 12, {0, 4, 8}, false, 0}},
    {"LCTN", {"RCUN", 4, {0}, false, 0}},
    {"LCTN", {"ACSR", 16, {0, 4, 8}, false, 0}},
    {"LCTN", {"LCSR", 16, {0, 4, 8}, false, 0}},
    {"LCTN", {"RCSR", 4, {0}, false, 0}},
    {"LCTN", {"ACID", 4, {0}, false, 0}},
    {"LCTN", {"LCID", 4, {0}, false, 0}},
    {"LCTN", {"ACEP", 12, {0, 4}, false, 0}},
    {"LCTN", {"LCEP", 12, {0, 4}, false, 0}},
    {"BPTD", {"BPND", 101, {4, 8, 16, 20, 52, 56, 67, 79, 83, 87, 91}, true, 0}},
    {"CELL", {"XPRI", 4, {0}, false, 0}},
    {"IDLM", {"IDLA", 4, {0}, false, 0}},
    {"MUST", {"SNAM", 4, {0}, false, 0}},
    {"LAND", {"BTXT", 8, {0}, true, 0}},
    {"LAND", {"ATXT", 8, {0}, true, 0}},
    {"RACE", {"TTEC", 14, {0}, false, 0}},
    {"REGN", {"RDOT", 52, {0}, false, 0}},
    {"REGN", {"RDGS", 8, {0}, false, 0}},
    {"REGN", {"RDWT", 12, {0, 8}, false, 0}},
    {"REGN", {"RDSA", 12, {0}, false, 0}},
};

std::optional<std::vector<std::size_t>> record_fixed_layout_offsets(const Record& record,
                                                                   const Subrecord& sub,
                                                                   bool strict_remap) {
  for (const auto& entry : k_record_fixed_layouts) {
    if (record.header.signature != Signature::from_string(entry.record)) continue;
    if (auto offsets = fixed_stride_formid_offsets(
            sub, record.header.form_version,
            std::span<const FixedStrideLayout>(&entry.layout, 1), strict_remap)) {
      return offsets;
    }
  }
  return std::nullopt;
}

std::optional<std::vector<std::size_t>> worldspace_cells_offsets(const Record& record,
                                                                const Subrecord& sub,
                                                                bool strict_remap) {
  if (record.header.signature != sig_lctn) return std::nullopt;
  if (sub.signature != sig_acec && sub.signature != sig_lcec && sub.signature != sig_rcec) {
    return std::nullopt;
  }
  if (sub.data.size() < 4 || sub.data.size() % 4 != 0) {
    return malformed(strict_remap, "cannot safely remap malformed LCTN worldspace cell payload");
  }
  return std::vector<std::size_t>{0};
}

std::optional<std::vector<std::size_t>> combined_reference_offsets(const Record& record,
                                                                  const Subrecord& sub,
                                                                  bool strict_remap) {
  if (record.header.signature != sig_cell || sub.signature != sig_xcri) return std::nullopt;
  const auto size = sub.data.size();
  if (size < 8) return malformed(strict_remap, "cannot safely remap malformed CELL XCRI payload");
  const auto meshes = std::uint64_t{fo4::binary::raw::read_u32(sub.data, 0)};
  const auto reference_words = std::uint64_t{fo4::binary::raw::read_u32(sub.data, 4)};
  const std::size_t width = record.header.form_version >= 114 ? 2 : 1;
  if (reference_words % width != 0 || std::uint64_t{size - 8} != 4 * meshes + 4 * reference_words) {
    return malformed(strict_remap, "cannot safely remap malformed CELL XCRI payload");
  }
  const std::size_t first = 8 + 4 * static_cast<std::size_t>(meshes);
  std::vector<std::size_t> offsets;
  for (std::size_t reference = 0; reference < reference_words / width; ++reference) {
    offsets.push_back(first + 4 * width * reference);
  }
  return offsets;
}

std::optional<std::vector<std::size_t>> race_data_offsets(const Record& record,
                                                         const Subrecord& sub,
                                                         bool strict_remap) {
  if (record.header.signature != sig_race || sub.signature != sig_data) return std::nullopt;
  const auto version = record.header.form_version;
  const std::size_t attributes_end = (version >= 109 ? 32 : 16) + (version >= 124 ? 102 : 98) +
                                     (version < 89 ? 12 : 0);
  const std::size_t severable = attributes_end + 12;
  const std::size_t expected = version < 83 ? attributes_end
                                            : severable + 24 + (version >= 96 ? 18 : 0) +
                                                  (version >= 98 ? 4 : 0) + (version >= 101 ? 4 : 0) +
                                                  (version >= 118 ? 4 : 0);
  if (sub.data.size() != expected) {
    return malformed(strict_remap, "cannot safely remap malformed RACE DATA payload");
  }
  if (version < 83) return std::vector<std::size_t>{};
  std::vector<std::size_t> offsets{severable,      severable + 4,  severable + 8,
                                   severable + 12, severable + 16, severable + 20};
  std::size_t cursor = severable + 24;
  if (version >= 96) {
    offsets.push_back(cursor + 6);
    offsets.push_back(cursor + 10);
    offsets.push_back(cursor + 14);
    cursor += 18;
  }
  if (version >= 118) offsets.push_back(cursor);
  return offsets;
}

std::optional<std::vector<std::size_t>> stag_tnam_offsets(const Record& record,
                                                         const Subrecord& sub,
                                                         bool strict_remap) {
  if (record.header.signature != sig_stag || sub.signature != sig_tnam) return std::nullopt;
  if (sub.data.size() < 4) {
    return malformed(strict_remap, "cannot safely remap malformed STAG TNAM payload");
  }
  return std::vector<std::size_t>{0};
}

std::optional<std::vector<std::size_t>> transient_type_offsets(const Record& record,
                                                              const Subrecord& sub,
                                                              bool strict_remap) {
  if (record.header.signature != sig_tes4 || sub.signature != sig_tnam) return std::nullopt;
  const auto size = sub.data.size();
  if (size < 4 || size % 4 != 0) {
    return malformed(strict_remap, "cannot safely remap malformed TES4 TNAM payload");
  }
  std::vector<std::size_t> offsets;
  for (std::size_t offset = 4; offset < size; offset += 4) offsets.push_back(offset);
  return offsets;
}

std::optional<std::vector<std::size_t>> large_reference_offsets(const Record& record,
                                                               const Subrecord& sub,
                                                               bool strict_remap) {
  if (record.header.signature != sig_wrld || sub.signature != sig_rnam) return std::nullopt;
  const auto size = sub.data.size();
  if (size < 8) return malformed(strict_remap, "cannot safely remap malformed WRLD RNAM payload");
  const auto count = fo4::binary::raw::read_u32(sub.data, 4);
  if (std::uint64_t{size - 8} != std::uint64_t{8} * count) {
    return malformed(strict_remap, "cannot safely remap malformed WRLD RNAM payload");
  }
  std::vector<std::size_t> offsets;
  for (std::size_t reference = 0; reference < count; ++reference) {
    offsets.push_back(8 + 8 * reference);
  }
  return offsets;
}

std::optional<std::vector<std::size_t>> nvnm_outside_navm_offsets(const Record& record,
                                                                 const Subrecord& sub,
                                                                 bool strict_remap) {
  const auto signature = record.header.signature;
  if (sub.signature != sig_nvnm ||
      (signature != sig_acti && signature != sig_furn && signature != sig_stat)) {
    return std::nullopt;
  }
  if (record.header.form_version < 128 || sub.data.size() < 4 || fo4::binary::raw::read_u32(sub.data, 0) != 15) {
    return malformed(strict_remap, "cannot safely remap malformed NVNM payload");
  }
  auto offsets = nvnm_formid_offsets(sub.data);
  if (!offsets) return malformed(strict_remap, "cannot safely remap malformed NVNM payload");
  return offsets;
}

}

std::optional<std::vector<std::size_t>> record_struct_formid_offsets(const Record& record,
                                                                    const Subrecord& sub,
                                                                    bool strict_remap) {
  if (auto offsets = record_fixed_layout_offsets(record, sub, strict_remap)) return offsets;
  if (auto offsets = worldspace_cells_offsets(record, sub, strict_remap)) return offsets;
  if (auto offsets = combined_reference_offsets(record, sub, strict_remap)) return offsets;
  if (auto offsets = race_data_offsets(record, sub, strict_remap)) return offsets;
  if (auto offsets = stag_tnam_offsets(record, sub, strict_remap)) return offsets;
  if (auto offsets = transient_type_offsets(record, sub, strict_remap)) return offsets;
  if (auto offsets = large_reference_offsets(record, sub, strict_remap)) return offsets;
  return nvnm_outside_navm_offsets(record, sub, strict_remap);
}

}
