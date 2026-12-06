#include "scene_start_entries.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>
#include "fo4/schema/condition_scopes.hpp"
#include "fo4/core/signature.hpp"
#include <charconv>
#include <string_view>
#include <system_error>
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin_core/scene_layout.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include <algorithm>
#include <span>

namespace fo4::detail {
namespace {

Signature tag(const char* value) { return Signature::from_string(value); }

}

env::detail::SceneLayout checked_scene_layout(const Record& record) {
  if (record.header.signature != Signature::from_string("SCEN")) {
    throw schema::ScalarError("scene fields do not apply to " +
                              record.header.signature.to_string() + " records");
  }
  try {
    return env::detail::scene_layout(record.subrecords);
  } catch (const env::detail::SceneLayoutError& error) {
    throw schema::ScalarError("malformed scene " + error.tag.to_string() + ": " + error.what());
  }
}

std::optional<StartSceneLayout> start_scene_layout(const Record& record, std::size_t action) {
  const auto layout = checked_scene_layout(record);
  if (action >= layout.actions.size()) return std::nullopt;
  const auto& group = layout.actions[action];
  const auto& type_data = record.subrecords[group.open].data;
  if (type_data.size() != 2 || type_data[0] != std::byte{4} || type_data[1] != std::byte{0}) {
    return std::nullopt;
  }
  std::vector<std::pair<std::size_t, std::size_t>> entries;
  std::size_t marker = group.close;
  bool topic = false, greeting = false;
  for (std::size_t i = group.header_end; i < group.close;) {
    const auto& sub = record.subrecords[i];
    if (sub.signature == tag("STSC") && !topic && entries.empty() && !greeting && sub.data.size() == 4) {
      topic = true; ++i; continue;
    }
    if (sub.signature == tag("HTID") && !greeting && sub.data.empty()) {
      greeting = true; marker = i; ++i; continue;
    }
    if (sub.signature != tag("LCEP") || greeting || sub.data.size() != 4) {
      throw schema::FormLinkFieldError("unsupported Start Scene action payload");
    }
    const auto begin = i++;
    unsigned order = 0;
    bool condition = false, cis1 = false, cis2 = false;
    std::optional<std::uint32_t> condition_count;
    for (; i < group.close; ++i) {
      const auto& field = record.subrecords[i];
      if (field.signature == tag("LCEP") || field.signature == tag("HTID")) break;
      if (field.signature == tag("INTT") && order < 1 && field.data.size() == 2) order = 1;
      else if (field.signature == tag("SSPN") && order < 2 && !field.data.empty() && field.data.back() == std::byte{0}) order = 2;
      else if (field.signature == tag("CITC") && order < 3 && field.data.size() == 4) {
        order = 3;
        std::uint32_t count = 0;
        for (unsigned n = 0; n < 4; ++n) count |= std::to_integer<std::uint32_t>(field.data[n]) << (n * 8);
        condition_count = count;
      }
      else if (field.signature == tag("CTDA") && field.data.size() == 32) {
        order = 4; condition = true; cis1 = false; cis2 = false;
      } else if (field.signature == tag("CIS1") && condition && !cis1 && !cis2) cis1 = true;
      else if (field.signature == tag("CIS2") && condition && !cis2) cis2 = true;
      else throw schema::FormLinkFieldError("unsupported Start Scene entry payload");
    }
    try {
      const auto conditions = read_ctda_conditions_in(record, begin + 1, i);
      if (condition_count && *condition_count != conditions.size())
        throw schema::FormLinkFieldError("Start Scene condition count does not match");
    }
    catch (const CtdaMultipleListsError&) { throw schema::FormLinkFieldError("malformed Start Scene conditions"); }
    catch (const CtdaNotLosslessError&) { throw schema::FormLinkFieldError("malformed Start Scene conditions"); }
    entries.emplace_back(begin, i);
  }
  return StartSceneLayout{std::move(entries), marker};
}

std::optional<std::vector<std::pair<std::size_t, std::size_t>>> start_scene_entries(const Record& record, std::size_t action) {
  const auto parsed = start_scene_layout(record, action);
  if (!parsed) return std::nullopt;
  return parsed->entries;
}

}

