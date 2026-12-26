#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/land_edit.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace fo4::forms::land_detail {

struct Refusal {
  LandEditStatus status;
};

std::size_t rank_of(Signature field);
Subrecord* unique_subrecord(Record& record, Signature field);
void put(Record& record, Signature field, std::vector<std::byte> data);
void add_data_flags(Record& land, std::uint32_t bits);
Record* find_land(Plugin& plugin, const FormKey& cell);
std::optional<LandEditStatus> cell_status(const env::Environment& environment, const FormKey& cell);
LandEditStatus copy_land_into_patch(Plugin& next,
                                    const env::Environment& environment,
                                    const FormKey& cell,
                                    const Record& source_land);

}  // namespace fo4::forms::land_detail
