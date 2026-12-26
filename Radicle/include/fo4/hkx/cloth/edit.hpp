#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"

namespace fo4::cloth {

// Invariant: cloth and collidable numbers are the positions of hclSimClothData and hclCollidable objects in packfile order.
std::string describe_cloth_json(const fo4::nif::HknpPackfile& pack);

// Requires {"ops":[...]}; ops apply in order and pack is unchanged when any of them is refused.
void apply_cloth_ops(fo4::nif::HknpPackfile& pack, std::string_view ops_json);

// Constraint: an offline approximation of the game solver for preview only; positions are flat xyz per particle per frame.
std::string simulate_cloth_json(const fo4::nif::HknpPackfile& pack, std::string_view options_json);

std::size_t nif_cloth_count(const fo4::nif::NifFile& nif);

std::vector<std::byte> nif_cloth_payload(const fo4::nif::NifFile& nif, std::size_t cloth_index);

// Invariant: only the chosen BSClothExtraData block's payload and length change.
std::vector<std::byte> nif_with_cloth_payload(const fo4::nif::NifFile& nif, std::size_t cloth_index,
                                              std::span<const std::byte> payload);

// Requires a target without cloth that carries every donor bone node the cloth skeleton names.
std::vector<std::byte> nif_with_donor_cloth(const fo4::nif::NifFile& target, const fo4::nif::NifFile& donor);

// Requires {"pinFraction":f}; optional meshBlock, renderBlocks, anchor and maxDistance.
std::vector<std::byte> nif_with_generated_cloth(const fo4::nif::NifFile& target, const fo4::nif::NifFile& donor,
                                                const fo4::nif::NifFile& mesh, std::string_view options_json);

}  // namespace fo4::cloth
