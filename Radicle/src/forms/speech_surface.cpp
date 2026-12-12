#include "fo4/forms/speech_surface.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::forms {
namespace {

const Signature k_sig_gmst = Signature::from_string("GMST");
const Signature k_sig_dial = Signature::from_string("DIAL");
const Signature k_sig_info = Signature::from_string("INFO");
const Signature k_sig_matt = Signature::from_string("MATT");
const Signature k_sig_fsts = Signature::from_string("FSTS");
const Signature k_sig_fstp = Signature::from_string("FSTP");
const Signature k_sig_ipds = Signature::from_string("IPDS");
const Signature k_sig_ipct = Signature::from_string("IPCT");

const Signature k_sig_data = Signature::from_string("DATA");
const Signature k_sig_incc = Signature::from_string("INCC");
const Signature k_sig_enam = Signature::from_string("ENAM");
const Signature k_sig_tpic = Signature::from_string("TPIC");
const Signature k_sig_pnam = Signature::from_string("PNAM");
const Signature k_sig_mnam = Signature::from_string("MNAM");
const Signature k_sig_bnam = Signature::from_string("BNAM");
const Signature k_sig_fnam = Signature::from_string("FNAM");
const Signature k_sig_hnam = Signature::from_string("HNAM");
const Signature k_sig_xcnt = Signature::from_string("XCNT");
const Signature k_sig_snam = Signature::from_string("SNAM");
const Signature k_sig_nam1 = Signature::from_string("NAM1");
const Signature k_sig_nam2 = Signature::from_string("NAM2");
const Signature k_sig_nam3 = Signature::from_string("NAM3");
const Signature k_sig_dnam = Signature::from_string("DNAM");

constexpr std::uint32_t k_max_material_parent_hops = 16;

template <typename T>
T read_le(std::span<const std::byte> data, std::size_t offset) {
  T value{};
  std::memcpy(&value, data.data() + offset, sizeof(T));
  return value;
}

std::optional<float> read_gmst_float(const env::Environment& env, std::string_view editor_id) {
  const auto* ref = env.find_by_editor_id(editor_id, k_sig_gmst);
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) {
    return std::nullopt;
  }
  const auto* data = find_subrecord(*ref->record, k_sig_data);
  if (data == nullptr || data->data.size() < 4) return std::nullopt;
  return read_le<float>(data->data, 0);
}

std::optional<FormKey> read_link_subrecord(const env::Environment& env,
                                           const env::RecordRef& ref,
                                           Signature tag) {
  const auto* sub = find_subrecord(*ref.record, tag);
  if (sub == nullptr || sub->data.size() < 4) return std::nullopt;
  const auto key = env.resolve_link(ref, RawFormId{read_le<std::uint32_t>(sub->data, 0)});
  if (key.owner().empty()) return std::nullopt;
  return key;
}

void fill_impact_details(const env::Environment& env,
                         const FormKey& impact_key,
                         SurfaceImpactLookupResult& out) {
  out.impact = impact_key;
  const auto* ipct_ref = env.winner(impact_key);
  if (ipct_ref == nullptr || ipct_ref->record == nullptr ||
      ipct_ref->record->header.flags.is_deleted() ||
      ipct_ref->record->header.signature != k_sig_ipct) {
    return;
  }
  out.sound1 = read_link_subrecord(env, *ipct_ref, k_sig_snam);
  out.sound2 = read_link_subrecord(env, *ipct_ref, k_sig_nam1);
  out.hazard = read_link_subrecord(env, *ipct_ref, k_sig_nam2);
  out.explosion = read_link_subrecord(env, *ipct_ref, k_sig_nam3);
  out.texture_set = read_link_subrecord(env, *ipct_ref, k_sig_dnam);
  if (const auto* data = find_subrecord(*ipct_ref->record, k_sig_data)) {
    if (data->data.size() >= 20) {
      out.sound_level = read_le<std::uint32_t>(data->data, 16);
    }
  }
}

