#pragma once

#include "fo4/binary/checked.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/scalar.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::detail {

struct WorldGridWrite {
  std::size_t subrecord;
  std::vector<std::byte> data;
};

bool is_world_bounds_path(std::string_view path);
std::vector<WorldGridWrite> prepare_world_grid_resize(const Record& record, std::string_view path,
                                                      std::span<const std::byte> encoded);
void apply_world_grid_writes(Record& working, std::vector<WorldGridWrite>& grid_writes);

// Invariant: the caller has already checked that the payload holds at least four bytes.
inline std::uint32_t read_counter(const std::vector<std::byte>& data) {
  return fo4::binary::checked::read_u32(data);
}

// Constraint: within limits a greedy walk to one enclosing parent element; only a group with a parent is walked that way.
std::vector<SubrecordGroupSpan> group_spans(const Record& record,
                                            const schema::SubrecordGroupDescriptor& group,
                                            const SubrecordGroupSpan* within = nullptr);

class QuestAliasesUndecodable : public schema::ScalarError {
public:
  using schema::ScalarError::ScalarError;
};

// Constraint: defined in src/forms/quest/quest_aliases_decode.cpp; a failed strict QUST alias decode throws QuestAliasesUndecodable.
std::optional<std::uint32_t> highest_quest_alias_id(const Plugin& plugin, const FormKey& record_key);

}  // namespace fo4::detail
