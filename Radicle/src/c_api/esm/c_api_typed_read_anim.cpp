#include "c_api_typed_json.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/npc_visual.hpp"

#include <algorithm>
#include <set>

namespace radicle_c_typed {
namespace {

json node_json(const fo4::env::Environment& env, const std::vector<fo4::env::IdleNode>& nodes,
               const fo4::env::IdleNode& node) {
  auto children = json::array();
  for (const auto index : fo4::env::idle_children(nodes, node.form_key)) {
    children.push_back(nodes[index].form_key.to_string());
  }
  return {{"formKey", node.form_key.to_string()},
          {"type", node.signature.to_string()},
          {"editorId", utf8(node.editor_id)},
          {"plugin", plugin_name(env, node.plugin)},
          {"parent", key_json(node.parent)},
          {"previous", key_json(node.previous)},
          {"behaviorGraph", utf8(node.behavior_graph)},
          {"animationEvent", utf8(node.animation_event)},
          {"animationFile", utf8(node.animation_file)},
          {"loopMin", node.loop_min},
          {"loopMax", node.loop_max},
          {"flags", node.flags},
          {"replayDelay", node.replay_delay},
          {"conditions", node.conditions},
          {"malformed", node.malformed},
          {"children", children}};
}

// Constraint: order is the AACT groups, the top level, idles with an unknown parent, then idles a cycle hides.
std::vector<fo4::FormKey> idle_roots(const std::vector<fo4::env::IdleNode>& nodes) {
  const auto idle = fo4::Signature::from_string("IDLE");
  std::set<fo4::FormKey> known;
  for (const auto& node : nodes) known.insert(node.form_key);
  std::vector<fo4::FormKey> roots;
  for (const auto& node : nodes) {
    if (node.signature != idle) roots.push_back(node.form_key);
  }
  for (const auto index : fo4::env::idle_children(nodes, fo4::FormKey{})) roots.push_back(nodes[index].form_key);
  for (const auto& node : nodes) {
    if (node.signature == idle && node.parent != fo4::FormKey{} && !known.contains(node.parent)) {
      roots.push_back(node.form_key);
    }
  }
  std::set<fo4::FormKey> reached;
  const auto reach = [&](const fo4::FormKey& start) {
    std::vector<fo4::FormKey> pending{start};
    while (!pending.empty()) {
      const auto key = pending.back();
      pending.pop_back();
      if (!reached.insert(key).second) continue;
      for (const auto index : fo4::env::idle_children(nodes, key)) pending.push_back(nodes[index].form_key);
    }
  };
  for (const auto& key : roots) reach(key);
  for (const auto& node : nodes) {
    if (reached.contains(node.form_key)) continue;
    roots.push_back(node.form_key);
    reach(node.form_key);
  }
  return roots;
}

json skeleton_entry(const fo4::Record& race, bool female) {
  const auto model = fo4::forms::race_skeleton_model(race, female);
  return model ? json(utf8(fo4::forms::npc_visual_hkx_entry(*model))) : json(nullptr);
}

}  // namespace

json read_idle_tree(const ReadContext& context, const json&) {
  const auto nodes = fo4::env::idle_nodes(context.env);
  auto list = json::array();
  for (const auto& node : nodes) list.push_back(node_json(context.env, nodes, node));
  auto roots = json::array();
  for (const auto& key : idle_roots(nodes)) roots.push_back(key.to_string());
  return {{"nodes", list}, {"roots", roots}};
}

json read_race_skeletons(const ReadContext& context, const json&) {
  auto races = json::array();
  for (const auto* ref : context.env.winners_of(fo4::Signature::from_string("RACE"))) {
    if (ref == nullptr || ref->record == nullptr) continue;
    auto male = skeleton_entry(*ref->record, false);
    auto female = skeleton_entry(*ref->record, true);
    if (male.is_null() && female.is_null()) continue;
    const auto meta = context.env.metadata(*ref);
    races.push_back({{"formKey", meta.form_key.to_string()},
                     {"editorId", utf8(meta.editor_id.value_or(std::string_view{}))},
                     {"male", male},
                     {"female", female}});
  }
  std::sort(races.begin(), races.end(), [](const json& a, const json& b) {
    return a.at("editorId").get<std::string>() < b.at("editorId").get<std::string>();
  });
  return {{"races", races}};
}

json read_actor_bodies(const ReadContext& context, const json& args) {
  auto folder = string_arg(args, 0);
  if (folder.find_first_not_of("/\\") == std::string::npos) {
    throw Refusal("ActorFolderMissing", "Actor folder is empty");
  }
  folder = fo4::forms::npc_visual_mesh_entry(folder);
  while (folder.ends_with('/')) folder.pop_back();
  folder += '/';
  auto races = json::array();
  for (const auto* ref : context.env.winners_of(fo4::Signature::from_string("RACE"))) {
    if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) continue;
    auto male = skeleton_entry(*ref->record, false);
    auto female = skeleton_entry(*ref->record, true);
    auto meshes = json::array();
    auto notes = json::array();
    for (const bool is_female : {false, true}) {
      const auto& skeleton = is_female ? female : male;
      if (skeleton.is_null() || !skeleton.get<std::string>().starts_with(folder)) continue;
      try {
        const auto skin = fo4::forms::decode_race_skin(context.env, *ref, is_female);
        if (!skin) continue;
        for (const auto& part : skin->parts) {
          meshes.push_back({{"mesh", utf8(part.mesh_entry)},
                            {"female", is_female},
                            {"body", (part.biped_slots & skin->body_slots) != 0}});
        }
        for (const auto& stub : skin->stubs) notes.push_back(utf8(stub));
      } catch (const fo4::forms::NpcVisualError& error) {
        notes.push_back(utf8(error.what()));
      }
    }
    if (meshes.empty() && notes.empty()) continue;
    const auto meta = context.env.metadata(*ref);
    races.push_back({{"formKey", meta.form_key.to_string()},
                     {"editorId", utf8(meta.editor_id.value_or(std::string_view{}))},
                     {"male", male},
                     {"female", female},
                     {"meshes", meshes},
                     {"notes", notes}});
  }
  std::sort(races.begin(), races.end(), [](const json& a, const json& b) {
    return a.at("editorId").get<std::string>() < b.at("editorId").get<std::string>();
  });
  return {{"races", races}};
}

}  // namespace radicle_c_typed