std::optional<FormKey> find_impact_in_ipds(const env::Environment& env,
                                           const env::RecordRef& ipds_ref,
                                           const FormKey& material_key) {
  for (const auto& sub : ipds_ref.record->subrecords) {
    if (sub.signature != k_sig_pnam || sub.data.size() < 8) continue;
    const auto matt_key = env.resolve_link(ipds_ref, RawFormId{read_le<std::uint32_t>(sub.data, 0)});
    if (matt_key == material_key) {
      const auto ipct_key = env.resolve_link(ipds_ref, RawFormId{read_le<std::uint32_t>(sub.data, 4)});
      if (!ipct_key.owner().empty()) return ipct_key;
    }
  }
  return std::nullopt;
}

}  // namespace

SpeechCheckCurve decode_speech_check_curve(const env::Environment& environment) {
  SpeechCheckCurve out{};
  auto apply = [&](std::string_view name, float& target, std::uint32_t bit) {
    if (const auto value = read_gmst_float(environment, name)) {
      target = *value;
      out.present_mask |= bit;
      ++out.gmst_found_count;
    }
  };

  const auto chances = env::decode_speech_challenge_chances(environment);
  if (chances.has_easy) {
    out.easy_chance = chances.easy_chance;
    out.present_mask |= SpeechCheckCurve::k_bit_easy_chance;
    ++out.gmst_found_count;
  }
  if (chances.has_medium) {
    out.medium_chance = chances.medium_chance;
    out.present_mask |= SpeechCheckCurve::k_bit_medium_chance;
    ++out.gmst_found_count;
  }
  if (chances.has_hard) {
    out.hard_chance = chances.hard_chance;
    out.present_mask |= SpeechCheckCurve::k_bit_hard_chance;
    ++out.gmst_found_count;
  }
  apply("fSpeechChallengeMinChance", out.min_chance, SpeechCheckCurve::k_bit_min_chance);
  apply("fSpeechChallengeMaxChance", out.max_chance, SpeechCheckCurve::k_bit_max_chance);
  apply("fSpeechChallengeCharismaMult", out.charisma_mult, SpeechCheckCurve::k_bit_charisma_mult);
  apply("fSpeechChallengeDifficultyEasy", out.difficulty_easy, SpeechCheckCurve::k_bit_difficulty_easy);
  apply("fSpeechChallengeDifficultyMedium", out.difficulty_medium, SpeechCheckCurve::k_bit_difficulty_medium);
  apply("fSpeechChallengeDifficultyHard", out.difficulty_hard, SpeechCheckCurve::k_bit_difficulty_hard);
  return out;
}

DialogueSpeechCheckInfo decode_dialogue_speech_check(const env::Environment& environment,
                                                     const env::RecordRef& record) {
  if (record.record == nullptr ||
      (record.record->header.signature != k_sig_info && record.record->header.signature != k_sig_dial)) {
    throw SpeechSurfaceError("expected INFO or DIAL record");
  }
  DialogueSpeechCheckInfo out{};
  out.record = record.record->form_key;

  if (record.record->header.signature == k_sig_dial) {
    out.topic = record.record->form_key;
    if (const auto* data = find_subrecord(*record.record, k_sig_data)) {
      if (data->data.size() >= 4) {
        out.topic_category = std::to_integer<std::uint8_t>(data->data[1]);
        out.topic_subtype = read_le<std::uint16_t>(data->data, 2);
      }
    }
    return out;
  }

  if (const auto* incc = find_subrecord(*record.record, k_sig_incc)) {
    if (incc->data.size() < 4) {
      throw SpeechSurfaceError("malformed INCC subrecord: expected at least 4 bytes");
    }
    const auto raw = read_le<std::uint32_t>(incc->data, 0);
    if (raw > 7u) {
      throw SpeechSurfaceError("invalid INCC speech challenge difficulty value");
    }
    out.difficulty = static_cast<SpeechChallengeDifficulty>(raw);
    out.has_challenge = (raw != 0u);
    out.repeatable = (raw >= 5u && raw <= 7u);
  }
  if (const auto* enam = find_subrecord(*record.record, k_sig_enam)) {
    if (enam->data.size() >= 2) {
      out.info_flags = read_le<std::uint16_t>(enam->data, 0);
    }
  }
  if (const auto topic_key = read_link_subrecord(environment, record, k_sig_tpic)) {
    out.topic = topic_key;
    if (const auto* dial = environment.winner(*topic_key);
        dial != nullptr && dial->record != nullptr &&
        dial->record->header.signature == k_sig_dial &&
        !dial->record->header.flags.is_deleted()) {
      if (const auto* data = find_subrecord(*dial->record, k_sig_data)) {
        if (data->data.size() >= 4) {
          out.topic_category = std::to_integer<std::uint8_t>(data->data[1]);
          out.topic_subtype = read_le<std::uint16_t>(data->data, 2);
        }
      }
    }
  }
  return out;
}

