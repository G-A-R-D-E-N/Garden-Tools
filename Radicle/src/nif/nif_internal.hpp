#pragma once

#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

class missing_bone_data : public fo4::parse_error {
public:
  using fo4::parse_error::parse_error;
};
bool is_node_type(std::string_view type);

}  // namespace fo4::nif

namespace fo4::nif::detail {

struct AvHeader {
  std::string name;
  Transform transform;
  std::uint32_t flags{0};
};

// Invariant: every NiObjectNET-derived block starts with this prefix, in nif.xml field order.
struct NetPrefix {
  std::string name;
  std::size_t name_at{0};
  std::size_t end{0};
};

// Invariant: a BSSkin::BoneData record is center xyz, radius, rotation 3x3, translation xyz and scale, 68 bytes.
constexpr std::size_t k_bone_transform_bytes = 68;

binary::Cursor block_cursor(const NifFile& nif, std::uint32_t block);
std::optional<std::size_t> segment_table_offset(const NifFile& nif, std::uint32_t block);
AvHeader read_av_header(binary::Cursor& cursor, const NifFile& nif);
bool hidden_through_ancestors(const NifFile& nif, std::uint32_t block);
std::string read_string_ref(binary::Cursor& cursor, const NifFile& nif);
NetPrefix read_net_prefix(binary::Cursor& cursor, const NifFile& nif);
// Invariant: an extra-data list is a u32 count then that many i32 block refs; a count past the block's end throws parse_error.
std::vector<std::int32_t> read_extra_refs(binary::Cursor& cursor);
std::vector<std::string> read_texture_set(const NifFile& nif, std::uint32_t block);
std::string read_sized_string(binary::Cursor& cursor);

}  // namespace fo4::nif::detail