namespace fo4::schema {
namespace {

char ascii_lower(char ch) {
  return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
  }
  return true;
}

bool is_whitespace(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' ||
         ch == '\f' || ch == '\v';
}

std::string_view trim_whitespace(std::string_view text) noexcept {
  while (!text.empty() && is_whitespace(text.front())) text.remove_prefix(1);
  while (!text.empty() && is_whitespace(text.back())) text.remove_suffix(1);
  return text;
}

bool parse_index(std::string_view text, std::size_t& value) noexcept {
  text = trim_whitespace(text);
  if (text.empty()) return false;
  const auto* begin = text.data();
  const auto* end = begin + text.size();
  const auto [ptr, error] = std::from_chars(begin, end, value, 10);
  return error == std::errc{} && ptr == end;
}

std::optional<ScopedConditionPath> parse_scoped_path(
    Signature record, std::string_view path) noexcept {
  const auto separator = path.find('.');
  if (separator == std::string_view::npos) return std::nullopt;
  const auto second = path.find('.', separator + 1);
  if (second != std::string_view::npos) {
    if (path.find('.', second + 1) != std::string_view::npos ||
        !iequals(trim_whitespace(path.substr(second + 1)), "Conditions")) return std::nullopt;
    const auto outer = trim_whitespace(path.substr(0, separator));
    const auto inner = trim_whitespace(path.substr(separator + 1, second - separator - 1));
    const auto outer_open = outer.find('['), outer_close = outer.find(']');
    const auto inner_open = inner.find('['), inner_close = inner.find(']');
    if (outer_open == std::string_view::npos || outer_close != outer.size() - 1 || outer_close <= outer_open ||
        inner_open == std::string_view::npos || inner_close != inner.size() - 1 || inner_close <= inner_open)
      return std::nullopt;
    std::size_t outer_index = 0, inner_index = 0;
    if (!parse_index(outer.substr(outer_open + 1, outer_close - outer_open - 1), outer_index) ||
        !parse_index(inner.substr(inner_open + 1, inner_close - inner_open - 1), inner_index)) return std::nullopt;
    for (const auto& descriptor : generated_condition_scopes()) {
      if (descriptor.kind == ConditionScopeKind::scene_start_scene_conditions && descriptor.record == record &&
          iequals(outer.substr(0, outer_open), descriptor.container) &&
          iequals(inner.substr(0, inner_open), descriptor.member))
        return ScopedConditionPath{descriptor, outer_index, inner_index};
    }
    return std::nullopt;
  }
  const auto container_path = trim_whitespace(path.substr(0, separator));
  const auto member_path = trim_whitespace(path.substr(separator + 1));
  const auto open = container_path.find('[');
  if (open == std::string_view::npos) return std::nullopt;
  const auto close = container_path.find(']', open + 1);
  if (close == std::string_view::npos || close + 1 != container_path.size()) {
    return std::nullopt;
  }

  for (const auto& descriptor : generated_condition_scopes()) {
    if (descriptor.record != record || descriptor.kind == ConditionScopeKind::scene_start_scene_conditions) continue;
    if (!iequals(container_path.substr(0, open), descriptor.container)) continue;

    std::size_t container_index = 0;
    if (!parse_index(container_path.substr(open + 1, close - open - 1),
                     container_index)) {
      continue;
    }
    if (!iequals(member_path, descriptor.member)) continue;
    return ScopedConditionPath{descriptor, container_index, std::nullopt};
  }
  return std::nullopt;
}

}

std::optional<ScopedConditionPath> scoped_condition_path(
    Signature record, std::string_view path) noexcept {
  return parse_scoped_path(record, path);
}

}