float evaluate_speech_check_chance(const SpeechCheckCurve& curve,
                                   SpeechChallengeDifficulty difficulty,
                                   float charisma) noexcept {
  float base = 1.0F;
  switch (difficulty) {
    case SpeechChallengeDifficulty::none:
    case SpeechChallengeDifficulty::always_succeeds:
      return 1.0F;
    case SpeechChallengeDifficulty::easy:
    case SpeechChallengeDifficulty::easy_repeatable:
      base = curve.easy_chance;
      break;
    case SpeechChallengeDifficulty::medium:
    case SpeechChallengeDifficulty::medium_repeatable:
      base = curve.medium_chance;
      break;
    case SpeechChallengeDifficulty::hard:
    case SpeechChallengeDifficulty::hard_repeatable:
      base = curve.hard_chance;
      break;
  }
  const float raw = base + charisma * curve.charisma_mult;
  const float lo = std::min(curve.min_chance, curve.max_chance);
  const float hi = std::max(curve.min_chance, curve.max_chance);
  return std::clamp(raw, lo, hi);
}

SurfaceMaterialInfo decode_surface_material(const env::Environment& environment, const env::RecordRef& material) {
  if (material.record == nullptr || material.record->header.signature != k_sig_matt) {
    throw SpeechSurfaceError("expected MATT record");
  }
  SurfaceMaterialInfo out{};
  out.material = material.record->form_key;
  out.parent_material = read_link_subrecord(environment, material, k_sig_pnam);
  out.havok_impact_set = read_link_subrecord(environment, material, k_sig_hnam);
  if (const auto* bnam = find_subrecord(*material.record, k_sig_bnam)) {
    if (bnam->data.size() >= 4) out.buoyancy = read_le<float>(bnam->data, 0);
  }
  if (const auto* fnam = find_subrecord(*material.record, k_sig_fnam)) {
    if (fnam->data.size() >= 4) out.flags = read_le<std::uint32_t>(fnam->data, 0);
  }
  if (const auto* mnam = find_subrecord(*material.record, k_sig_mnam)) {
    out.material_name = zstring_lossy(mnam->data);
  }
  return out;
}

