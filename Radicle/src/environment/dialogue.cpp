#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/plugin/info_responses.hpp"
#include "record_reader.hpp"
#include "fo4/plugin_core/scene_layout.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/core/error.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <map>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace fo4::env {
namespace {

using detail::Reader;
struct Scope {
  const Reader& reader;
  std::span<const Subrecord> subs;
  const Subrecord* one(Signature tag) const {
    const Subrecord* found = nullptr;
    for (const auto& sub : subs) {
      if (sub.signature != tag) continue;
      if (found) reader.fail(tag, "duplicate scoped field");
      found = &sub;
    }
    return found;
  }
  const Subrecord* sized(Signature tag, std::size_t size) const {
    const auto* sub = one(tag);
    if (sub && sub->data.size() != size) reader.fail(tag, "invalid scoped field size");
    return sub;
  }
  std::optional<std::string_view> text(Signature tag) const {
    const auto* sub = one(tag);
    if (!sub) return std::nullopt;
    const auto value = zstring_view(*sub);
    if (!value) reader.fail(tag, "invalid stored string");
    return value;
  }
  std::optional<FormKey> link(Signature tag) const {
    const auto* sub = sized(tag, 4);
    return sub ? std::optional{reader.link_at(*sub, 0)} : std::nullopt;
  }
  std::optional<std::uint32_t> u32(Signature tag) const {
    const auto* sub = sized(tag, 4);
    return sub ? std::optional{Reader::u32(*sub, 0)} : std::nullopt;
  }
  std::optional<std::int32_t> i32(Signature tag) const {
    const auto* sub = sized(tag, 4);
    return sub ? std::optional{Reader::i32(*sub, 0)} : std::nullopt;
  }
};

RecordName localized(const Environment& env, const RecordRef& ref, const Reader& r, const Subrecord* sub) {
  if (!sub) return {};
  if (env.plugins().at(ref.plugin).localized) {
    if (sub->data.size() != 4) r.fail(sub->signature, "string ID must be four bytes");
    return {NameKind::string_id, {}, Reader::u32(*sub, 0)};
  }
  const auto value = zstring_view(*sub);
  if (!value) r.fail(sub->signature, "invalid inline text");
  return {NameKind::inline_text, *value, 0};
}

std::vector<CtdaCondition> conditions(const Reader& r, std::size_t begin, std::size_t end) {
  try { return read_ctda_conditions_in(*r.ref().record, begin, end); }
  catch (const std::exception& error) { r.fail(sig("CTDA"), error.what()); }
}

constexpr std::array<std::string_view, 7> scene_action_type_names{
    "dialogue", "package", "timer", "player_dialogue", "start_scene", "npc_response_dialogue", "radio"};

}

std::optional<double> DialogueInfo::reset_hours() const {
  if (!data) return std::nullopt;
  return (*data)[1] * 24.0 / 65535.0;
}

std::optional<SceneActionType> scene_action_type(std::uint16_t type) {
  if (type >= scene_action_type_names.size()) return std::nullopt;
  return static_cast<SceneActionType>(type);
}

std::string_view scene_action_type_name(std::uint16_t type) {
  return scene_action_type(type) ? scene_action_type_names[type] : std::string_view{""};
}

DialogueTopic decode_dialogue_topic(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("DIAL")); DialogueTopic out;
  if (const auto* sub = r.sized(sig("DATA"), 4))
    out.data = DialogueTopic::Data{std::to_integer<std::uint8_t>(sub->data[0]),
                                  std::to_integer<std::uint8_t>(sub->data[1]), Reader::u16(*sub, 2)};
  out.priority = r.f32(sig("PNAM"));
  if (const auto* sub = r.sized(sig("TIFC"), 4)) out.info_count = Reader::u32(*sub, 0);
  if (const auto* sub = r.sized(sig("SNAM"), 4)) {
    std::array<std::uint8_t, 4> name{};
    for (std::size_t i = 0; i < name.size(); ++i) name[i] = std::to_integer<std::uint8_t>(sub->data[i]);
    out.subtype_name = name;
  }
  out.branch = r.link(sig("BNAM")); out.quest = r.link(sig("QNAM")); out.keyword = r.link(sig("KNAM"));
  return out;
}

