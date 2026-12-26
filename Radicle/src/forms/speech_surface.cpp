#include "fo4/forms/speech_surface.hpp"
#include "form_io.hpp"

#include "fo4/plugin_core/container.hpp"

#include <algorithm>

namespace fo4::forms {
namespace {

constexpr std::uint32_t k_max_material_parent_hops = 16;

const env::RecordRef* active_winner(const env::Environment& env, const FormKey& key, Signature expected) {
  const auto* ref = env.winner(key);
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted() ||
      ref->record->header.signature != expected) {
    return nullptr;
  }
  return ref;
}

std::optional<float> read_gmst_float(const env::Environment& env, std::string_view editor_id) {
  const auto* ref = env.find_by_editor_id(editor_id, fo4::sig("GMST"));
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) {
    return std::nullopt;
  }
  const auto* data = find_subrecord(*ref->record, sig_data);
  return (data != nullptr && data->data.size() >= 4) ? std::optional<float>{fio::read_le<float>(data->data, 0)} : std::nullopt;
}

void fill_impact_details(const env::Environment& env, const FormKey& impact_key, SurfaceImpactLookupResult& out) {
  out.impact = impact_key;
  const auto* ipct = active_winner(env, impact_key, fo4::sig("IPCT"));
  if (ipct == nullptr) {
    return;
  }
  out.sound1 = fio::env_read_link(env, *ipct, sig_snam);
  out.sound2 = fio::env_read_link(env, *ipct, sig_nam1);
  out.hazard = fio::env_read_link(env, *ipct, sig_nam2);
  out.explosion = fio::env_read_link(env, *ipct, sig_nam3);
  out.texture_set = fio::env_read_link(env, *ipct, sig_dnam);
  if (const auto* d = find_subrecord(*ipct->record, sig_data); d && d->data.size() >= 20) {
    out.sound_level = fio::read_le<std::uint32_t>(d->data, 16);
  }
}

std::optional<FormKey> find_impact_in_ipds(const env::Environment& env, const env::RecordRef& ipds,
                                           const FormKey& material_key) {
  for (const auto& sub : ipds.record->subrecords) {
    if (sub.signature != sig_pnam || sub.data.size() < 8) {
      continue;
    }
    if (env.resolve_link(ipds, RawFormId{fio::read_le<std::uint32_t>(sub.data, 0)}) == material_key) {
      const auto k = env.resolve_link(ipds, RawFormId{fio::read_le<std::uint32_t>(sub.data, 4)});
      if (!k.owner().empty()) {
        return k;
      }
    }
  }
  return std::nullopt;
}

void fill_dial_data(const Record& dial, DialogueSpeechCheckInfo& out) {
  if (const auto* d = find_subrecord(dial, sig_data); d && d->data.size() >= 4) {
    out.topic_category = fio::u8_at(d->data, 1);
    out.topic_subtype = fio::read_le<std::uint16_t>(d->data, 2);
  }
}

}  // namespace

SpeechCheckCurve decode_speech_check_curve(const env::Environment& environment) {
  SpeechCheckCurve out{};
  auto record_val = [&](float val, float& target, std::uint32_t bit) {
    target = val;
    out.present_mask |= bit;
    ++out.gmst_found_count;
  };
  auto apply = [&](std::string_view name, float& target, std::uint32_t bit) {
    if (const auto v = read_gmst_float(environment, name)) {
      record_val(*v, target, bit);
    }
  };
  const auto c = env::decode_speech_challenge_chances(environment);
  if (c.has_easy) {
    record_val(c.easy_chance, out.easy_chance, SpeechCheckCurve::k_bit_easy_chance);
  }
  if (c.has_medium) {
    record_val(c.medium_chance, out.medium_chance, SpeechCheckCurve::k_bit_medium_chance);
  }
  if (c.has_hard) {
    record_val(c.hard_chance, out.hard_chance, SpeechCheckCurve::k_bit_hard_chance);
  }
  apply("fSpeechChallengeMinChance", out.min_chance, SpeechCheckCurve::k_bit_min_chance);
  apply("fSpeechChallengeMaxChance", out.max_chance, SpeechCheckCurve::k_bit_max_chance);
  apply("fSpeechChallengeCharismaMult", out.charisma_mult, SpeechCheckCurve::k_bit_charisma_mult);
  apply("fSpeechChallengeDifficultyEasy", out.difficulty_easy, SpeechCheckCurve::k_bit_difficulty_easy);
  apply("fSpeechChallengeDifficultyMedium", out.difficulty_medium, SpeechCheckCurve::k_bit_difficulty_medium);
  apply("fSpeechChallengeDifficultyHard", out.difficulty_hard, SpeechCheckCurve::k_bit_difficulty_hard);
  return out;
}

