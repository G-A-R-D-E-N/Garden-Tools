#include "fo4/environment/idle_tree.hpp"


#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace fo4::env {
namespace {

const Signature k_idle = Signature::from_string("IDLE");
const Signature k_aact = Signature::from_string("AACT");
const Signature k_anam = Signature::from_string("ANAM");
const Signature k_data = Signature::from_string("DATA");
const Signature k_dnam = Signature::from_string("DNAM");
const Signature k_enam = Signature::from_string("ENAM");
const Signature k_gnam = Signature::from_string("GNAM");
const Signature k_ctda = Signature::from_string("CTDA");

std::string zstring(const Subrecord& subrecord) {
  const auto* bytes = reinterpret_cast<const char*>(subrecord.data.data());
  std::string text(bytes, subrecord.data.size());
  if (const auto end = text.find('\0'); end != std::string::npos) text.resize(end);
  return text;
}

std::uint32_t u32(const Subrecord& subrecord, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, 4);
  return value;
}

IdleNode base_node(const Environment& env, const RecordRef& ref) {
  IdleNode node;
  node.form_key = ref.record->form_key;
  node.signature = ref.record->header.signature;
  node.plugin = ref.plugin;
  if (const auto editor_id = env.metadata(ref).editor_id) node.editor_id = std::string(*editor_id);
  return node;
}

void read_idle(const Environment& env, const RecordRef& ref, IdleNode& node) {
  const Record& record = *ref.record;
  if (record.undecodable) {
    node.malformed = true;
    return;
  }
  const Subrecord* anam = nullptr;
  const Subrecord* data = nullptr;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == k_anam) {
      if (anam != nullptr) node.malformed = true;
      anam = &subrecord;
    } else if (subrecord.signature == k_data) {
      if (data != nullptr) node.malformed = true;
      data = &subrecord;
    } else if (subrecord.signature == k_dnam) {
      node.behavior_graph = zstring(subrecord);
    } else if (subrecord.signature == k_enam) {
      node.animation_event = zstring(subrecord);
    } else if (subrecord.signature == k_gnam) {
      node.animation_file = zstring(subrecord);
    } else if (subrecord.signature == k_ctda) {
      ++node.conditions;
    }
  }
  if (anam != nullptr && anam->data.size() == 8) {
    node.parent = env.resolve_link(ref, RawFormId{u32(*anam, 0)});
    node.previous = env.resolve_link(ref, RawFormId{u32(*anam, 4)});
  } else {
    node.malformed = true;
  }
  if (data != nullptr && data->data.size() == 6) {
    const auto byte = [&](std::size_t at) { return std::to_integer<std::uint8_t>(data->data[at]); };
    node.loop_min = byte(0);
    node.loop_max = byte(1);
    node.flags = byte(2);
    node.group_section = byte(3);
    node.replay_delay = static_cast<std::uint16_t>(byte(4) | (byte(5) << 8));
  } else {
    node.malformed = true;
  }
}

bool is_empty(const FormKey& key) { return key.owner().empty() && key.local().value() == 0; }

struct Links {
  FormKey parent;
  FormKey previous;
};

}  // namespace

std::vector<IdleNode> idle_nodes(const Environment& env) {
  std::vector<IdleNode> nodes;
  std::set<FormKey> parents;
  for (const auto* ref : env.winners_of(k_idle)) {
    if (ref == nullptr || ref->record == nullptr) continue;
    if (env.metadata(*ref).deleted) continue;
    auto node = base_node(env, *ref);
    read_idle(env, *ref, node);
    if (!is_empty(node.parent)) parents.insert(node.parent);
    nodes.push_back(std::move(node));
  }
  for (const auto& key : parents) {
    const auto* ref = env.winner(key);
    if (ref == nullptr || ref->record == nullptr || ref->record->header.signature != k_aact) continue;
    if (env.metadata(*ref).deleted) continue;
    nodes.push_back(base_node(env, *ref));
  }
  return nodes;
}

