#include "fo4/hkx/cloth/edit.hpp"

#include <cstddef>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>

#include "../../nif/write/write_model.hpp"
#include "cloth_graph.hpp"
#include "fo4/core/error.hpp"

namespace fo4::cloth {
namespace {

constexpr const char* k_cloth_type = "BSClothExtraData";

std::set<std::string> node_names(const fo4::nif::NifFile& nif) {
  std::set<std::string> names;
  for (const auto& node : nif.nodes()) names.insert(node.name);
  return names;
}

void require_cloth_bones(const fo4::nif::NifFile& target, const fo4::nif::NifFile& donor, std::size_t cloth_index) {
  const auto pack = fo4::nif::read_hknp_packfile(nif_cloth_payload(donor, cloth_index));
  const auto donor_nodes = node_names(donor);
  const auto target_nodes = node_names(target);
  const std::size_t bone_size = detail::class_size("hkaBone");
  std::size_t required = 0;
  std::string missing;
  for (const std::size_t index : detail::find_objects(pack, "hkaSkeleton")) {
    const auto& skeleton = pack.objects[index];
    const auto bones = detail::array_of(skeleton, detail::field("hkaSkeleton", "bones"), bone_size);
    for (std::size_t i = 0; i < bones.count; ++i) {
      const auto name = detail::get_string(skeleton, bones.offset + bone_size * i + detail::field("hkaBone", "name"));
      if (!donor_nodes.contains(name)) continue;
      ++required;
      if (!target_nodes.contains(name)) missing += (missing.empty() ? "" : ", ") + name;
    }
  }
  if (required == 0) throw std::invalid_argument("the donor cloth names no bone node, so the fit cannot be checked");
  if (!missing.empty()) throw std::invalid_argument("the NIF lacks bone nodes the donor cloth uses: " + missing);
}

}  // namespace

std::vector<std::byte> nif_with_donor_cloth(const fo4::nif::NifFile& target, const fo4::nif::NifFile& donor) {
  namespace wd = fo4::nif::write_detail;
  if (nif_cloth_count(target) != 0) throw std::invalid_argument("the NIF already has cloth");
  const std::size_t count = nif_cloth_count(donor);
  if (count == 0) throw std::invalid_argument("the donor NIF has no cloth");
  for (std::size_t i = 0; i < count; ++i) require_cloth_bones(target, donor, i);

  auto model = wd::load_model(target);
  wd::require_fo4_version(model, k_cloth_type);
  if (model.roots.empty() || model.roots.front() < 0 ||
      static_cast<std::size_t>(model.roots.front()) >= model.blocks.size()) {
    throw std::invalid_argument("the NIF has no root node to hold the cloth");
  }
  const auto root = static_cast<std::uint32_t>(model.roots.front());
  bool root_is_node = false;
  for (const auto& node : target.nodes()) root_is_node = root_is_node || node.block == root;
  if (!root_is_node || model.blocks[root].size() < 8) {
    throw std::invalid_argument("the NIF has no root node to hold the cloth");
  }

  auto type = static_cast<std::size_t>(0);
  while (type < model.block_types.size() && model.block_types[type] != k_cloth_type) ++type;
  if (type == model.block_types.size()) model.block_types.emplace_back(k_cloth_type);

  for (const auto& info : donor.blocks()) {
    if (info.type != k_cloth_type) continue;
    const auto source = std::span<const std::byte>(donor.bytes()).subspan(info.offset, info.size);
    wd::Bytes block(source.begin(), source.end());
    const auto name = wd::read_int<std::int32_t>(block, 0);
    const bool named = name >= 0 && static_cast<std::size_t>(name) < donor.strings().size();
    wd::write_int(block, 0, named ? wd::intern_string(model, donor.strings()[name]) : std::int32_t{-1});

    auto& holder = model.blocks[root];
    const auto refs = wd::read_int<std::uint32_t>(holder, 4);
    if (refs > (holder.size() - 8) / 4) throw fo4::parse_error(4, "root extra data list exceeds its block");
    wd::Bytes ref;
    wd::append_int(ref, static_cast<std::int32_t>(model.blocks.size()));
    holder.insert(holder.begin() + static_cast<std::ptrdiff_t>(8 + 4 * refs), ref.begin(), ref.end());
    wd::write_int(holder, 4, refs + 1);

    model.block_type_index.push_back(static_cast<std::uint16_t>(type));
    model.blocks.push_back(std::move(block));
  }
  return wd::serialize(model);
}

}  // namespace fo4::cloth