DialogueBranch decode_dialogue_branch(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("DLBR")); DialogueBranch out;
  out.quest = r.link(sig("QNAM")); out.start_topic = r.link(sig("SNAM"));
  if (const auto* sub = r.sized(sig("TNAM"), 4)) out.category = Reader::u32(*sub, 0);
  if (const auto* sub = r.sized(sig("DNAM"), 4)) out.flags = Reader::u32(*sub, 0);
  return out;
}

std::optional<float> most_common_dialogue_topic_priority(const Environment& env) {
  std::map<float, std::size_t> counts;
  for (const auto* ref : env.winners_of(sig("DIAL"))) {
    if (ref->record->header.flags.is_deleted() || ref->record->undecodable) continue;
    const Subrecord* priority_sub = nullptr;
    std::size_t priority_count = 0;
    for (const auto& sub : ref->record->subrecords) {
      if (sub.signature != sig("PNAM")) continue;
      priority_sub = &sub;
      ++priority_count;
    }
    if (priority_count != 1 || priority_sub->data.size() != 4) continue;
    const auto priority = Reader::f32(*priority_sub, 0);
    if (std::isfinite(priority)) ++counts[priority];
  }
  std::optional<float> best;
  std::size_t best_count = 0;
  for (const auto& [priority, count] : counts) {
    if (count > best_count) {
      best = priority;
      best_count = count;
    }
  }
  return best;
}

DialogueInfo decode_dialogue_info(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("INFO")); DialogueInfo out;
  if (const auto* sub = r.sized(sig("ENAM"), 4)) out.data = std::array{Reader::u16(*sub, 0), Reader::u16(*sub, 2)};
  out.previous_topic = r.link(sig("TPIC")); out.previous_info = r.link(sig("PNAM"));
  out.shared_info = r.link(sig("DNAM")); out.info_group = r.link(sig("GNAM"));
  out.speaker = r.link(sig("ANAM")); out.start_scene = r.link(sig("TSCE"));
  out.prompt = localized(env, ref, r, r.unique(sig("RNAM")));
  const auto subs = std::span{ref.record->subrecords};
  for (const auto& at : read_info_responses(*ref.record)) {
    if (at.malformed) r.fail(sig("TRDA"), "response data must be twenty bytes");
    const Scope response{r, subs.subspan(at.first, at.last - at.first)};
    const auto* text = response.one(sig("NAM1"));
    if (!text) r.fail(sig("TRDA"), "response has no NAM1 text");
    DialogueResponse value;
    value.emotion_raw = at.emotion;
    if (at.emotion != 0u && at.emotion != 0xFFFFFFFFu) {
      value.emotion = r.link_at(subs[at.trda], 0);
      if (!value.emotion.owner().empty()) {
        if (const auto* emotion_rec = env.winner(value.emotion);
            emotion_rec != nullptr && !emotion_rec->record->header.flags.is_deleted()) {
          for (const auto& sub : emotion_rec->record->subrecords) {
            if (sub.signature == sig_edid) {
              if (const auto edid = zstring_view(sub)) value.emotion_editor_id = *edid;
              break;
            }
          }
        }
      }
    }
    value.sound = r.link_at(subs[at.trda], 5);
    value.number = at.number;
    value.unknown = at.unknown;
    value.interrupt_percent = at.interrupt_percent;
    value.camera_target_alias = at.camera_target_alias;
    value.camera_location_alias = at.camera_location_alias;
    value.text = localized(env, ref, r, text);
    if (const auto* sub = response.one(sig("NAM2"))) value.script_notes = zstring_view(*sub);
    if (const auto* sub = response.one(sig("NAM3"))) value.edits = zstring_view(*sub);
    if (const auto* sub = response.one(sig("NAM4"))) value.alternate_lip_text = zstring_view(*sub);
    value.speaker_idle = response.link(sig("SNAM")); value.listener_idle = response.link(sig("LNAM"));
    value.camera_path = response.link(sig("SRAF"));
    if (const auto* tnam = response.sized(sig("TNAM"), 2)) value.idle_interrupt_percent = Reader::u16(*tnam, 0);
    out.responses.push_back(std::move(value));
  }
  out.conditions = conditions(r, 0, subs.size());
  return out;
}

