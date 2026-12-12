#include "fo4/forms/scene_read.hpp"

#include "fo4/plugin_core/scene_layout.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>

namespace fo4::forms {

namespace {

template <class T>
T read_at(const Subrecord& subrecord, std::size_t offset) {
  T value{};
  if (offset + sizeof(T) <= subrecord.data.size()) {
    std::memcpy(&value, subrecord.data.data() + offset, sizeof(T));
  }
  return value;
}

bool sized(const Subrecord& subrecord, std::size_t size) { return subrecord.data.size() == size; }

std::optional<float> float_at(const Subrecord& subrecord, std::size_t offset) {
  if (offset + sizeof(float) > subrecord.data.size()) return std::nullopt;
  return read_at<float>(subrecord, offset);
}

SceneQuestStages quest_stages(const Subrecord& subrecord) {
  return SceneQuestStages{read_at<std::int16_t>(subrecord, 0), read_at<std::int16_t>(subrecord, 2)};
}

const Subrecord* first_in(const Record& record, std::size_t begin, std::size_t end, Signature signature) {
  for (std::size_t at = begin; at < end && at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature == signature) return &record.subrecords[at];
  }
  return nullptr;
}

std::optional<std::vector<CtdaCondition>> conditions_in(const Record& record, std::size_t begin, std::size_t end) {
  try {
    return read_ctda_conditions_in(record, begin, end);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

ScenePhaseRead read_phase(const Record& record, const env::detail::ScenePhaseSpan& span) {
  ScenePhaseRead phase;
  phase.name = first_in(record, span.open + 1, span.close, Signature::from_string("NAM0"));
  if (const auto* width = first_in(record, span.open + 1, span.close, Signature::from_string("WNAM"));
      width != nullptr && sized(*width, 4)) {
    phase.editor_width = read_at<std::uint32_t>(*width, 0);
  }
  if (const auto* flags = first_in(record, span.open + 1, span.close, Signature::from_string("FNAM"));
      flags != nullptr && sized(*flags, 2)) {
    phase.flags = read_at<std::uint16_t>(*flags, 0);
  }
  if (const auto* stages = first_in(record, span.open + 1, span.close, Signature::from_string("SCQS"));
      stages != nullptr && sized(*stages, 4)) {
    phase.quest_stages = quest_stages(*stages);
  }
  phase.start_conditions = conditions_in(record, span.open + 1, span.first_next);
  phase.completion_conditions = conditions_in(record, span.first_next + 1, span.second_next);
  return phase;
}

SceneActorRead read_actor(const Record& record, std::size_t index) {
  const auto& subs = record.subrecords;
  return SceneActorRead{read_at<std::int32_t>(subs[index], 0), read_at<std::uint32_t>(subs[index + 1], 0),
                        read_at<std::uint32_t>(subs[index + 2], 0)};
}

std::vector<std::uint32_t> topic_links(const Record& record, const env::detail::SceneActionSpan& span) {
  static constexpr std::array<const char*, 10> k_topic_tags{"DATA", "PTOP", "NTOP", "NETO", "QTOP",
                                                            "NPOT", "NNGT", "NNUT", "NQUT", "STSC"};
  std::vector<std::uint32_t> links;
  for (std::size_t at = span.open + 1; at < span.close; ++at) {
    const auto& subrecord = record.subrecords[at];
    if (!sized(subrecord, 4)) continue;
    const bool wanted = std::any_of(k_topic_tags.begin(), k_topic_tags.end(), [&](const char* tag) {
      return subrecord.signature == Signature::from_string(tag);
    });
    if (!wanted) continue;
    const auto raw = read_at<std::uint32_t>(subrecord, 0);
    if (raw == 0 || raw == 0xFFFFFFFFu) continue;
    links.push_back(raw);
  }
  return links;
}

SceneActionPayloadRead read_payload(const Record& record, std::uint16_t type,
                                    const env::detail::SceneActionSpan& span) {
  const auto& subs = record.subrecords;
  SceneActionPayloadRead payload;
  for (std::size_t at = span.header_end; at < span.close; ++at) {
    const auto& subrecord = subs[at];
    const auto tag = subrecord.signature;
    if (tag == Signature::from_string("CRIS")) {
      if (auto value = float_at(subrecord, 0)) payload.camera_fov = value;
      if (auto value = float_at(subrecord, 4)) payload.camera_rate_of_change = value;
    } else if (tag == Signature::from_string("DMAX")) {
      if (auto value = float_at(subrecord, 0)) payload.looping_max = value;
    } else if (tag == Signature::from_string("DMIN")) {
      if (auto value = float_at(subrecord, 0)) payload.looping_min = value;
    } else if (tag == Signature::from_string("DEMO") && sized(subrecord, 4)) {
      payload.emotion_type = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("DEVA") && sized(subrecord, 4)) {
      payload.emotion_value = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("DTGT") && sized(subrecord, 4)) {
      payload.dialogue_target_actor = read_at<std::int32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("SNAM") && sized(subrecord, 4)) {
      payload.timer_max = read_at<float>(subrecord, 0);
    } else if (tag == Signature::from_string("TNAM") && sized(subrecord, 4)) {
      payload.timer_min = read_at<float>(subrecord, 0);
    } else if (tag == Signature::from_string("SCQS") && sized(subrecord, 4)) {
      payload.quest_stages = quest_stages(subrecord);
    } else if (tag == Signature::from_string("HTID") && type == 0 && sized(subrecord, 4)) {
      payload.headtracking.push_back(read_at<std::int32_t>(subrecord, 0));
    } else if (tag == Signature::from_string("DTID") && sized(subrecord, 4)) {
      payload.npc_headtracking.push_back(read_at<std::int32_t>(subrecord, 0));
    } else if (tag == Signature::from_string("LCEP") && sized(subrecord, 4)) {
      SceneStartSceneRead entry{read_at<std::uint32_t>(subrecord, 0), std::nullopt};
      if (at + 1 < span.close && subs[at + 1].signature == Signature::from_string("INTT") && sized(subs[at + 1], 2)) {
        entry.phase_index = read_at<std::uint16_t>(subs[at + 1], 0);
      }
      payload.start_scenes.push_back(entry);
    }
  }
  return payload;
}

SceneActionRead read_action(const Record& record, const env::detail::SceneActionSpan& span) {
  const auto& subs = record.subrecords;
  SceneActionRead action;
  action.type = read_at<std::uint16_t>(subs[span.open], 0);
  for (std::size_t at = span.open + 1; at < span.header_end; ++at) {
    const auto& subrecord = subs[at];
    const auto tag = subrecord.signature;
    if (tag == Signature::from_string("NAM0")) {
      action.name = &subrecord;
    } else if (tag == Signature::from_string("ALID") && sized(subrecord, 4)) {
      action.actor_alias = read_at<std::int32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("INAM") && sized(subrecord, 4)) {
      action.action_index = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("FNAM") && sized(subrecord, 4)) {
      action.flags = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("SNAM") && sized(subrecord, 4)) {
      action.start_phase = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("ENAM") && sized(subrecord, 4)) {
      action.end_phase = read_at<std::uint32_t>(subrecord, 0);
    }
  }
  const auto begin = std::min(span.header_end, span.close);
  action.payload_subrecords = std::span<const Subrecord>(subs).subspan(begin, span.close - begin);
  action.payload = read_payload(record, action.type, span);
  action.topic_links = topic_links(record, span);
  return action;
}

void read_tail(const Record& record, std::size_t tail, SceneRead& out) {
  const auto& subs = record.subrecords;
  for (std::size_t at = std::min(tail, subs.size()); at < subs.size(); ++at) {
    const auto& subrecord = subs[at];
    const auto tag = subrecord.signature;
    if (tag == Signature::from_string("PNAM") && sized(subrecord, 4)) {
      out.parent_quest = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("TNAM") && sized(subrecord, 4)) {
      out.template_scene = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("INAM") && sized(subrecord, 4)) {
      out.last_action_index = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("XNAM") && sized(subrecord, 4)) {
      out.scene_index = read_at<std::uint32_t>(subrecord, 0);
    } else if (tag == Signature::from_string("NNAM")) {
      out.notes = &subrecord;
    } else if (tag == Signature::from_string("CNAM") && sized(subrecord, 4)) {
      out.camera_distance_override = read_at<float>(subrecord, 0);
    } else if (tag == Signature::from_string("ACTV") && sized(subrecord, 4)) {
      out.dialogue_distance_override = read_at<float>(subrecord, 0);
    } else if (tag == Signature::from_string("CRIS") && sized(subrecord, 4)) {
      out.fov_override = read_at<float>(subrecord, 0);
    }
  }
}

}

std::optional<SceneRead> read_scene(const Record& record) {
  env::detail::SceneLayout layout;
  try {
    layout = env::detail::scene_layout(record.subrecords);
  } catch (const env::detail::SceneLayoutError&) {
    return std::nullopt;
  }
  SceneRead out;
  if (const auto* flags = first_in(record, 0, layout.first_group, Signature::from_string("FNAM"));
      flags != nullptr && sized(*flags, 4)) {
    out.flags = read_at<std::uint32_t>(*flags, 0);
  }
  for (const auto& span : layout.phases) out.phases.push_back(read_phase(record, span));
  for (const auto index : layout.actors) out.actors.push_back(read_actor(record, index));
  for (const auto& span : layout.actions) out.actions.push_back(read_action(record, span));
  read_tail(record, layout.tail, out);
  return out;
}

}