SurfaceImpactLookupResult lookup_surface_impact(const env::Environment& environment,
                                                const FormKey& material_key,
                                                const FormKey& impact_set_key) {
  SurfaceImpactLookupResult out{};
  if (material_key.owner().empty()) return out;

  FormKey effective_ipds = impact_set_key;
  if (effective_ipds.owner().empty()) {
    const auto* matt_ref = environment.winner(material_key);
    if (matt_ref != nullptr && matt_ref->record != nullptr &&
        matt_ref->record->header.signature == k_sig_matt &&
        !matt_ref->record->header.flags.is_deleted()) {
      if (const auto hnam = read_link_subrecord(environment, *matt_ref, k_sig_hnam)) {
        effective_ipds = *hnam;
      }
    }
  }
  if (effective_ipds.owner().empty()) return out;

  const auto* ipds_ref = environment.winner(effective_ipds);
  if (ipds_ref == nullptr || ipds_ref->record == nullptr ||
      ipds_ref->record->header.flags.is_deleted() ||
      ipds_ref->record->header.signature != k_sig_ipds) {
    return out;
  }

  out.impact_set = effective_ipds;
  FormKey current = material_key;
  std::vector<FormKey> visited;
  visited.reserve(k_max_material_parent_hops + 1);

  for (std::uint32_t hop = 0; hop <= k_max_material_parent_hops && !current.owner().empty(); ++hop) {
    if (std::find(visited.begin(), visited.end(), current) != visited.end()) break;
    visited.push_back(current);

    if (const auto impact_key = find_impact_in_ipds(environment, *ipds_ref, current)) {
      out.found = true;
      out.matched_material = current;
      out.parent_hops = hop;
      fill_impact_details(environment, *impact_key, out);
      return out;
    }

    const auto* matt_ref = environment.winner(current);
    if (matt_ref == nullptr || matt_ref->record == nullptr ||
        matt_ref->record->header.flags.is_deleted() ||
        matt_ref->record->header.signature != k_sig_matt) {
      break;
    }
    const auto parent = read_link_subrecord(environment, *matt_ref, k_sig_pnam);
    if (!parent) break;
    current = *parent;
  }
  return out;
}

SurfaceImpactLookupResult lookup_surface_footstep(const env::Environment& environment,
                                                  const FormKey& material_key,
                                                  const FormKey& footstep_set_key,
                                                  FootstepMoveKind move_kind,
                                                  std::uint32_t step_index) {
  SurfaceImpactLookupResult out{};
  if (material_key.owner().empty() || footstep_set_key.owner().empty()) return out;

  const auto* fsts_ref = environment.winner(footstep_set_key);
  if (fsts_ref == nullptr || fsts_ref->record == nullptr ||
      fsts_ref->record->header.flags.is_deleted() ||
      fsts_ref->record->header.signature != k_sig_fsts) {
    return out;
  }

  const auto* xcnt = find_subrecord(*fsts_ref->record, k_sig_xcnt);
  const auto* data = find_subrecord(*fsts_ref->record, k_sig_data);
  if (xcnt == nullptr || xcnt->data.size() < 20 || data == nullptr || data->data.size() < 4) {
    return out;
  }

  std::uint32_t counts[5]{};
  for (std::size_t i = 0; i < 5; ++i) {
    counts[i] = read_le<std::uint32_t>(xcnt->data, i * 4);
  }
  const std::size_t total_steps = data->data.size() / 4;
  std::size_t bucket = static_cast<std::size_t>(move_kind);
  if (bucket >= 5u) bucket = 0u;
  if (counts[bucket] == 0u && counts[0] > 0u) bucket = 0u;
  if (counts[bucket] == 0u) return out;

  std::size_t offset_steps = 0;
  for (std::size_t i = 0; i < bucket; ++i) offset_steps += counts[i];
  const std::size_t chosen = offset_steps + (static_cast<std::size_t>(step_index) % counts[bucket]);
  if (chosen >= total_steps) return out;

  const auto fstp_key = environment.resolve_link(*fsts_ref, RawFormId{read_le<std::uint32_t>(data->data, chosen * 4)});
  if (fstp_key.owner().empty()) return out;

  const auto* fstp_ref = environment.winner(fstp_key);
  if (fstp_ref == nullptr || fstp_ref->record == nullptr ||
      fstp_ref->record->header.flags.is_deleted() ||
      fstp_ref->record->header.signature != k_sig_fstp) {
    return out;
  }

  const auto ipds_key = read_link_subrecord(environment, *fstp_ref, k_sig_data);
  if (!ipds_key) return out;
  return lookup_surface_impact(environment, material_key, *ipds_key);
}

}  // namespace fo4::forms