namespace fo4::schema {
namespace {

constexpr Signature sig_mesg = Signature::from_string("MESG");

constexpr Signature k_package_branch_members[] = {
    sig_citc, sig_ctda, sig_cis1, sig_cis2, Signature::from_string("PRCB"),
    Signature::from_string("PNAM"), Signature::from_string("FNAM"),
    Signature::from_string("PKC2"), Signature::from_string("PFO2"),
    Signature::from_string("PFOR"),
};

constexpr Signature k_quest_target_members[] = {
    sig_citc, sig_ctda, sig_cis1, sig_cis2,
};

constexpr Signature k_pack_root_successors[] = {
    Signature::from_string("IDLF"), Signature::from_string("IDLC"),
    Signature::from_string("IDLT"), Signature::from_string("IDLA"),
    Signature::from_string("IDLB"), Signature::from_string("CNAM"),
    Signature::from_string("QNAM"), Signature::from_string("PKCU"),
};

constexpr Signature k_info_root_successors[] = {
    Signature::from_string("RNAM"), Signature::from_string("ANAM"),
    Signature::from_string("TSCE"), Signature::from_string("INTV"),
    Signature::from_string("ALFA"), Signature::from_string("ONAM"),
    Signature::from_string("GREE"), Signature::from_string("TIQS"),
    Signature::from_string("NAM0"), Signature::from_string("INCC"),
    Signature::from_string("MODQ"), Signature::from_string("INAM"),
};

constexpr Signature k_mesg_root_successors[] = {
    sig_itxt,
};

constexpr Signature k_perk_root_successors[] = {
    Signature::from_string("DATA"), Signature::from_string("SNAM"),
    Signature::from_string("NNAM"), Signature::from_string("FNAM"),
    Signature::from_string("PRKE"),
};

constexpr Signature k_qust_root_successors[] = {
    sig_next,
};

constexpr Signature k_acti_root_successors[] = {
    Signature::from_string("NVNM"),
};

constexpr Signature k_cams_root_successors[] = {
    Signature::from_string("DATA"), Signature::from_string("MNAM"),
};

constexpr Signature k_cobj_root_successors[] = {
    Signature::from_string("CNAM"), Signature::from_string("BNAM"),
    Signature::from_string("NAM1"), Signature::from_string("NAM2"),
    Signature::from_string("NAM3"), Signature::from_string("ANAM"),
    Signature::from_string("FNAM"), Signature::from_string("INTV"),
};

constexpr Signature k_cpth_root_successors[] = {
    Signature::from_string("ANAM"), Signature::from_string("DATA"),
    Signature::from_string("SNAM"),
};

constexpr Signature k_furn_root_successors[] = {
    Signature::from_string("COCT"), Signature::from_string("CNTO"),
    Signature::from_string("MNAM"), Signature::from_string("WBDT"),
    Signature::from_string("NAM1"), Signature::from_string("ENAM"),
    Signature::from_string("FNPR"), Signature::from_string("XMRK"),
    Signature::from_string("SNAM"), Signature::from_string("APPR"),
    Signature::from_string("OBTE"), Signature::from_string("NVNM"),
};

constexpr Signature k_idle_root_successors[] = {
    Signature::from_string("DNAM"), Signature::from_string("ENAM"),
    Signature::from_string("ANAM"), Signature::from_string("DATA"),
    Signature::from_string("GNAM"),
};

constexpr Signature k_lscr_root_successors[] = {
    Signature::from_string("NNAM"), Signature::from_string("TNAM"),
    Signature::from_string("ONAM"), Signature::from_string("ZNAM"),
    Signature::from_string("MOD2"),
};

constexpr Signature k_must_root_successors[] = {
    Signature::from_string("SNAM"),
};

constexpr Signature k_scen_root_successors[] = {
    Signature::from_string("SCQS"), Signature::from_string("NNAM"),
    Signature::from_string("TNAM"), Signature::from_string("XNAM"),
};

constexpr Signature k_smbn_root_successors[] = {
    Signature::from_string("DNAM"), Signature::from_string("XNAM"),
};

constexpr Signature k_smen_root_successors[] = {
    Signature::from_string("DNAM"), Signature::from_string("XNAM"),
    Signature::from_string("ENAM"),
};

constexpr Signature k_smqn_root_successors[] = {
    Signature::from_string("DNAM"), Signature::from_string("XNAM"),
    Signature::from_string("MNAM"), Signature::from_string("HNAM"),
    Signature::from_string("QNAM"), Signature::from_string("NNAM"),
};

constexpr Signature k_sndr_root_successors[] = {
    Signature::from_string("LNAM"), Signature::from_string("BNAM"),
    Signature::from_string("DNAM"), Signature::from_string("ITMC"),
    Signature::from_string("ITMS"),
};

struct RootListAnchor {
  Signature record;
  std::span<const Signature> successors;
  bool end_when_absent;
};

constexpr RootListAnchor k_root_list_anchors[] = {
    {Signature::from_string("ACTI"), k_acti_root_successors, true},
    {Signature::from_string("CAMS"), k_cams_root_successors, true},
    {Signature::from_string("CLFM"), {}, true},
    {Signature::from_string("COBJ"), k_cobj_root_successors, true},
    {Signature::from_string("CPTH"), k_cpth_root_successors, true},
    {Signature::from_string("FACT"), {}, true},
    {Signature::from_string("FURN"), k_furn_root_successors, true},
    {Signature::from_string("HDPT"), {}, true},
    {Signature::from_string("IDLE"), k_idle_root_successors, true},
    {sig_info, k_info_root_successors, true},
    {Signature::from_string("LSCR"), k_lscr_root_successors, true},
    {sig_mesg, k_mesg_root_successors, true},
    {Signature::from_string("MGEF"), {}, true},
    {Signature::from_string("MUST"), k_must_root_successors, true},
    {sig_pack, k_pack_root_successors, false},
    {sig_perk, k_perk_root_successors, true},
    {sig_qust, k_qust_root_successors, false},
    {Signature::from_string("SCEN"), k_scen_root_successors, true},
    {Signature::from_string("SMBN"), k_smbn_root_successors, true},
    {Signature::from_string("SMEN"), k_smen_root_successors, true},
    {Signature::from_string("SMQN"), k_smqn_root_successors, true},
    {Signature::from_string("SNDR"), k_sndr_root_successors, true},
};

constexpr Signature k_condition_members[] = {
    sig_ctda, sig_cis1, sig_cis2,
};

constexpr Signature k_terminal_menu_members[] = {
    sig_rnam, sig_anam, sig_itid, sig_unam, sig_vnam, sig_tnam, sig_ctda, sig_cis1, sig_cis2,
};

constexpr Signature k_reference_condition_successors[] = {
    Signature::from_string("KSIZ"), Signature::from_string("KWDA"),
    Signature::from_string("COCT"), Signature::from_string("CNTO"),
    Signature::from_string("COED"), Signature::from_string("SPOR"),
    Signature::from_string("OCOR"), Signature::from_string("GWOR"),
    Signature::from_string("ECOR"), Signature::from_string("ALLA"),
    Signature::from_string("ALDN"), Signature::from_string("ALFV"),
    Signature::from_string("ALDI"), Signature::from_string("ALSP"),
    Signature::from_string("ALFC"), Signature::from_string("ALPC"),
    Signature::from_string("VTCK"),
};

bool is_reference_condition_successor(Signature signature) {
  for (const auto successor : k_reference_condition_successors) {
    if (signature == successor) return true;
  }
  return false;
}

struct ScopeRange {
  std::size_t begin{0};
  std::size_t end{0};
  std::size_t insert_anchor{0};
  bool conditioned{true};
};

int effect_stage(Signature signature) {
  if (signature == sig_efid) return 0;
  if (signature == sig_efit) return 1;
  if (signature == sig_ctda) return 2;
  return -1;
}

std::vector<ScopeRange> effect_element_ranges(const Record& record) {
  std::vector<std::size_t> starts;
  std::size_t region_end = 0;
  int current_stage = -1;
  bool open = false;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    const auto signature = record.subrecords[i].signature;
    if (signature == sig_efid || signature == sig_efit || signature == sig_ctda ||
        signature == sig_cis1 || signature == sig_cis2) {
      region_end = i + 1;
    }
    const int stage = effect_stage(signature);
    if (stage < 0) continue;
    const bool starts_new = !open || (stage != 2 && stage <= current_stage);
    if (starts_new) {
      starts.push_back(i);
      current_stage = stage;
      open = true;
    } else if (stage > current_stage) {
      current_stage = stage;
    }
  }

