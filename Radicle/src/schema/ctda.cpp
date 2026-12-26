#include "fo4/schema/ctda.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include "fo4/schema/condition_functions.hpp"
#include "generated/ctda_functions.hpp"
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>
#include "fo4/plugin_core/container.hpp"
#include <span>
#include <vector>

namespace fo4 {
namespace {

using fo4::binary::raw::read_u16;
using fo4::binary::raw::read_u32;
using fo4::binary::raw::read_i32;
using fo4::binary::raw::write_u16;
using fo4::binary::raw::write_u32;
using fo4::binary::raw::write_i32;

struct CitcListOwner {
  Signature record;
  Signature after;
};

constexpr CitcListOwner k_citc_list_owners[] = {
    {Signature::from_string("ACTI"), {}},
    {Signature::from_string("FACT"), {}},
    {Signature::from_string("FURN"), {}},
    {Signature::from_string("MUST"), {}},
    {Signature::from_string("SMBN"), {}},
    {Signature::from_string("SMQN"), {}},
    {Signature::from_string("SMEN"), {}},
    {Signature::from_string("SCEN"), Signature::from_string("LCEP")},
    {Signature::from_string("SCEN"), Signature::from_string("INTT")},
    {Signature::from_string("SCEN"), Signature::from_string("SSPN")},
    {Signature::from_string("PACK"), Signature::from_string("ANAM")},
};

bool owns_citc_list(Signature record, Signature after) {
  for (const auto& owner : k_citc_list_owners) {
    if (owner.record == record && (owner.after == Signature{} || owner.after == after)) {
      return true;
    }
  }
  return false;
}

constexpr Signature k_optional_citc_records[] = {
    Signature::from_string("ACTI"),
    Signature::from_string("FACT"),
    Signature::from_string("FURN"),
    Signature::from_string("MUST"),
};

bool drops_empty_citc(Signature record) {
  for (const auto owner : k_optional_citc_records) {
    if (owner == record) return true;
  }
  return false;
}

constexpr std::size_t k_ctda_flags = 0;
constexpr std::size_t k_ctda_padding = 1;
constexpr std::size_t k_ctda_compare = 4;
constexpr std::size_t k_ctda_function = 8;
constexpr std::size_t k_ctda_unknown2 = 10;
constexpr std::size_t k_ctda_param1 = 12;
constexpr std::size_t k_ctda_param2 = 16;
constexpr std::size_t k_ctda_run_on = 20;
constexpr std::size_t k_ctda_reference = 24;
constexpr std::size_t k_ctda_unknown3 = 28;
constexpr std::size_t k_ctda_size = 32;

}

CtdaCondition parse_ctda_condition(std::span<const std::byte> payload) {
  if (payload.size() != k_ctda_size) {
    throw std::out_of_range("CTDA payload must be 32 bytes");
  }
  CtdaCondition condition;
  condition.flags_byte = std::to_integer<std::uint8_t>(payload[k_ctda_flags]);
  std::memcpy(condition.padding.data(), payload.data() + k_ctda_padding, condition.padding.size());
  condition.comparison_raw = read_u32(payload, k_ctda_compare);
  condition.function = read_u16(payload, k_ctda_function);
  condition.unknown2 = read_u16(payload, k_ctda_unknown2);
  condition.param1 = read_i32(payload, k_ctda_param1);
  condition.param2 = read_i32(payload, k_ctda_param2);
  condition.run_on = read_u32(payload, k_ctda_run_on);
  condition.reference = read_u32(payload, k_ctda_reference);
  condition.unknown3 = read_i32(payload, k_ctda_unknown3);
  return condition;
}

std::vector<std::byte> serialize_ctda_condition(const CtdaCondition& condition) {
  std::vector<std::byte> out(k_ctda_size);
  out[k_ctda_flags] = std::byte{condition.flags_byte};
  std::memcpy(out.data() + k_ctda_padding, condition.padding.data(), condition.padding.size());
  write_u32(out, k_ctda_compare, condition.comparison_raw);
  write_u16(out, k_ctda_function, condition.function);
  write_u16(out, k_ctda_unknown2, condition.unknown2);
  write_i32(out, k_ctda_param1, condition.param1);
  write_i32(out, k_ctda_param2, condition.param2);
  write_u32(out, k_ctda_run_on, condition.run_on);
  write_u32(out, k_ctda_reference, condition.reference);
  write_i32(out, k_ctda_unknown3, condition.unknown3);
  return out;
}

std::vector<Subrecord> serialize_ctda_run(std::span<const CtdaCondition> conditions) {
  std::vector<Subrecord> replacement;
  replacement.reserve(conditions.size() * 2 + 1);
  for (const auto& condition : conditions) {
    Subrecord ctda;
    ctda.signature = sig_ctda;
    ctda.data = serialize_ctda_condition(condition);
    replacement.push_back(std::move(ctda));
    if (condition.parameter1_string.has_value()) {
      Subrecord cis1;
      cis1.signature = sig_cis1;
      cis1.data = encode_zstring(*condition.parameter1_string);
      replacement.push_back(std::move(cis1));
    }
    if (condition.parameter2_string.has_value()) {
      Subrecord cis2;
      cis2.signature = sig_cis2;
      cis2.data = encode_zstring(*condition.parameter2_string);
      replacement.push_back(std::move(cis2));
    }
  }
  return replacement;
}

std::vector<CtdaCondition> read_ctda_conditions_in(const Record& record,
                                                   std::size_t begin,
                                                   std::size_t end) {
  std::vector<CtdaCondition> conditions;
  bool run_open = true;
  end = std::min(end, record.subrecords.size());
  std::size_t run_begin = end, run_end = end;
  for (std::size_t i = begin; i < end; ++i) {
    const auto& subrecord = record.subrecords[i];
    if (subrecord.signature == sig_ctda) {
      if (!run_open) throw CtdaMultipleListsError("condition scope has more than one list");
      if (conditions.empty()) run_begin = i;
      run_end = i + 1;
      try {
        conditions.push_back(parse_ctda_condition(subrecord.data));
      } catch (const std::out_of_range& error) {
        throw CtdaNotLosslessError(error.what());
      }
    } else if (run_open && !conditions.empty() &&
               (subrecord.signature == sig_cis1 || subrecord.signature == sig_cis2)) {
      auto& last = conditions.back();
      run_end = i + 1;
      if (subrecord.signature == sig_cis1) {
        last.parameter1_string = zstring_lossy(subrecord.data);
      } else {
        last.parameter2_string = zstring_lossy(subrecord.data);
      }
    } else if (!conditions.empty()) {
      run_open = false;
    }
  }
  if (!conditions.empty()) {
    const auto serialized = serialize_ctda_run(conditions);
    if (serialized.size() != run_end - run_begin) throw CtdaNotLosslessError("condition run cannot round-trip");
    for (std::size_t i = 0; i < serialized.size(); ++i) {
      const auto& original = record.subrecords[run_begin + i];
      if (serialized[i].signature != original.signature || serialized[i].data != original.data) {
        throw CtdaNotLosslessError("condition run cannot round-trip");
      }
    }
  }
  return conditions;
}

std::vector<CtdaCondition> read_ctda_conditions(const Record& record) {
  return read_ctda_conditions_in(record, 0, record.subrecords.size());
}

CtdaScopeWrite write_ctda_conditions_in(Record& record,
                                        std::size_t begin,
                                        std::size_t end,
                                        std::span<const CtdaCondition> conditions,
                                        std::optional<std::size_t> insert_anchor) {
  require_decodable(record);
  end = std::min(end, record.subrecords.size());
  std::size_t first = end;
  std::size_t last = end;
  std::size_t citc = end;
  bool run_open = true;
  for (std::size_t i = begin; i < end; ++i) {
    const auto& sub = record.subrecords[i];
    if (sub.signature == sig_ctda) {
      if (first == end) {
        first = i;
        if (i > begin && record.subrecords[i - 1].signature == sig_citc &&
            record.subrecords[i - 1].data.size() == 4) {
          citc = i - 1;
        }
      } else if (!run_open) {
        return CtdaScopeWrite::multiple_lists;
      }
      last = i;
    } else if (first != end && run_open &&
               (sub.signature == sig_cis1 || sub.signature == sig_cis2)) {
      last = i;
    } else if (first != end) {
      run_open = false;
    }
  }

  auto replacement = serialize_ctda_run(conditions);

  if (first == end) {
    if (conditions.empty()) return CtdaScopeWrite::no_op;
    if (!insert_anchor.has_value()) return CtdaScopeWrite::no_list;
    const std::size_t anchor = std::min(*insert_anchor, record.subrecords.size());
    const auto count = static_cast<std::uint32_t>(conditions.size());
    if (anchor > begin && record.subrecords[anchor - 1].signature == sig_citc &&
        record.subrecords[anchor - 1].data.size() == 4) {
      write_u32(record.subrecords[anchor - 1].data, 0, count);
    } else if (anchor > begin &&
               owns_citc_list(record.header.signature, record.subrecords[anchor - 1].signature)) {
      Subrecord count_subrecord;
      count_subrecord.signature = sig_citc;
      count_subrecord.data.resize(4);
      write_u32(count_subrecord.data, 0, count);
      replacement.insert(replacement.begin(), std::move(count_subrecord));
    }
    record.subrecords.insert(
        record.subrecords.begin() + static_cast<std::ptrdiff_t>(anchor),
        std::make_move_iterator(replacement.begin()),
        std::make_move_iterator(replacement.end()));
    return CtdaScopeWrite::inserted;
  }

  const bool has_citc = citc < first;
  const bool drops_citc =
      has_citc && conditions.empty() && drops_empty_citc(record.header.signature);
  const std::size_t removed_from = drops_citc ? citc : first;
  record.subrecords.erase(
      record.subrecords.begin() + static_cast<std::ptrdiff_t>(removed_from),
      record.subrecords.begin() + static_cast<std::ptrdiff_t>(last + 1));

  record.subrecords.insert(
      record.subrecords.begin() + static_cast<std::ptrdiff_t>(removed_from),
      std::make_move_iterator(replacement.begin()),
      std::make_move_iterator(replacement.end()));

  if (has_citc && !drops_citc) {
    std::uint32_t count = static_cast<std::uint32_t>(conditions.size());
    std::memcpy(record.subrecords[first - 1].data.data(), &count, sizeof(count));
  }
  return CtdaScopeWrite::replaced;
}

bool write_ctda_conditions(Record& record, std::span<const CtdaCondition> conditions) {
  return write_ctda_conditions_in(record, 0, record.subrecords.size(), conditions,
                                  std::nullopt) == CtdaScopeWrite::replaced;
}

}