Scene decode_scene(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("SCEN")); Scene out;
  const auto subs = std::span{ref.record->subrecords};
  detail::SceneLayout layout;
  try { layout = detail::scene_layout(subs); }
  catch (const detail::SceneLayoutError& error) { r.fail(error.tag, error.what()); }
  for (const auto& span : layout.phases) {
    const Scope phase{r, subs.subspan(span.open + 1, span.close - span.open - 1)};
    ScenePhase p; p.name = phase.text(sig("NAM0")); p.editor_width = phase.u32(sig("WNAM"));
    if (const auto* value = phase.sized(sig("FNAM"), 2)) p.flags = Reader::u16(*value, 0);
    if (const auto* value = phase.sized(sig("SCQS"), 4))
      p.quest_stages = std::array{static_cast<std::int16_t>(Reader::u16(*value, 0)),
                                  static_cast<std::int16_t>(Reader::u16(*value, 2))};
    p.start_conditions = conditions(r, span.open + 1, span.first_next);
    p.completion_conditions = conditions(r, span.first_next + 1, span.second_next);
    out.phases.push_back(std::move(p));
  }
  for (const auto at : layout.actors)
    out.actors.push_back({Reader::i32(subs[at], 0), Reader::u32(subs[at + 1], 0), Reader::u32(subs[at + 2], 0)});
  for (const auto& span : layout.actions) {
    const Scope header{r, subs.subspan(span.open + 1, span.header_end - span.open - 1)};
    SceneAction a; a.type = Reader::u16(subs[span.open], 0); a.name = header.text(sig("NAM0"));
    a.actor_alias = header.i32(sig("ALID")); a.index = header.u32(sig("INAM")); a.flags = header.u32(sig("FNAM"));
    a.start_phase = header.u32(sig("SNAM")); a.end_phase = header.u32(sig("ENAM"));
    a.payload = subs.subspan(span.header_end, span.close - span.header_end);
    out.actions.push_back(a);
  }
  out.flags = Scope{r, subs.first(layout.first_group)}.u32(sig("FNAM"));
  out.parent_quest = Scope{r, subs.subspan(layout.tail)}.link(sig("PNAM"));
  out.template_scene = Scope{r, subs.subspan(layout.tail)}.link(sig("TNAM"));
  out.index = Scope{r, subs.subspan(layout.tail)}.u32(sig("XNAM"));
  for (const auto& sub : subs.subspan(layout.tail)) {
    if (sub.signature == sig("NNAM")) { out.notes = zstring_view(sub); continue; }
    if (sub.data.size() != 4) continue;
    if (sub.signature == sig("INAM")) out.last_action_index = Reader::u32(sub, 0);
    else if (sub.signature == sig("CRIS")) out.fov_override = Reader::f32(sub, 0);
    else if (sub.signature == sig("CNAM")) out.camera_distance_override = Reader::f32(sub, 0);
    else if (sub.signature == sig("ACTV")) out.dialogue_distance_override = Reader::f32(sub, 0);
  }
  out.conditions = conditions(r, layout.tail, subs.size());
  return out;
}
}