  std::vector<ScopeRange> ranges;
  ranges.reserve(starts.size());
  for (std::size_t k = 0; k < starts.size(); ++k) {
    const std::size_t begin = starts[k];
    const std::size_t end = (k + 1 < starts.size()) ? starts[k + 1] : region_end;
    ranges.push_back(ScopeRange{begin, end, end, true});
  }
  return ranges;
}

bool is_alias_start(Signature signature) {
  return signature == sig_alst || signature == sig_alls || signature == sig_alcs;
}

std::size_t alias_condition_insert_anchor(const std::vector<Subrecord>& subs,
                                          std::size_t start, std::size_t aled,
                                          bool location) {
  for (std::size_t i = start + 1; i < aled; ++i) {
    const auto signature = subs[i].signature;
    const bool successor =
        location ? signature == sig_alcc : is_reference_condition_successor(signature);
    if (successor) return i;
  }
  return aled;
}

std::optional<std::vector<ScopeRange>> alias_element_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::optional<std::size_t> anam;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != sig_anam) continue;
    if (anam.has_value()) return std::nullopt;
    if (subs[i].data.size() != 4) return std::nullopt;
    anam = i;
  }

  std::vector<ScopeRange> ranges;
  if (!anam.has_value()) {
    for (const auto& subrecord : subs) {
      if (is_alias_start(subrecord.signature)) return std::nullopt;
    }
    return ranges;
  }

  std::size_t i = *anam + 1;
  while (i < subs.size() && is_alias_start(subs[i].signature)) {
    const std::size_t start = i;
    if (subs[start].signature == sig_alcs) {
      if (subs[start].data.size() != 4) return std::nullopt;
      std::size_t j = start + 1;
      if (j < subs.size() && subs[j].signature == sig_almi) {
        if (subs[j].data.size() != 1) return std::nullopt;
        ++j;
      }
      ranges.push_back(ScopeRange{start, j, j, false});
      i = j;
      continue;
    }
    if (subs[start].data.size() != 4) return std::nullopt;
    const bool location = subs[start].signature == sig_alls;
    std::size_t j = start + 1;
    while (j < subs.size() && subs[j].signature != sig_aled &&
           !is_alias_start(subs[j].signature)) {
      ++j;
    }
    if (j >= subs.size() || subs[j].signature != sig_aled) return std::nullopt;
    const std::size_t anchor = alias_condition_insert_anchor(subs, start, j, location);
    ranges.push_back(ScopeRange{start, j, anchor, true});
    i = j + 1;
  }

  for (; i < subs.size(); ++i) {
    const auto signature = subs[i].signature;
    if (is_alias_start(signature) || signature == sig_aled || signature == sig_almi) {
      return std::nullopt;
    }
  }
  return ranges;
}