DialogueSpeechCheckInfo decode_dialogue_speech_check(const env::Environment& environment, const env::RecordRef& record) {
  if (record.record == nullptr ||
      (record.record->header.signature != sig_info && record.record->header.signature != sig_dial)) {
    throw SpeechSurfaceError("expected INFO or DIAL record");
  }
  DialogueSpeechCheckInfo out{};
  out.record = record.record->form_key;
  if (record.record->header.signature == sig_dial) {
    out.topic = record.record->form_key;
    fill_dial_data(*record.record, out);
    return out;
  }
  if (const auto* incc = find_subrecord(*record.record, fo4::sig("INCC"))) {
    if (incc->data.size() < 4) {
      throw SpeechSurfaceError("malformed INCC subrecord: expected at least 4 bytes");
    }
    const auto raw = fio::read_le<std::uint32_t>(incc->data, 0);
    if (raw > 7u) {
      throw SpeechSurfaceError("invalid INCC speech challenge difficulty value");
    }
    out.difficulty = static_cast<SpeechChallengeDifficulty>(raw);
    out.has_challenge = (raw != 0u);
    out.repeatable = (raw >= 5u && raw <= 7u);
  }
  if (const auto* enam = find_subrecord(*record.record, sig_enam); enam && enam->data.size() >= 2) {
    out.info_flags = fio::read_le<std::uint16_t>(enam->data, 0);
  }
  if (const auto topic = fio::env_read_link(environment, record, fo4::sig("TPIC"))) {
    out.topic = topic;
    if (const auto* dial = active_winner(environment, *topic, sig_dial)) {
      fill_dial_data(*dial->record, out);
    }
  }
  return out;
}

float evaluate_speech_check_chance(const SpeechCheckCurve& curve, SpeechChallengeDifficulty diff,
                                   float charisma) noexcept {
  float base = 1.0F;
  switch (diff) {
    case SpeechChallengeDifficulty::none:
    case SpeechChallengeDifficulty::always_succeeds: return 1.0F;
    case SpeechChallengeDifficulty::easy:
    case SpeechChallengeDifficulty::easy_repeatable: base = curve.easy_chance; break;
    case SpeechChallengeDifficulty::medium:
    case SpeechChallengeDifficulty::medium_repeatable: base = curve.medium_chance; break;
    case SpeechChallengeDifficulty::hard:
    case SpeechChallengeDifficulty::hard_repeatable: base = curve.hard_chance; break;
  }
  const float lo = std::min(curve.min_chance, curve.max_chance);
  const float hi = std::max(curve.min_chance, curve.max_chance);
  return std::clamp(base + charisma * curve.charisma_mult, lo, hi);
}

SurfaceMaterialInfo decode_surface_material(const env::Environment& environment, const env::RecordRef& material) {
  if (material.record == nullptr || material.record->header.signature != fo4::sig("MATT")) {
    throw SpeechSurfaceError("expected MATT record");
  }
  SurfaceMaterialInfo out{};
  out.material = material.record->form_key;
  out.parent_material = fio::env_read_link(environment, material, sig_pnam);
  out.havok_impact_set = fio::env_read_link(environment, material, fo4::sig("HNAM"));
  if (const auto* s = find_subrecord(*material.record, sig_bnam); s && s->data.size() >= 4) {
    out.buoyancy = fio::read_le<float>(s->data, 0);
  }
  if (const auto* s = find_subrecord(*material.record, sig_fnam); s && s->data.size() >= 4) {
    out.flags = fio::read_le<std::uint32_t>(s->data, 0);
  }
  if (const auto* s = find_subrecord(*material.record, sig_mnam)) {
    out.material_name = zstring_lossy(s->data);
  }
  return out;
}

