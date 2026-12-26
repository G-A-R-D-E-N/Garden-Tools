#include "c_api_typed_json.hpp"

#include "fo4/forms/npc_visual.hpp"
#include "fo4/forms/ui_records.hpp"

#include <algorithm>

namespace radicle_c_typed {
namespace {

json race_json(const fo4::env::Environment& env, const fo4::FormKey& key) {
  std::string editor_id;
  if (const auto* ref = env.winner(key)) {
    editor_id = utf8(env.metadata(*ref).editor_id.value_or(std::string_view{}));
  }
  return {{"formKey", key.to_string()}, {"editorId", editor_id}};
}

json model_paths(const std::vector<fo4::forms::NpcVisualPart>& parts) {
  auto out = json::array();
  for (const auto& part : parts) {
    auto path = part.mesh_entry.starts_with("meshes/") ? part.mesh_entry.substr(7) : part.mesh_entry;
    std::replace(path.begin(), path.end(), '/', '\\');
    out.push_back(utf8(path));
  }
  return out;
}

json text_or_null(const std::optional<std::string>& stored) { return stored ? json(utf8(*stored)) : json(nullptr); }

}  // namespace

// Constraint: args is [formKey, race, sex].
json read_form_visual(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 0));
  const auto race = string_arg(args, 1);
  const auto sex = string_arg(args, 2);
  if (!sex.empty() && sex != "male" && sex != "female") {
    throw Refusal("InvalidArgument", "sex must be male, female or empty");
  }
  const auto& env = context.env;
  const auto* ref = env.winner(key);
  if (ref == nullptr) throw Refusal("RecordNotFound", "No loaded record " + key.to_string());
  const auto signature = ref->record->header.signature;
  if (signature == fo4::Signature::from_string("NPC_")) {
    const auto visual = fo4::forms::decode_npc_visual(env, *ref);
    return {{"kind", "NPC_"},
            {"race", visual.race ? race_json(env, *visual.race) : json(nullptr)},
            {"female", visual.female},
            {"races", json::array()},
            {"models", model_paths(visual.parts)},
            {"stubs", visual.stubs}};
  }
  if (signature != fo4::Signature::from_string("ARMO")) {
    throw Refusal("WrongRecordType", "get_form_visual takes an NPC_ or ARMO record: " + key.to_string());
  }
  std::optional<fo4::FormKey> requested;
  if (!race.empty()) requested = form_key(race);
  const auto summary = fo4::forms::decode_armor_visual_summary(env, *ref, requested, sex == "female", false);
  auto races = json::array();
  for (const auto& entry : summary.available_races) races.push_back(race_json(env, entry));
  return {{"kind", "ARMO"},
          {"race", summary.selected_race ? race_json(env, *summary.selected_race) : json(nullptr)},
          {"female", summary.female},
          {"races", std::move(races)},
          {"models", model_paths(summary.addons.parts)},
          {"stubs", summary.addons.stubs}};
}

// Constraint: args is [plugin, formKey]; an empty plugin reads the winner.
json read_swap(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto version = version_of(context.env, string_arg(args, 0), key);
  if (version.record.header.signature != fo4::Signature::from_string("MSWP")) {
    throw Refusal("WrongRecordType", "get_material_swap requires an MSWP record: " + key.to_string());
  }
  const auto swap = fo4::forms::read_material_swap(version.record);
  if (!swap) {
    throw Refusal("MaterialSwapLayout", "The substitutions of " + key.to_string() +
                                            " are not in the expected BNAM, SNAM, FNAM, CNAM layout");
  }
  auto substitutions = json::array();
  for (const auto& entry : swap->substitutions) {
    substitutions.push_back(
        {{"original", utf8(entry.original)},
         {"replacement", text_or_null(entry.replacement)},
         {"folder", text_or_null(entry.folder)},
         {"colorRemappingIndex", entry.color_remapping_index ? json(*entry.color_remapping_index) : json(nullptr)}});
  }
  return {{"formKey", key.to_string()},
          {"treeFolder", text_or_null(swap->tree_folder)},
          {"substitutions", std::move(substitutions)}};
}

}  // namespace radicle_c_typed
