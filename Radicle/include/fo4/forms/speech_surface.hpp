#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/ui_hud_barter_decoders.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace fo4::forms {

class SpeechSurfaceError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class SpeechChallengeDifficulty : std::uint8_t {
  none = 0,
  easy = 1,
  medium = 2,
  hard = 3,
  always_succeeds = 4,
  easy_repeatable = 5,
  medium_repeatable = 6,
  hard_repeatable = 7,
};

struct SpeechCheckCurve {
  static constexpr std::uint32_t k_bit_easy_chance = 1u << 0;
  static constexpr std::uint32_t k_bit_medium_chance = 1u << 1;
  static constexpr std::uint32_t k_bit_hard_chance = 1u << 2;
  static constexpr std::uint32_t k_bit_min_chance = 1u << 3;
  static constexpr std::uint32_t k_bit_max_chance = 1u << 4;
  static constexpr std::uint32_t k_bit_charisma_mult = 1u << 5;
  static constexpr std::uint32_t k_bit_difficulty_easy = 1u << 6;
  static constexpr std::uint32_t k_bit_difficulty_medium = 1u << 7;
  static constexpr std::uint32_t k_bit_difficulty_hard = 1u << 8;

  float easy_chance{env::SpeechChallengeCurveDefaults::easy_chance};
  float medium_chance{env::SpeechChallengeCurveDefaults::medium_chance};
  float hard_chance{env::SpeechChallengeCurveDefaults::hard_chance};
  float min_chance{0.05F};
  float max_chance{1.0F};
  float charisma_mult{0.15F};
  float difficulty_easy{1.0F};
  float difficulty_medium{2.0F};
  float difficulty_hard{3.0F};
  std::uint32_t present_mask{0};
  std::uint32_t gmst_found_count{0};
};

struct DialogueSpeechCheckInfo {
  FormKey record{};
  SpeechChallengeDifficulty difficulty{SpeechChallengeDifficulty::none};
  bool has_challenge{false};
  bool repeatable{false};
  std::uint16_t info_flags{0};
  std::uint8_t topic_category{0};
  std::uint16_t topic_subtype{0};
  std::optional<FormKey> topic;
};

enum class FootstepMoveKind : std::uint8_t {
  walk = 0,
  run = 1,
  sprint = 2,
  sneak = 3,
  swim = 4,
};

struct SurfaceMaterialInfo {
  FormKey material{};
  std::optional<FormKey> parent_material;
  std::optional<FormKey> havok_impact_set;
  float buoyancy{0.0F};
  std::uint32_t flags{0};
  std::string material_name;
};

struct SurfaceImpactLookupResult {
  bool found{false};
  FormKey matched_material{};
  std::uint32_t parent_hops{0};
  FormKey impact_set{};
  FormKey impact{};
  std::optional<FormKey> sound1;
  std::optional<FormKey> sound2;
  std::optional<FormKey> hazard;
  std::optional<FormKey> explosion;
  std::optional<FormKey> texture_set;
  std::uint32_t sound_level{0};
};

SpeechCheckCurve decode_speech_check_curve(const env::Environment& environment);
DialogueSpeechCheckInfo decode_dialogue_speech_check(const env::Environment& environment,
                                                     const env::RecordRef& record);
float evaluate_speech_check_chance(const SpeechCheckCurve& curve,
                                   SpeechChallengeDifficulty difficulty,
                                   float charisma) noexcept;

SurfaceMaterialInfo decode_surface_material(const env::Environment& environment, const env::RecordRef& material);
SurfaceImpactLookupResult lookup_surface_impact(const env::Environment& environment,
                                                const FormKey& material_key,
                                                const FormKey& impact_set_key);
SurfaceImpactLookupResult lookup_surface_footstep(const env::Environment& environment,
                                                  const FormKey& material_key,
                                                  const FormKey& footstep_set_key,
                                                  FootstepMoveKind move_kind,
                                                  std::uint32_t step_index);

}  // namespace fo4::forms
