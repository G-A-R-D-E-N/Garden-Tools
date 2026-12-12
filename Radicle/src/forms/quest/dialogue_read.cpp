#include "fo4/forms/dialogue_read.hpp"

#include "fo4/core/flags.hpp"
#include "fo4/forms/dialogue.hpp"
#include "fo4/plugin/info_responses.hpp"

#include <cstddef>
#include <cstring>
#include <utility>
#include <variant>

namespace fo4::forms {

namespace {

constexpr auto k_dlbr = Signature::from_string("DLBR");
constexpr auto k_dial = Signature::from_string("DIAL");
constexpr auto k_full = Signature::from_string("FULL");
constexpr auto k_pnam = Signature::from_string("PNAM");
constexpr auto k_bnam = Signature::from_string("BNAM");
constexpr auto k_knam = Signature::from_string("KNAM");
constexpr auto k_tnam = Signature::from_string("TNAM");
constexpr auto k_dnam = Signature::from_string("DNAM");
constexpr auto k_enam = Signature::from_string("ENAM");
constexpr auto k_tiqs = Signature::from_string("TIQS");

const Subrecord* first_of(const Record& record, Signature signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) return &subrecord;
  }
  return nullptr;
}

template <class T>
T read_at(const Subrecord* subrecord, std::size_t offset) {
  T value{};
  if (subrecord != nullptr && offset + sizeof(T) <= subrecord->data.size()) {
    std::memcpy(&value, subrecord->data.data() + offset, sizeof(T));
  }
  return value;
}

template <class T>
T first_value(const Record& record, Signature signature, std::size_t offset = 0) {
  return read_at<T>(first_of(record, signature), offset);
}

bool is_group_of(const GroupHeader& header, GroupType type, std::uint32_t label) {
  return header.group_type == static_cast<std::int32_t>(type) && header.label_as_u32() == label;
}

const Group* quest_children_of(const Plugin& plugin, std::uint32_t quest) {
  for (const auto& top : plugin.groups) {
    if (top.header.top_label() != sig_qust) continue;
    for (const auto& child : top.children) {
      const auto* group = std::get_if<Group>(&child);
      if (group != nullptr && is_group_of(group->header, GroupType::quest_children, quest)) return group;
    }
  }
  return nullptr;
}

std::optional<std::uint16_t> parent_stage(std::uint16_t stage) {
  if (stage == k_info_no_parent_stage) return std::nullopt;
  return stage;
}

DialogueInfoRead read_info(const Record& info) {
  DialogueInfoRead out;
  out.record = &info;
  const auto* enam = first_of(info, k_enam);
  out.flags = read_at<std::uint16_t>(enam, 0);
  out.reset_time_encoded = read_at<std::uint16_t>(enam, 2);
  out.reset_hours = static_cast<double>(out.reset_time_encoded) / k_info_reset_units_per_hour;
  out.previous = first_value<std::uint32_t>(info, k_pnam);
  if (const auto* tiqs = first_of(info, k_tiqs); tiqs != nullptr && tiqs->data.size() == 4) {
    out.parent_stages = InfoParentStagesRead{parent_stage(read_at<std::uint16_t>(tiqs, 0)),
                                             parent_stage(read_at<std::uint16_t>(tiqs, 2))};
  }
  out.prompt = first_of(info, sig_rnam);
  for (const auto& entry : read_info_responses(info)) {
    DialogueResponseRead resp;
    resp.emotion = entry.emotion;
    resp.number = entry.number;
    resp.sound = entry.sound;
    resp.unknown = entry.unknown;
    resp.interrupt_percent = entry.interrupt_percent;
    resp.camera_target_alias = entry.camera_target_alias;
    resp.camera_location_alias = entry.camera_location_alias;
    resp.text = info_response_subrecord(info, entry, sig_nam1);
    resp.speaker_idle = read_at<std::uint32_t>(info_response_subrecord(info, entry, sig_snam), 0);
    resp.listener_idle = read_at<std::uint32_t>(info_response_subrecord(info, entry, sig_lnam), 0);
    resp.camera_path = read_at<std::uint32_t>(info_response_subrecord(info, entry, sig_sraf), 0);
    if (const auto* tnam = info_response_subrecord(info, entry, sig_tnam);
        tnam != nullptr && tnam->data.size() >= 2) {
      resp.idle_interrupt_percent = read_at<std::uint16_t>(tnam, 0);
    }
    out.responses.push_back(resp);
  }
  return out;
}

std::vector<DialogueInfoRead> infos_after(const std::vector<GroupChild>& children, std::size_t index,
                                          std::uint32_t dial) {
  std::vector<DialogueInfoRead> infos;
  if (index + 1 >= children.size()) return infos;
  const auto* group = std::get_if<Group>(&children[index + 1]);
  if (group == nullptr || !is_group_of(group->header, GroupType::topic_children, dial)) return infos;
  for (const auto& child : group->children) {
    const auto* info = std::get_if<Record>(&child);
    if (info != nullptr && info->header.signature == sig_info) infos.push_back(read_info(*info));
  }
  return infos;
}

DialogueBranchRead read_branch(const Record& record) {
  return DialogueBranchRead{&record, first_value<std::uint32_t>(record, k_tnam),
                            first_value<std::uint32_t>(record, k_dnam), first_value<std::uint32_t>(record, sig_snam)};
}

DialogueTopicRead read_topic(const Record& record) {
  DialogueTopicRead out;
  out.record = &record;
  out.priority = first_value<float>(record, k_pnam);
  out.branch = first_value<std::uint32_t>(record, k_bnam);
  out.keyword = first_value<std::uint32_t>(record, k_knam);
  const auto* data = first_of(record, sig_data);
  out.topic_flags = read_at<std::uint8_t>(data, 0);
  out.category = read_at<std::uint8_t>(data, 1);
  out.subtype = read_at<std::uint16_t>(data, 2);
  out.subtype_name = first_of(record, sig_snam);
  out.name = first_of(record, k_full);
  return out;
}

}

QuestDialogueRead read_quest_dialogue(const Plugin& plugin, const Record& quest) {
  QuestDialogueRead out;
  const auto* children = quest_children_of(plugin, quest.header.form_id.value());
  if (children == nullptr) return out;
  for (std::size_t index = 0; index < children->children.size(); ++index) {
    const auto* record = std::get_if<Record>(&children->children[index]);
    if (record == nullptr) continue;
    if (record->header.signature == k_dlbr) {
      out.branches.push_back(read_branch(*record));
    } else if (record->header.signature == k_dial) {
      auto topic = read_topic(*record);
      topic.infos = infos_after(children->children, index, record->header.form_id.value());
      out.topics.push_back(std::move(topic));
    }
  }
  return out;
}

}
