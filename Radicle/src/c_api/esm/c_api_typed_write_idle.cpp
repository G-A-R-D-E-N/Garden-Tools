#include "c_api_typed_write.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/formlink_lists.hpp"

#include <unordered_map>

namespace radicle_c_typed {
namespace {

using Nodes = std::unordered_map<fo4::FormKey, const fo4::env::IdleNode*>;

fo4::FormKey optional_key(const json& args, std::size_t index) {
  const auto text = string_arg(args, index);
  return text.empty() ? fo4::FormKey{} : form_key(text);
}

void check_plan(fo4::env::IdleMoveStatus status, const std::string& idle) {
  using Status = fo4::env::IdleMoveStatus;
  switch (status) {
    case Status::planned:
    case Status::unchanged: return;
    case Status::idle_missing: throw Refusal("IdleNotFound", "No loaded IDLE record is " + idle);
    case Status::parent_missing:
      throw Refusal("IdleParentNotFound",
                    "The new parent must be a loaded IDLE or AACT record, or empty for the top level");
    case Status::previous_not_sibling:
      throw Refusal("IdlePreviousNotSibling", "The idle to place after must be another child of the new parent");
    case Status::would_cycle:
      throw Refusal("IdleMoveCycle", "An idle cannot be moved under itself or one of its own children");
  }
  throw Refusal("IdleMoveFailed", "The idle could not be moved: " + idle);
}

// Constraint: an edit must win the load order and may not need a master that loads after the edited plugin.
void check_change(const EditContext& context, const fo4::env::IdleLinkChange& change, const fo4::env::IdleNode& node) {
  const auto& env = context.env;
  if (node.malformed) {
    throw Refusal("IdleMalformed", "The parent and sibling links of " + change.idle.to_string() + " (" +
                                       node.editor_id + ") could not be read");
  }
  const auto target = env.find_plugin(context.name);
  if (!target) return;
  if (node.plugin > *target) {
    throw Refusal("IdleOverrideLoses", plugin_name(env, node.plugin) + " loads after " + context.name +
                                           " and also changes " + change.idle.to_string() +
                                           ", so an edit here would not win");
  }
  for (const auto& link : {change.parent, change.previous}) {
    if (link == fo4::FormKey{} || link.owner() == context.plugin.key) continue;
    const auto owner = env.find_plugin(link.owner().filename());
    if (!owner || *owner <= *target) continue;
    throw Refusal("IdleLinkLoadsLater", plugin_name(env, *owner) + " loads after " + context.name + ", so " +
                                            context.name + " cannot link " + change.idle.to_string() + " to " +
                                            link.to_string() + " without a master that loads after it");
  }
}

void order_added_masters(EditContext& context, std::size_t kept) {
  const auto& declared = context.plugin.header.masters;
  if (declared.size() <= kept) return;
  std::vector<fo4::MasterDescriptor> masters;
  for (std::size_t index = 0; index < declared.size(); ++index) {
    const fo4::MasterDescriptor master{declared[index].key, declared[index].kind};
    if (index < kept) {
      masters.push_back(master);
    } else {
      place_master(masters, context.env, master);
    }
  }
  remap_masters(context, std::move(masters));
}

json copy_missing(EditContext& context, const std::vector<fo4::env::IdleLinkChange>& changes) {
  json created = json::array();
  for (const auto& change : changes) {
    if (fo4::find_record(context.plugin, change.idle) != nullptr) continue;
    const auto idle = change.idle.to_string();
    const auto* winner = context.env.winner(change.idle);
    if (winner == nullptr) check_plan(fo4::env::IdleMoveStatus::idle_missing, idle);
    const auto kept = context.plugin.header.masters.size();
    const auto status =
        fo4::copy_record_as_override(context.plugin, context.env.plugin(winner->plugin), change.idle, false,
                                     fo4::patch::environment_type_lookup(context.env, context.plugin));
    if (status != fo4::RecordCopyStatus::inserted && status != fo4::RecordCopyStatus::replaced) {
      throw Refusal("IdleOverrideFailed", "Could not copy " + idle + " into " + context.name);
    }
    order_added_masters(context, kept);
    created.push_back(idle);
  }
  return created;
}

json write_links(EditContext& context, const std::vector<fo4::env::IdleLinkChange>& changes, const Nodes& nodes) {
  const auto parent = fo4::schema::formlink_field_descriptor("IDLE\\Parent");
  const auto previous = fo4::schema::formlink_field_descriptor("IDLE\\Previous");
  if (!parent || !previous) {
    throw Refusal("IdleSchemaMissing", "The IDLE parent and previous fields are not in the schema");
  }
  json changed = json::array();
  for (const auto& change : changes) {
    ensure_owner_master(context, change.parent.owner());
    ensure_owner_master(context, change.previous.owner());
    for (const auto& [field, value] : {std::pair{&*parent, &change.parent}, std::pair{&*previous, &change.previous}}) {
      const auto status = fo4::set_record_formlink_field(context.plugin, change.idle, *field, 0, *value);
      if (status != fo4::FormLinkFieldMutationStatus::updated &&
          status != fo4::FormLinkFieldMutationStatus::unchanged) {
        throw Refusal("IdleLinkWriteFailed", "Could not write the ANAM links of " + change.idle.to_string());
      }
    }
    changed.push_back({{"formKey", change.idle.to_string()},
                       {"editorId", utf8(nodes.at(change.idle)->editor_id)},
                       {"parent", key_json(change.parent)},
                       {"previous", key_json(change.previous)}});
  }
  return changed;
}

}  // namespace

Edit move_idle(EditContext& context, const json& args) {
  const auto idle = form_key(string_arg(args, 1));
  const auto parent = optional_key(args, 2);
  const auto previous = optional_key(args, 3);
  const auto nodes = fo4::env::idle_nodes(context.env);
  const auto plan = fo4::env::plan_idle_move(nodes, idle, parent, previous);
  check_plan(plan.status, idle.to_string());
  json reply = {{"moved", idle.to_string()}, {"changed", json::array()}, {"overridesCreated", json::array()}};
  if (plan.status == fo4::env::IdleMoveStatus::unchanged) return {reply, false};
  Nodes by_key;
  for (const auto& node : nodes) by_key.emplace(node.form_key, &node);
  for (const auto& change : plan.changes) check_change(context, change, *by_key.at(change.idle));
  reply["overridesCreated"] = copy_missing(context, plan.changes);
  reply["changed"] = write_links(context, plan.changes, by_key);
  return {reply, true};
}

}  // namespace radicle_c_typed