template <std::size_t N>
bool contains_signature(const Signature (&set)[N], Signature signature) {
  for (const auto member : set) {
    if (signature == member) return true;
  }
  return false;
}

std::vector<ScopeRange> package_branch_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<ScopeRange> ranges;
  for (std::size_t i = 0; i + 1 < subs.size(); ++i) {
    if (subs[i].signature != sig_anam || subs[i + 1].signature != sig_citc) continue;
    std::size_t end = i + 2;
    while (end < subs.size() &&
           contains_signature(k_package_branch_members, subs[end].signature)) {
      ++end;
    }
    ranges.push_back(ScopeRange{i, end, i + 2, true});
  }
  return ranges;
}

std::vector<ScopeRange> quest_target_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<ScopeRange> ranges;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != sig_qsta) continue;
    std::size_t end = i + 1;
    while (end < subs.size() &&
           contains_signature(k_quest_target_members, subs[end].signature)) {
      ++end;
    }
    const std::size_t anchor =
        (i + 1 < subs.size() && subs[i + 1].signature == sig_citc) ? i + 2 : i + 1;
    ranges.push_back(ScopeRange{i, end, anchor, true});
  }
  return ranges;
}

std::optional<std::vector<ScopeRange>> scene_phase_ranges(const Record& record, bool completion) {
  fo4::env::detail::SceneLayout layout;
  try {
    layout = fo4::env::detail::scene_layout(record.subrecords);
  } catch (const fo4::env::detail::SceneLayoutError&) {
    return std::nullopt;
  }
  std::vector<ScopeRange> ranges;
  for (const auto& span : layout.phases) {
    const auto begin = completion ? span.first_next + 1 : span.open + 1;
    const auto end = completion ? span.second_next : span.first_next;
    bool has_condition = false;
    for (std::size_t i = begin; i < end; ++i) {
      const auto tag = record.subrecords[i].signature;
      if (!completion && i == begin && tag == Signature::from_string("NAM0")) continue;
      if (!contains_signature(k_condition_members, tag)) return std::nullopt;
      if (tag == sig_ctda) has_condition = true;
      else if (!has_condition) return std::nullopt;
    }
    ranges.push_back(ScopeRange{begin, end, end, true});
  }
  return ranges;
}

std::vector<ScopeRange> perk_effect_tab_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<ScopeRange> ranges;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != sig_prkc) continue;
    std::size_t end = i + 1;
    while (end < subs.size() &&
           contains_signature(k_condition_members, subs[end].signature)) {
      ++end;
    }
    ranges.push_back(ScopeRange{i, end, i + 1, true});
  }
  return ranges;
}

std::vector<ScopeRange> message_button_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<ScopeRange> ranges;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != sig_itxt) continue;
    std::size_t end = i + 1;
    while (end < subs.size() && subs[end].signature != sig_itxt) ++end;
    ranges.push_back(ScopeRange{i, end, i + 1, true});
  }
  return ranges;
}

std::vector<ScopeRange> terminal_body_text_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<ScopeRange> ranges;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != sig_btxt) continue;
    std::size_t end = i + 1;
    while (end < subs.size() &&
           contains_signature(k_condition_members, subs[end].signature)) {
      ++end;
    }
    ranges.push_back(ScopeRange{i, end, i + 1, true});
  }
  return ranges;
}