std::vector<std::size_t> idle_children(const std::vector<IdleNode>& nodes, const FormKey& parent) {
  std::vector<std::size_t> siblings;
  for (std::size_t index = 0; index < nodes.size(); ++index) {
    if (nodes[index].signature == k_idle && nodes[index].parent == parent) siblings.push_back(index);
  }
  std::unordered_map<FormKey, std::size_t> position;
  for (const auto index : siblings) position.emplace(nodes[index].form_key, index);
  std::unordered_map<FormKey, std::vector<std::size_t>> followers;
  std::vector<std::size_t> heads;
  for (const auto index : siblings) {
    const auto& previous = nodes[index].previous;
    if (previous == nodes[index].form_key || !position.contains(previous)) {
      heads.push_back(index);
    } else {
      followers[previous].push_back(index);
    }
  }
  std::vector<std::size_t> ordered;
  std::set<std::size_t> placed;
  const auto walk = [&](std::size_t start) {
    std::vector<std::size_t> stack{start};
    while (!stack.empty()) {
      const auto index = stack.back();
      stack.pop_back();
      if (!placed.insert(index).second) continue;
      ordered.push_back(index);
      const auto next = followers.find(nodes[index].form_key);
      if (next == followers.end()) continue;
      for (auto it = next->second.rbegin(); it != next->second.rend(); ++it) stack.push_back(*it);
    }
  };
  for (const auto head : heads) walk(head);
  for (const auto index : siblings) walk(index);
  return ordered;
}

IdleMovePlan plan_idle_move(const std::vector<IdleNode>& nodes, const FormKey& idle, const FormKey& new_parent,
                            const FormKey& new_previous) {
  IdleMovePlan plan;
  std::unordered_map<FormKey, std::size_t> index_of;
  for (std::size_t index = 0; index < nodes.size(); ++index) index_of.emplace(nodes[index].form_key, index);

  const auto found = index_of.find(idle);
  if (found == index_of.end() || nodes[found->second].signature != k_idle) return plan;
  const auto& moving = nodes[found->second];
  if (!is_empty(new_parent) && !index_of.contains(new_parent)) {
    plan.status = IdleMoveStatus::parent_missing;
    return plan;
  }
  FormKey up = new_parent;
  for (std::size_t steps = 0; !is_empty(up) && steps <= nodes.size(); ++steps) {
    if (up == idle) {
      plan.status = IdleMoveStatus::would_cycle;
      return plan;
    }
    const auto parent = index_of.find(up);
    if (parent == index_of.end()) break;
    up = nodes[parent->second].parent;
  }

  std::map<FormKey, Links> links;
  const auto current = [&](const FormKey& key) -> Links& {
    const auto it = links.find(key);
    if (it != links.end()) return it->second;
    const auto& node = nodes[index_of.at(key)];
    return links.emplace(key, Links{node.parent, node.previous}).first->second;
  };

  const auto old_order = idle_children(nodes, moving.parent);
  std::vector<FormKey> remaining;
  for (const auto index : old_order) remaining.push_back(nodes[index].form_key);
  const auto at = std::find(remaining.begin(), remaining.end(), idle);
  if (at != remaining.end()) {
    if (std::next(at) != remaining.end()) current(*std::next(at)).previous = moving.previous;
    remaining.erase(at);
  }

  std::vector<FormKey> target;
  if (new_parent == moving.parent) {
    target = remaining;
  } else {
    for (const auto index : idle_children(nodes, new_parent)) target.push_back(nodes[index].form_key);
  }
  std::size_t insert_at = 0;
  if (!is_empty(new_previous)) {
    const auto previous = std::find(target.begin(), target.end(), new_previous);
    if (new_previous == idle || previous == target.end()) {
      plan.status = IdleMoveStatus::previous_not_sibling;
      return plan;
    }
    insert_at = static_cast<std::size_t>(std::distance(target.begin(), previous)) + 1;
  }
  if (insert_at < target.size()) current(target[insert_at]).previous = idle;
  auto& moved = current(idle);
  moved.parent = new_parent;
  moved.previous = new_previous;

  const auto changed = [&](const FormKey& key, const Links& value) {
    const auto& node = nodes[index_of.at(key)];
    return value.parent != node.parent || value.previous != node.previous;
  };
  if (changed(idle, links.at(idle))) plan.changes.push_back({idle, moved.parent, moved.previous});
  for (const auto& [key, value] : links) {
    if (key != idle && changed(key, value)) plan.changes.push_back({key, value.parent, value.previous});
  }
  plan.status = plan.changes.empty() ? IdleMoveStatus::unchanged : IdleMoveStatus::planned;
  return plan;
}

}  // namespace fo4::env