namespace fo4::env {
namespace {

using detail::Reader;

struct LinkRule {
  Signature tag;
  SceneLinkSlot slot;
};

constexpr std::array k_dialogue_links{LinkRule{sig("DATA"), SceneLinkSlot::topic},
                                      LinkRule{sig("VENC"), SceneLinkSlot::dialogue_subtype},
                                      LinkRule{sig("ONAM"), SceneLinkSlot::audio_output_override},
                                      LinkRule{sig("PNAM"), SceneLinkSlot::anim_arch_type}};

constexpr std::array k_start_links{LinkRule{sig("STSC"), SceneLinkSlot::topic}};

constexpr std::array k_radio_links{LinkRule{sig("DATA"), SceneLinkSlot::topic},
                                   LinkRule{sig("HTID"), SceneLinkSlot::sound},
                                   LinkRule{sig("VENC"), SceneLinkSlot::dialogue_subtype}};

constexpr std::array k_response_links{
    LinkRule{sig("PTOP"), SceneLinkSlot::player_positive_response},
    LinkRule{sig("NTOP"), SceneLinkSlot::player_negative_response},
    LinkRule{sig("NETO"), SceneLinkSlot::player_neutral_response},
    LinkRule{sig("QTOP"), SceneLinkSlot::player_question_response},
    LinkRule{sig("VENC"), SceneLinkSlot::player_positive_subtype},
    LinkRule{sig("PLVD"), SceneLinkSlot::player_negative_subtype},
    LinkRule{sig("JOUT"), SceneLinkSlot::player_neutral_subtype},
    LinkRule{sig("DALC"), SceneLinkSlot::player_question_subtype},
    LinkRule{sig("ONAM"), SceneLinkSlot::audio_output_override}};

constexpr std::array k_player_links{
    LinkRule{sig("NPOT"), SceneLinkSlot::npc_positive_response},
    LinkRule{sig("NNGT"), SceneLinkSlot::npc_negative_response},
    LinkRule{sig("NNUT"), SceneLinkSlot::npc_neutral_response},
    LinkRule{sig("NQUT"), SceneLinkSlot::npc_question_response},
    LinkRule{sig("NPOS"), SceneLinkSlot::npc_positive_subtype},
    LinkRule{sig("NNGS"), SceneLinkSlot::npc_negative_subtype},
    LinkRule{sig("NNUS"), SceneLinkSlot::npc_neutral_subtype},
    LinkRule{sig("NQUS"), SceneLinkSlot::npc_question_subtype}};

const LinkRule* find_link(std::uint16_t type, Signature tag) {
  const auto find = [&](const auto& rules) -> const LinkRule* {
    const auto it = std::find_if(rules.begin(), rules.end(), [&](const LinkRule& rule) { return rule.tag == tag; });
    return it == rules.end() ? nullptr : &*it;
  };
  switch (type) {
    case 0: return find(k_dialogue_links);
    case 3:
      if (const auto* rule = find(k_response_links)) return rule;
      return find(k_player_links);
    case 4: return find(k_start_links);
    case 5: return find(k_response_links);
    case 6: return find(k_radio_links);
    default: return nullptr;
  }
}

std::vector<std::int32_t> alias_array(const Subrecord& sub) {
  std::vector<std::int32_t> out;
  for (std::size_t at = 0; at < sub.data.size(); at += 4) out.push_back(Reader::i32(sub, at));
  return out;
}

SceneActionTarget decode_action(const Reader& r, std::uint16_t type, std::span<const Subrecord> payload,
                                std::size_t base) {
  SceneActionTarget t;
  t.type = type;
  if (type > 6) return t;
  std::vector<Signature> seen;
  std::optional<std::size_t> open;
  const auto close_entry = [&](std::size_t end) {
    if (!open) return;
    try {
      t.start_entries.back().conditions = read_ctda_conditions_in(*r.ref().record, *open + 1, end);
    } catch (const std::exception&) {
      t.malformed = true;
    }
    open.reset();
  };
  const auto first = [&](Signature tag) {
    if (std::find(seen.begin(), seen.end(), tag) != seen.end()) return false;
    seen.push_back(tag);
    return true;
  };
  for (std::size_t i = 0; i < payload.size(); ++i) {
    const auto& sub = payload[i];
    const auto tag = sub.signature;
    const auto size = sub.data.size();
    const auto fixed = [&](std::size_t want, auto&& assign) {
      if (size == want && first(tag)) assign();
      else t.malformed = true;
    };
    if (type == 4 && tag == sig("LCEP")) {
      close_entry(base + i);
      if (size != 4) { t.malformed = true; continue; }
      t.start_entries.push_back({r.link_at(sub, 0), 0, std::nullopt, {}});
      open = base + i;
    } else if (type == 4 && open && tag == sig("INTT")) {
      if (size == 2) t.start_entries.back().phase_index = Reader::u16(sub, 0);
      else t.malformed = true;
    } else if (type == 4 && open && tag == sig("SSPN")) {
      const auto name = zstring_view(sub);
      if (name) t.start_entries.back().phase_name = *name;
      else t.malformed = true;
    } else if (type == 4 && open && (tag == sig("CITC") || tag == sig("CTDA") || tag == sig("CIS1") || tag == sig("CIS2"))) {
      continue;
    } else if (type == 4 && tag == sig("HTID")) {
      close_entry(base + i);
      if (size == 0) t.end_scene_greeting = true;
      else t.malformed = true;
    } else if (type == 1 && tag == sig("PNAM")) {
      if (size == 4) t.packages.push_back(r.link_at(sub, 0));
      else t.malformed = true;
    } else if (const auto* rule = find_link(type, tag)) {
      fixed(4, [&] { t.links.emplace_back(rule->slot, r.link_at(sub, 0)); });
    } else if ((type == 0 || type == 6) && tag == sig("DMAX")) {
      fixed(4, [&] { t.max_seconds = Reader::f32(sub, 0); });
    } else if (type == 0 && tag == sig("DMIN")) {
      fixed(4, [&] { t.min_seconds = Reader::f32(sub, 0); });
    } else if (type == 0 && tag == sig("CRIS")) {
      fixed(8, [&] { t.camera = std::array{Reader::f32(sub, 0), Reader::f32(sub, 4)}; });
    } else if (type == 0 && tag == sig("DEMO")) {
      fixed(4, [&] { t.emotion_type = Reader::u32(sub, 0); });
    } else if (type == 0 && tag == sig("DEVA")) {
      fixed(4, [&] { t.emotion_value = Reader::u32(sub, 0); });
    } else if ((type == 0 && tag == sig("HTID")) || ((type == 3 || type == 5) && tag == sig("DTID"))) {
      if (size % 4 == 0 && first(tag)) t.head_tracking = alias_array(sub);
      else t.malformed = true;
    } else if (type == 2 && tag == sig("SNAM")) {
      fixed(4, [&] { t.max_seconds = Reader::f32(sub, 0); });
    } else if (type == 2 && tag == sig("TNAM")) {
      fixed(4, [&] { t.min_seconds = Reader::f32(sub, 0); });
    } else if (type == 2 && tag == sig("SCQS")) {
      fixed(2, [&] { t.quest_stage = static_cast<std::int16_t>(Reader::u16(sub, 0)); });
    } else if (type == 3 && tag == sig("DTGT")) {
      fixed(4, [&] { t.dialogue_target_actor = Reader::i32(sub, 0); });
    } else {
      t.malformed = true;
    }
  }
  close_entry(base + payload.size());
  return t;
}

}

SceneTargets decode_scene_targets(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("SCEN"));
  const auto subs = std::span{ref.record->subrecords};
  detail::SceneLayout layout;
  try { layout = detail::scene_layout(subs); }
  catch (const detail::SceneLayoutError& error) { r.fail(error.tag, error.what()); }
  SceneTargets out;
  const Subrecord* stage = nullptr;
  for (std::size_t i = layout.tail; i < subs.size(); ++i) {
    if (subs[i].signature != sig("SCQS")) continue;
    if (stage) r.fail(sig("SCQS"), "duplicate scoped field");
    stage = &subs[i];
  }
  if (stage) {
    if (stage->data.size() != 4) r.fail(sig("SCQS"), "invalid scoped field size");
    out.quest_stages = std::array{static_cast<std::int16_t>(Reader::u16(*stage, 0)),
                                  static_cast<std::int16_t>(Reader::u16(*stage, 2))};
  }
  for (const auto& span : layout.actions) {
    out.actions.push_back(decode_action(r, Reader::u16(subs[span.open], 0),
                                        subs.subspan(span.header_end, span.close - span.header_end), span.header_end));
  }
  return out;
}

}

