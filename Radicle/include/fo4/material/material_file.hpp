#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::material {

enum class MaterialFormat : std::uint8_t { bgsm, bgem };

enum class FieldType : std::uint8_t { boolean, u8, u32, f32, color3, string };

struct RawBool {
  std::uint8_t raw{0};
  bool operator==(const RawBool&) const = default;
};

struct Color3 {
  float r{0.0F};
  float g{0.0F};
  float b{0.0F};
  bool operator==(const Color3&) const = default;
};

using FieldValue = std::variant<RawBool, std::uint8_t, std::uint32_t, float, Color3, std::string>;

struct MaterialField {
  std::string name;
  FieldValue value;

  FieldType type() const noexcept { return static_cast<FieldType>(value.index()); }
};

struct MaterialFile {
  MaterialFormat format{MaterialFormat::bgsm};
  std::vector<MaterialField> fields;
  std::vector<std::byte> trailing;

  std::uint32_t version() const;
};

MaterialFile read_material_file(std::span<const std::byte> bytes);
std::vector<std::byte> write_material_file(const MaterialFile& file);

const MaterialField* find_field(const MaterialFile& file, std::string_view name) noexcept;
MaterialField* find_field(MaterialFile& file, std::string_view name) noexcept;

// Constraint: string views borrow from the MaterialFile and must not outlive it; absent fields keep these defaults.
struct MaterialHeaderView {
  std::uint32_t version{0};
  std::array<float, 2> uv_offset{0.0F, 0.0F};
  std::array<float, 2> uv_scale{1.0F, 1.0F};
  float alpha{1.0F};
  std::uint8_t alpha_blend_mode{0};
  std::uint32_t blend_src{0};
  std::uint32_t blend_dst{0};
  bool alpha_test{false};
  std::uint8_t alpha_test_ref{0};
  bool z_buffer_write{false};
  bool z_buffer_test{false};
  bool decal{false};
  bool two_sided{false};
};

struct BgsmView {
  MaterialHeaderView header;
  std::string_view diffuse, normal, smooth_spec, greyscale, glow, envmap, inner_layer, wrinkles, displacement, specular,
      lighting, flow, distance_field_alpha;
  std::string_view root_material_path;
  bool specular_enabled{false};
  Color3 specular_color;
  float specular_mult{0.0F};
  float smoothness{0.0F};
  bool emit_enabled{false};
  Color3 emittance_color;
  float emittance_mult{0.0F};
  bool glowmap{false};
  bool hair{false};
  Color3 hair_tint_color;
  bool skin_tint{false};
  bool pbr{false};
};

struct BgemView {
  MaterialHeaderView header;
  std::string_view base, grayscale, envmap, normal, envmap_mask, specular, lighting, glow;
  bool blood_enabled{false};
  bool effect_lighting_enabled{false};
  bool falloff_enabled{false};
  bool falloff_color_enabled{false};
  bool soft_enabled{false};
  Color3 base_color;
  float base_color_scale{0.0F};
  std::array<float, 2> falloff_angles{0.0F, 0.0F};
  std::array<float, 2> falloff_opacities{0.0F, 0.0F};
  float lighting_influence{0.0F};
  float soft_depth{0.0F};
  Color3 emittance_color;
  bool glowmap{false};
};

std::optional<BgsmView> as_bgsm(const MaterialFile& file);
std::optional<BgemView> as_bgem(const MaterialFile& file);

std::string_view text(std::string_view raw) noexcept;
bool set_text(MaterialFile& file, std::string_view name, std::string_view value);
void check_settable(std::string_view name);

template <typename T>
std::optional<T> get_field(const MaterialFile& file, std::string_view name) {
  const auto* field = find_field(file, name);
  if (field == nullptr) {
    return std::nullopt;
  }
  if constexpr (std::is_same_v<T, bool>) {
    const auto* raw = std::get_if<RawBool>(&field->value);
    if (raw == nullptr) {
      return std::nullopt;
    }
    return raw->raw != 0;
  } else {
    const auto* value = std::get_if<T>(&field->value);
    if (value == nullptr) {
      return std::nullopt;
    }
    return *value;
  }
}

template <typename T>
bool set_field(MaterialFile& file, std::string_view name, T value) {
  check_settable(name);
  auto* field = find_field(file, name);
  if (field == nullptr) {
    return false;
  }
  if constexpr (std::is_same_v<T, bool>) {
    if (!std::holds_alternative<RawBool>(field->value)) {
      return false;
    }
    field->value = RawBool{static_cast<std::uint8_t>(value ? 1 : 0)};
  } else {
    if (!std::holds_alternative<T>(field->value)) {
      return false;
    }
    field->value = std::move(value);
  }
  return true;
}

}  // namespace fo4::material