SurfaceImpactLookupResult lookup_surface_impact(const env::Environment& env, const FormKey& material_key,
                                                const FormKey& impact_set_key) {
  SurfaceImpactLookupResult out{};
  if (material_key.owner().empty()) {
    return out;
  }
  FormKey ipds_key = impact_set_key;
  if (ipds_key.owner().empty()) {
    if (const auto* matt = active_winner(env, material_key, fo4::sig("MATT"))) {
      if (const auto h = fio::env_read_link(env, *matt, fo4::sig("HNAM"))) {
        ipds_key = *h;
      }
    }
  }
  const auto* ipds = ipds_key.owner().empty() ? nullptr : active_winner(env, ipds_key, sig_ipds);
  if (ipds == nullptr) {
    return out;
  }

  out.impact_set = ipds_key;
  FormKey current = material_key;
  std::vector<FormKey> visited;
  visited.reserve(k_max_material_parent_hops + 1);
  for (std::uint32_t hop = 0; hop <= k_max_material_parent_hops && !current.owner().empty(); ++hop) {
    if (std::find(visited.begin(), visited.end(), current) != visited.end()) {
      break;
    }
    visited.push_back(current);
    if (const auto impact = find_impact_in_ipds(env, *ipds, current)) {
      out.found = true;
      out.matched_material = current;
      out.parent_hops = hop;
      fill_impact_details(env, *impact, out);
      return out;
    }
    const auto* matt = active_winner(env, current, fo4::sig("MATT"));
    const auto parent = matt ? fio::env_read_link(env, *matt, sig_pnam) : std::nullopt;
    if (!parent) {
      break;
    }
    current = *parent;
  }
  return out;
}

SurfaceImpactLookupResult lookup_surface_footstep(const env::Environment& env, const FormKey& material_key,
                                                  const FormKey& footstep_set_key, FootstepMoveKind move_kind,
                                                  std::uint32_t step_index) {
  SurfaceImpactLookupResult out{};
  if (material_key.owner().empty() || footstep_set_key.owner().empty()) {
    return out;
  }
  const auto* fsts = active_winner(env, footstep_set_key, fo4::sig("FSTS"));
  if (fsts == nullptr) {
    return out;
  }
  const auto* xcnt = find_subrecord(*fsts->record, sig_xcnt);
  const auto* data = find_subrecord(*fsts->record, sig_data);
  if (xcnt == nullptr || xcnt->data.size() < 20 || data == nullptr || data->data.size() < 4) {
    return out;
  }

  std::uint32_t counts[5]{};
  for (std::size_t i = 0; i < 5; ++i) {
    counts[i] = fio::read_le<std::uint32_t>(xcnt->data, i * 4);
  }
  std::size_t bucket = static_cast<std::size_t>(move_kind) >= 5u ? 0u : static_cast<std::size_t>(move_kind);
  if (counts[bucket] == 0u && counts[0] > 0u) {
    bucket = 0u;
  }
  if (counts[bucket] == 0u) {
    return out;
  }
  std::size_t offset = 0;
  for (std::size_t i = 0; i < bucket; ++i) {
    offset += counts[i];
  }
  const std::size_t chosen = offset + (static_cast<std::size_t>(step_index) % counts[bucket]);
  if (chosen >= data->data.size() / 4) {
    return out;
  }

  const auto fstp_key = env.resolve_link(*fsts, RawFormId{fio::read_le<std::uint32_t>(data->data, chosen * 4)});
  const auto* fstp = fstp_key.owner().empty() ? nullptr : active_winner(env, fstp_key, fo4::sig("FSTP"));
  const auto ipds_key = fstp ? fio::env_read_link(env, *fstp, sig_data) : std::nullopt;
  return ipds_key ? lookup_surface_impact(env, material_key, *ipds_key) : out;
}

}  // namespace fo4::forms