namespace fo4::schema {
namespace {

constexpr char ascii_lower(char value) {
  return (value >= 'A' && value <= 'Z') ? static_cast<char>(value - 'A' + 'a') : value;
}

bool equal_ignore_ascii_case(std::string_view left, std::string_view right) {
  return left.size() == right.size() &&
         std::equal(left.begin(), left.end(), right.begin(),
                    [](char a, char b) { return ascii_lower(a) == ascii_lower(b); });
}

}

const ConditionFunction* condition_function(std::uint16_t index) {
  const auto rows = condition_functions();
  const auto begin = rows.begin();
  const auto end = rows.end();
  const auto it = std::lower_bound(begin, end, index,
                                   [](const ConditionFunction& row, std::uint16_t value) {
                                     return row.index < value;
                                   });
  if (it == end || it->index != index) {
    return nullptr;
  }
  return &*it;
}

const ConditionFunction* condition_function_by_name(std::string_view name) {
  const auto rows = condition_functions();
  const auto end = rows.end();
  const auto it = std::find_if(
      rows.begin(), end, [name](const ConditionFunction& row) { return equal_ignore_ascii_case(row.name, name); });
  return it == end ? nullptr : &*it;
}

const ConditionRunOn* condition_run_on(std::uint32_t value) {
  const auto rows = condition_run_ons();
  const auto begin = rows.begin();
  const auto end = rows.end();
  const auto it = std::lower_bound(begin, end, value,
                                   [](const ConditionRunOn& row, std::uint32_t wanted) {
                                     return row.value < wanted;
                                   });
  if (it == end || it->value != value) {
    return nullptr;
  }
  return &*it;
}

}