namespace fo4::env {
namespace {

using detail::Reader;

void fill_fragments(const Record& record, InfoResult& out) {
  const Subrecord* vmad = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_vmad) { vmad = &sub; break; }
  }
  if (!vmad) return;
  VmadScripts scripts;
  try {
    scripts = read_vmad_scripts(vmad->data);
  } catch (const parse_error& error) {
    out.fragment_state = InfoFragmentState::unreadable;
    out.fragment_failure = error.what();
    return;
  }

  if (scripts.unsupported) {
    out.fragment_state = InfoFragmentState::unreadable;
    out.fragment_failure = scripts.stopped
        ? "VMAD property '" + text::windows1252_to_utf8(scripts.stopped->property) + "' (type " + std::to_string(scripts.stopped->property_type) +
              ") in the leading script list is unsupported"
        : "a VMAD property in the leading script list is unsupported";
    return;
  }
  if (scripts.trailing_bytes == 0 || scripts.trailing_bytes > vmad->data.size()) {
    out.fragment_state = InfoFragmentState::no_section;
    return;
  }
  auto extras = read_info_vmad_extras(std::span<const std::byte>(vmad->data).subspan(vmad->data.size() - scripts.trailing_bytes),
                                      scripts.object_format);
  if (extras.unsupported || !extras.fully_consumed) {
    out.fragment_state = InfoFragmentState::unreadable;
    out.fragment_failure = extras.unsupported ? extras.unsupported_reason : "the fragment section has trailing bytes";
    return;
  }
  out.fragment_state = InfoFragmentState::present;
  out.fragment_version = extras.version;
  out.fragment_flags = extras.flags;
  out.fragment_script = std::move(extras.script);
  std::size_t next = 0;
  for (const auto kind : {InfoFragmentKind::on_begin, InfoFragmentKind::on_end}) {
    if ((extras.flags & static_cast<std::uint8_t>(kind)) == 0) continue;
    auto& row = extras.fragments[next++];
    out.rows.push_back({kind, row.unknown, std::move(row.script), std::move(row.function)});
  }
}

}

