#pragma once

#include "fo4/nif/shape/customization_remap.hpp"
#include "../write/write_model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace fo4::nif::remap_detail {

void append_record(write_detail::Bytes& out, const RemapRecord& record);
RemapRecord record_at(const write_detail::Bytes& bytes, std::size_t at);

void store_records(write_detail::Model& model, std::int32_t block, std::span<const RemapRecord> records);

std::int32_t clone_extra(write_detail::Model& model, std::uint32_t shape, std::int32_t block);

std::optional<std::string> load_for_op(const NifFile& nif, std::uint32_t shape, CustomizationRemap& remap);

}