namespace fo4 {
namespace {

constexpr std::uint8_t k_param1_formid = 1;
constexpr std::uint8_t k_param2_formid = 2;
constexpr std::size_t k_ctda_type = 0;
constexpr std::uint32_t k_run_on_linked_reference = 4;
constexpr std::uint32_t k_run_on_quest_alias = 5;
constexpr std::uint16_t k_get_vats_value = 407;
constexpr std::uint16_t k_get_is_current_package = 161;
constexpr std::uint8_t k_param1_reference = 1;
constexpr std::uint8_t k_param2_reference = 2;

const CtdaFunction* find_ctda_function(std::uint16_t index) {
  const auto begin = std::begin(k_ctda_functions);
  const auto end = std::end(k_ctda_functions);
  const auto it = std::lower_bound(begin, end, index,
                                   [](const CtdaFunction& row, std::uint16_t value) {
                                     return row.index < value;
                                   });
  if (it == end || it->index != index) {
    return nullptr;
  }
  return &*it;
}

struct CtdaReferenceParams {
  std::uint16_t index;
  std::uint8_t mask;
};

constexpr CtdaReferenceParams k_ctda_reference_params[] = {
  {1, 1},
  {27, 1},
  {32, 1},
  {42, 1},
  {43, 1},
  {44, 1},
  {45, 1},
  {60, 2},
  {66, 1},
  {79, 1},
  {99, 1},
  {122, 1},
  {132, 1},
  {136, 1},
  {161, 1},
  {162, 1},
  {172, 1},
  {180, 1},
  {230, 2},
  {258, 1},
  {259, 1},
  {261, 1},
  {370, 1},
  {378, 1},
  {403, 1},
  {408, 1},
  {414, 1},
  {438, 1},
  {449, 1},
  {463, 1},
  {477, 1},
  {512, 1},
  {513, 1},
  {515, 1},
  {516, 1},
  {517, 1},
  {518, 1},
  {522, 1},
  {523, 1},
  {524, 1},
  {525, 1},
  {577, 3},
  {584, 1},
  {603, 1},
  {624, 1},
  {639, 1},
  {650, 1},
  {652, 1},
  {678, 1},
  {705, 1},
  {719, 1},
  {720, 1},
  {753, 1},
  {754, 1},
  {772, 1},
  {773, 1},
  {802, 1},
  {804, 1},
  {806, 1},
  {807, 1},
  {808, 1},
  {809, 1},
  {810, 1},
};

std::uint8_t reference_param_mask(std::uint16_t index) {
  const auto begin = std::begin(k_ctda_reference_params);
  const auto end = std::end(k_ctda_reference_params);
  const auto it = std::lower_bound(begin, end, index,
                                   [](const CtdaReferenceParams& row, std::uint16_t value) {
                                     return row.index < value;
                                   });
  if (it == end || it->index != index) {
    return 0;
  }
  return it->mask;
}

}

bool ctda_param2_is_form(std::uint16_t function, std::int32_t param1) {
  return function == k_get_vats_value && ((param1 >= 0 && param1 <= 3) || param1 == 9 || param1 == 10);
}

std::vector<std::size_t> ctda_formid_offsets(const Subrecord& sub) {
  std::vector<std::size_t> offsets;
  if (sub.signature != sig_ctda || sub.data.size() < 16) {
    return offsets;
  }
  const auto type = std::to_integer<std::uint8_t>(sub.data[k_ctda_type]);
  if ((type & k_ctda_flag_use_global) != 0) {
    offsets.push_back(k_ctda_compare);
  }
  const auto function = read_u16(sub.data, k_ctda_function);
  const auto* desc = find_ctda_function(function);
  if (desc != nullptr) {
    const auto mask = reference_param_mask(function);
    const bool aliases = (type & k_ctda_flag_aliases) != 0;
    const bool pack_data = (type & k_ctda_flag_pack_data) != 0;
    const bool package_on_quest_alias =
        function == k_get_is_current_package && sub.data.size() >= 24 &&
        read_u32(sub.data, k_ctda_run_on) == k_run_on_quest_alias;
    const bool param1_switched = (mask & k_param1_reference) != 0 &&
                                 (aliases ? !package_on_quest_alias : pack_data);
    const bool param2_switched = (mask & k_param2_reference) != 0 && (aliases || pack_data);
    if ((desc->flags & k_param1_formid) != 0 && !param1_switched) {
      offsets.push_back(k_ctda_param1);
    }
    if ((desc->flags & k_param2_formid) != 0 && sub.data.size() >= 20 && !param2_switched) {
      offsets.push_back(k_ctda_param2);
    }
  }
  if (sub.data.size() >= 20 && ctda_param2_is_form(function, read_i32(sub.data, k_ctda_param1))) {
    offsets.push_back(k_ctda_param2);
  }
  if (sub.data.size() >= 28) {
    const auto* run_on = schema::condition_run_on(read_u32(sub.data, k_ctda_run_on));
    if (run_on != nullptr && run_on->reference_form_id) {
      offsets.push_back(k_ctda_reference);
    }
  }
  if (sub.data.size() >= k_ctda_size && read_u32(sub.data, k_ctda_run_on) == k_run_on_linked_reference) {
    const auto keyword = read_u32(sub.data, k_ctda_unknown3);
    if (keyword != 0 && keyword != 0xFFFFFFFFu) {
      offsets.push_back(k_ctda_unknown3);
    }
  }
  return offsets;
}

}