InfoResult decode_info_result(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("INFO"));
  InfoResult out;
  if (const auto* sub = r.sized(sig("TIQS"), 4)) out.stages = std::array{Reader::u16(*sub, 0), Reader::u16(*sub, 2)};
  if (const auto* sub = r.unique(sig("NAM0"))) {
    const auto text = zstring_view(*sub);
    if (!text) r.fail(sig("NAM0"), "invalid stored string");
    out.start_scene_phase = text;
  }
  fill_fragments(*ref.record, out);
  return out;
}

}

namespace fo4::env {
namespace {

template <class Out, class Fill>
void fill_section(const Record& record, Out& out, Fill fill) {
  using State = decltype(out.state);
  const Subrecord* vmad = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_vmad) { vmad = &sub; break; }
  }
  if (!vmad) return;
  VmadScripts scripts;
  try {
    scripts = read_vmad_scripts(vmad->data);
  } catch (const parse_error& error) {
    out.state = State::unreadable;
    out.failure = error.what();
    return;
  }

  if (scripts.unsupported) {
    out.state = State::unreadable;
    out.failure = scripts.stopped
        ? "VMAD property '" + text::windows1252_to_utf8(scripts.stopped->property) + "' (type " + std::to_string(scripts.stopped->property_type) +
              ") in the leading script list is unsupported"
        : "a VMAD property in the leading script list is unsupported";
    return;
  }
  if (scripts.trailing_bytes == 0 || scripts.trailing_bytes > vmad->data.size()) {
    out.state = State::no_section;
    return;
  }
  auto extras = fill(std::span<const std::byte>(vmad->data).subspan(vmad->data.size() - scripts.trailing_bytes), scripts.object_format);
  if (extras.unsupported || !extras.fully_consumed) {
    out.state = State::unreadable;
    out.failure = extras.unsupported ? extras.unsupported_reason : "the fragment section has trailing bytes";
    return;
  }
  out.state = State::present;
  out.version = extras.version;
  out.script = std::move(extras.script);
  if constexpr (std::is_same_v<Out, PackFragments>) out.flags = extras.flags;
  for (auto& row : extras.fragments) {
    if constexpr (std::is_same_v<Out, TermFragments>) {
      out.rows.push_back({row.index, row.unknown, std::move(row.script), std::move(row.function)});
    } else {
      out.rows.push_back({static_cast<PackFragmentKind>(row.flag), row.unknown, std::move(row.script), std::move(row.function)});
    }
  }
}

}

TermFragments decode_term_fragments(const Environment& env, const RecordRef& ref) {
  [[maybe_unused]] const detail::Reader record_check(env, ref, sig_term);
  TermFragments out;
  fill_section(*ref.record, out, read_term_vmad_extras);
  return out;
}