std::vector<ScopeRange> terminal_menu_item_ranges(const Record& record) {
  const auto& subs = record.subrecords;
  std::vector<ScopeRange> ranges;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != sig_itxt) continue;
    std::size_t end = i + 1;
    while (end < subs.size() &&
           contains_signature(k_terminal_menu_members, subs[end].signature)) {
      ++end;
    }
    ranges.push_back(ScopeRange{i, end, end, true});
  }
  return ranges;
}

enum class ScopeStatus { ok, out_of_range, not_conditioned, structure_invalid };

struct ScopeResolution {
  ScopeStatus status{ScopeStatus::out_of_range};
  ScopeRange range{};
};

std::optional<std::vector<ScopeRange>> scope_ranges(const Record& record,
                                                    ConditionScopeKind kind) {
  switch (kind) {
    case ConditionScopeKind::effect:
      return effect_element_ranges(record);
    case ConditionScopeKind::alias:
      return alias_element_ranges(record);
    case ConditionScopeKind::package_branch:
      return package_branch_ranges(record);
    case ConditionScopeKind::quest_target:
      return quest_target_ranges(record);
    case ConditionScopeKind::perk_effect_tab:
      return perk_effect_tab_ranges(record);
    case ConditionScopeKind::message_button:
      return message_button_ranges(record);
    case ConditionScopeKind::terminal_body_text:
      return terminal_body_text_ranges(record);
    case ConditionScopeKind::terminal_menu_item:
      return terminal_menu_item_ranges(record);
    case ConditionScopeKind::scene_phase_start:
      return scene_phase_ranges(record, false);
    case ConditionScopeKind::scene_phase_completion:
      return scene_phase_ranges(record, true);
    case ConditionScopeKind::scene_start_scene_conditions:
      return std::nullopt;
  }
  return std::nullopt;
}

ScopeResolution resolve_scope(const Record& record,
                              const ConditionScopeDescriptor& descriptor,
                              std::size_t container_index,
                              std::optional<std::size_t> inner_index) {
  if (descriptor.kind == ConditionScopeKind::scene_start_scene_conditions) {
    if (!inner_index) return ScopeResolution{ScopeStatus::structure_invalid, {}};
    try {
      const auto entries = fo4::detail::start_scene_entries(record, container_index);
      if (!entries || *inner_index >= entries->size()) return ScopeResolution{ScopeStatus::out_of_range, {}};
      const auto [begin, end] = (*entries)[*inner_index];
      return ScopeResolution{ScopeStatus::ok, ScopeRange{begin, end, end, true}};
    } catch (const schema::ScalarError&) {
      return ScopeResolution{ScopeStatus::structure_invalid, {}};
    } catch (const schema::FormLinkFieldError&) {
      return ScopeResolution{ScopeStatus::structure_invalid, {}};
    }
  }
  if (inner_index) return ScopeResolution{ScopeStatus::structure_invalid, {}};
  const auto ranges = scope_ranges(record, descriptor.kind);
  if (!ranges.has_value()) {
    return ScopeResolution{ScopeStatus::structure_invalid, {}};
  }
  if (container_index >= ranges->size()) {
    return ScopeResolution{ScopeStatus::out_of_range, {}};
  }
  const auto& range = (*ranges)[container_index];
  if (!range.conditioned) {
    return ScopeResolution{ScopeStatus::not_conditioned, range};
  }
  return ScopeResolution{ScopeStatus::ok, range};
}

bool has_scope_of_kind(Signature record, ConditionScopeKind kind) {
  for (const auto& descriptor : generated_condition_scopes()) {
    if (descriptor.record == record && descriptor.kind == kind) return true;
  }
  return false;
}

std::optional<std::vector<ScopeRange>> nested_scope_ranges(const Record& record) {
  constexpr ConditionScopeKind kinds[] = {
      ConditionScopeKind::effect,
      ConditionScopeKind::alias,
      ConditionScopeKind::package_branch,
      ConditionScopeKind::quest_target,
      ConditionScopeKind::perk_effect_tab,
      ConditionScopeKind::message_button,
      ConditionScopeKind::terminal_body_text,
      ConditionScopeKind::terminal_menu_item,
  };
  std::vector<ScopeRange> ranges;
  for (const auto kind : kinds) {
    if (!has_scope_of_kind(record.header.signature, kind)) continue;
    auto kind_ranges = scope_ranges(record, kind);
    if (!kind_ranges.has_value()) return std::nullopt;
    ranges.insert(ranges.end(), kind_ranges->begin(), kind_ranges->end());
  }
  std::sort(ranges.begin(), ranges.end(),
            [](const ScopeRange& a, const ScopeRange& b) { return a.begin < b.begin; });
  return ranges;
}

