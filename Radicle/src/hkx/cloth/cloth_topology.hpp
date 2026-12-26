#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string_view>
#include <vector>

#include "cloth_graph.hpp"

namespace fo4::cloth::detail {

inline constexpr std::string_view k_standard = "hclStandardLinkConstraintSet";
inline constexpr std::string_view k_stretch = "hclStretchLinkConstraintSet";
inline constexpr std::string_view k_bend_link = "hclBendLinkConstraintSet";
inline constexpr std::string_view k_bend = "hclBendStiffnessConstraintSet";
inline constexpr std::string_view k_compressible = "hclCompressibleLinkConstraintSet";
inline constexpr std::string_view k_local = "hclLocalRangeConstraintSet";

struct SetShape {
  std::string_view list;
  std::string_view element;
};

std::optional<SetShape> set_shape(std::string_view class_name);

struct Elements {
  std::size_t offset{0};
  std::size_t count{0};
  std::size_t size{0};
};

Elements elements_of(const HknpPackObject& object, const SetShape& shape);
std::vector<std::byte> element_bytes(const HknpPackObject& object, const Elements& rows);
void keep_elements(HknpPackObject& object, const SetShape& shape, const std::set<std::size_t>& gone);
// Answers the byte offset of the appended element.
std::size_t append_element(HknpPackObject& object, const SetShape& shape, const std::vector<std::byte>& element);

// The stored stiffness is the painted value divided by this.
float mass_factor(const HknpPackObject& object, const SetShape& shape, std::size_t at,
                  const std::vector<Particle>& particles);

void add_bend(HknpPackfile& pack, const SimCloth& cloth, std::size_t set_object, std::size_t a, std::size_t b,
              float painted);
void add_particle(HknpPackfile& pack, const SimCloth& cloth, std::size_t triangle);
void remove_particles(HknpPackfile& pack, const SimCloth& cloth, const std::set<std::size_t>& gone);
// Requires source_object to be a collidable some sim cloth of this file already uses.
void add_capsule(HknpPackfile& pack, const SimCloth& cloth, std::size_t source_object);
void remove_capsule(HknpPackfile& pack, const SimCloth& cloth, std::size_t object);

}  // namespace fo4::cloth::detail