PackFragments decode_pack_fragments(const Environment& env, const RecordRef& ref) {
  [[maybe_unused]] const detail::Reader record_check(env, ref, sig_pack);
  PackFragments out;
  fill_section(*ref.record, out, read_pack_vmad_extras);
  return out;
}

SceneFragments decode_scene_fragments(const Environment& env, const RecordRef& ref) {
  [[maybe_unused]] const detail::Reader record_check(env, ref, sig_scen);
  SceneFragments out;
  const Subrecord* vmad = nullptr;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == sig_vmad) { vmad = &sub; break; }
  }
  if (!vmad) return out;
  VmadScripts scripts;
  try {
    scripts = read_vmad_scripts(vmad->data);
  } catch (const parse_error& error) {
    out.state = SceneFragmentState::unreadable;
    out.failure = error.what();
    return out;
  }
  if (scripts.unsupported) {
    out.state = SceneFragmentState::unreadable;
    out.failure = scripts.stopped
        ? "VMAD property '" + text::windows1252_to_utf8(scripts.stopped->property) + "' (type " + std::to_string(scripts.stopped->property_type) +
              ") in the leading script list is unsupported"
        : "a VMAD property in the leading script list is unsupported";
    return out;
  }
  if (scripts.trailing_bytes == 0 || scripts.trailing_bytes > vmad->data.size()) {
    out.state = SceneFragmentState::no_section;
    return out;
  }
  auto extras = read_scene_vmad_extras(std::span<const std::byte>(vmad->data).subspan(vmad->data.size() - scripts.trailing_bytes),
                                       scripts.object_format);
  if (extras.unsupported || !extras.fully_consumed) {
    out.state = SceneFragmentState::unreadable;
    out.failure = extras.unsupported ? extras.unsupported_reason : "the fragment section has trailing bytes";
    return out;
  }
  out.state = SceneFragmentState::present;
  out.version = extras.version;
  out.flags = extras.flags;
  out.script = std::move(extras.script);
  out.on_begin = std::move(extras.on_begin);
  out.on_end = std::move(extras.on_end);
  out.phases = std::move(extras.phases);
  return out;
}

}

namespace fo4::env {
namespace {

constexpr std::array<std::pair<std::string_view, ConditionFact>, 21> k_facts{{
    {"GetCurrentTime", ConditionFact::current_time},
    {"GetDead", ConditionFact::is_dead},
    {"GetLevel", ConditionFact::level},
    {"GetIsID", ConditionFact::is_id},
    {"GetIsRace", ConditionFact::is_race},
    {"GetInFaction", ConditionFact::in_faction},
    {"GetFactionRank", ConditionFact::faction_rank},
    {"HasKeyword", ConditionFact::has_keyword},
    {"GetGlobalValue", ConditionFact::global_value},
    {"GetValue", ConditionFact::actor_value},
    {"GetStage", ConditionFact::quest_stage},
    {"GetStageDone", ConditionFact::quest_stage_done},
    {"GetQuestRunning", ConditionFact::quest_running},
    {"GetQuestCompleted", ConditionFact::quest_completed},
    {"GetIsVoiceType", ConditionFact::is_voice_type},
    {"GetIsSex", ConditionFact::is_sex},
    {"GetItemCount", ConditionFact::item_count},
    {"GetIsAliasRef", ConditionFact::is_alias_ref},
    {"GetInCell", ConditionFact::in_cell},
    {"SameSexAsPC", ConditionFact::same_sex_as_pc},
    {"GetEventData", ConditionFact::event_member},
}};

}

std::optional<ConditionFact> condition_fact(std::string_view function_name) {
  for (const auto& [name, fact] : k_facts) {
    if (name == function_name) return fact;
  }
  return std::nullopt;
}

bool condition_fact_needs_form(ConditionFact fact) {
  return fact != ConditionFact::current_time && fact != ConditionFact::is_dead && fact != ConditionFact::level &&
         fact != ConditionFact::is_sex && fact != ConditionFact::is_alias_ref &&
         fact != ConditionFact::same_sex_as_pc && fact != ConditionFact::event_member;
}

}