std::optional<std::size_t> first_member_index(const std::vector<Subrecord>& subs,
                                              std::size_t begin,
                                              std::span<const Signature> set) {
  for (std::size_t i = begin; i < subs.size(); ++i) {
    if (std::find(set.begin(), set.end(), subs[i].signature) != set.end()) return i;
  }
  return std::nullopt;
}

std::optional<std::size_t> root_insert_anchor(const Record& record, std::size_t begin) {
  const auto& subs = record.subrecords;
  for (const auto& entry : k_root_list_anchors) {
    if (entry.record != record.header.signature) continue;
    const auto anchor = first_member_index(subs, begin, entry.successors);
    if (anchor.has_value() || entry.end_when_absent) return anchor.value_or(subs.size());
    return std::nullopt;
  }
  return std::nullopt;
}

std::optional<std::size_t> root_window_begin(const Record& record) {
  if (record.header.signature != sig_scen) return std::size_t{0};
  const auto& subs = record.subrecords;
  for (std::size_t i = subs.size(); i > 0; --i) {
    if (subs[i - 1].signature == sig_pnam) return i;
  }
  return std::nullopt;
}

std::size_t root_window_limit(const Record& record) {
  if (record.header.signature == sig_mesg) {
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      if (record.subrecords[i].signature == sig_itxt) return i;
    }
    return record.subrecords.size();
  }
  if (record.header.signature != sig_qust) return record.subrecords.size();
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    const auto signature = record.subrecords[i].signature;
    if (signature == sig_next || signature == sig_indx) return i;
  }
  return record.subrecords.size();
}

bool has_ctda_in(const std::vector<Subrecord>& subs, std::size_t begin, std::size_t end) {
  for (std::size_t i = begin; i < end; ++i) {
    if (subs[i].signature == sig_ctda) return true;
  }
  return false;
}

using fo4::detail::find_mutable_record;

}

RootConditionWindow root_condition_window(const Record& record) {
  const auto& subs = record.subrecords;
  const auto nested = nested_scope_ranges(record);
  if (!nested.has_value()) {
    return RootConditionWindow{RootConditionStatus::alias_structure_invalid, 0, 0, std::nullopt};
  }

  std::size_t lists = 0;
  RootConditionWindow found{RootConditionStatus::ok, 0, subs.size(), std::nullopt};
  const auto consider = [&](std::size_t begin, std::size_t end) {
    if (begin < end && has_ctda_in(subs, begin, end)) {
      ++lists;
      found.begin = begin;
      found.end = end;
    }
  };
  const auto window_begin = root_window_begin(record);
  if (!window_begin.has_value()) {
    return RootConditionWindow{RootConditionStatus::alias_structure_invalid, 0, 0, std::nullopt};
  }
  const auto start = *window_begin;
  const auto limit = root_window_limit(record);
  std::size_t cursor = start;
  for (const auto& range : *nested) {
    if (cursor < range.begin) consider(cursor, std::min(range.begin, limit));
    cursor = std::max(cursor, range.end);
  }
  consider(cursor, limit);

  if (lists > 1) return RootConditionWindow{RootConditionStatus::multiple_lists, 0, 0, std::nullopt};
  if (lists == 1) return found;

  const auto anchor = root_insert_anchor(record, start);
  if (!anchor.has_value()) {
    return RootConditionWindow{RootConditionStatus::no_list, 0, 0, std::nullopt};
  }
  std::size_t begin = start;
  std::size_t end = limit;
  for (const auto& range : *nested) {
    if (range.end <= *anchor) begin = std::max(begin, range.end);
    if (range.begin >= *anchor) end = std::min(end, range.begin);
  }
  return RootConditionWindow{RootConditionStatus::no_list, begin, end, anchor};
}

ScopedConditionsRead read_root_conditions(const Record& record) {
  const auto window = root_condition_window(record);
  switch (window.status) {
    case RootConditionStatus::no_list:
      return ScopedConditionsRead{true, ScopedConditionStatus::updated, {}};
    case RootConditionStatus::multiple_lists:
      return ScopedConditionsRead{false, ScopedConditionStatus::multiple_lists, {}};
    case RootConditionStatus::alias_structure_invalid:
      return ScopedConditionsRead{false, ScopedConditionStatus::alias_structure_invalid, {}};
    case RootConditionStatus::ok:
      break;
  }
  try {
    return ScopedConditionsRead{
        true, ScopedConditionStatus::updated,
        read_ctda_conditions_in(record, window.begin, window.end)};
  } catch (const CtdaMultipleListsError&) {
    return ScopedConditionsRead{false, ScopedConditionStatus::multiple_lists, {}};
  } catch (const CtdaNotLosslessError&) {
    return ScopedConditionsRead{false, ScopedConditionStatus::unrepresentable, {}};
  }
}

