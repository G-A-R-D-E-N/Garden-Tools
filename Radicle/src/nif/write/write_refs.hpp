#pragma once

#include "write_model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace fo4::nif::write_detail {

struct ChildList {
  std::size_t count_at{0};
  std::size_t first{0};
  std::size_t count{0};
};

std::vector<std::size_t> ref_offsets(const Model& model, std::uint32_t block, bool allow_unlisted_node = false);
std::optional<ChildList> child_list(const Model& model, std::uint32_t block);
std::optional<std::vector<std::size_t>> particle_ref_offsets(const Model& model, std::string_view type,
                                                             const Bytes& bytes);
bool has_particle_child_list(std::string_view type);
std::uint32_t uint_at(const Bytes& bytes, std::size_t at);
std::int32_t int_at(const Bytes& bytes, std::size_t at);

}