ScopedConditionsRead read_scoped_conditions(
    const Record& record,
    const ConditionScopeDescriptor& descriptor,
    std::size_t container_index,
    std::optional<std::size_t> inner_index) {
  const auto resolution = resolve_scope(record, descriptor, container_index, inner_index);
  switch (resolution.status) {
    case ScopeStatus::ok:
      try {
        return ScopedConditionsRead{
            true, ScopedConditionStatus::updated,
            read_ctda_conditions_in(record, resolution.range.begin, resolution.range.end)};
      } catch (const CtdaMultipleListsError&) {
        return ScopedConditionsRead{false, ScopedConditionStatus::multiple_lists, {}};
      } catch (const CtdaNotLosslessError&) {
        return ScopedConditionsRead{false, ScopedConditionStatus::unrepresentable, {}};
      }
    case ScopeStatus::out_of_range:
      return ScopedConditionsRead{false,
                                  ScopedConditionStatus::container_index_out_of_range, {}};
    case ScopeStatus::not_conditioned:
      return ScopedConditionsRead{false, ScopedConditionStatus::element_not_conditioned, {}};
    case ScopeStatus::structure_invalid:
      return ScopedConditionsRead{false, ScopedConditionStatus::alias_structure_invalid, {}};
  }
  return ScopedConditionsRead{false, ScopedConditionStatus::container_index_out_of_range, {}};
}

std::optional<ScopedConditionRange> scoped_condition_range(
    const Record& record,
    const ConditionScopeDescriptor& descriptor,
    std::size_t container_index,
    std::optional<std::size_t> inner_index) {
  const auto resolution = resolve_scope(record, descriptor, container_index, inner_index);
  if (resolution.status != ScopeStatus::ok) return std::nullopt;
  return ScopedConditionRange{resolution.range.begin, resolution.range.end};
}

ScopedConditionStatus set_record_scoped_conditions(
    Plugin& plugin,
    const FormKey& record_key,
    const ConditionScopeDescriptor& descriptor,
    std::size_t container_index,
    std::span<const CtdaCondition> conditions,
    std::optional<std::size_t> inner_index) {
  assign_record_form_keys(plugin);
  Record* record = find_mutable_record(plugin, record_key);
  if (record == nullptr) return ScopedConditionStatus::record_missing;
  if (record->header.signature != descriptor.record) {
    return ScopedConditionStatus::record_mismatch;
  }
  const auto resolution = resolve_scope(*record, descriptor, container_index, inner_index);
  switch (resolution.status) {
    case ScopeStatus::out_of_range:
      return ScopedConditionStatus::container_index_out_of_range;
    case ScopeStatus::structure_invalid:
      return ScopedConditionStatus::alias_structure_invalid;
    case ScopeStatus::not_conditioned:
      return ScopedConditionStatus::element_not_conditioned;
    case ScopeStatus::ok:
      break;
  }
  const auto& range = resolution.range;
  if (descriptor.kind == ConditionScopeKind::scene_phase_start ||
      descriptor.kind == ConditionScopeKind::scene_phase_completion ||
      descriptor.kind == ConditionScopeKind::scene_start_scene_conditions) {
    try {
      static_cast<void>(read_ctda_conditions_in(*record, range.begin, range.end));
    } catch (const CtdaMultipleListsError&) {
      return ScopedConditionStatus::multiple_lists;
    } catch (const CtdaNotLosslessError&) {
      return ScopedConditionStatus::unrepresentable;
    }
  }
  const auto result = write_ctda_conditions_in(*record, range.begin, range.end,
                                               conditions, range.insert_anchor);
  if (result == CtdaScopeWrite::replaced || result == CtdaScopeWrite::inserted) {
    record->original_range.clear();
    record->header.data_size = 0;
    record->uncompressed_size = 0;
    plugin.original_range.clear();
    return ScopedConditionStatus::updated;
  }
  if (result == CtdaScopeWrite::multiple_lists) return ScopedConditionStatus::multiple_lists;
  return ScopedConditionStatus::unchanged;
}

}
