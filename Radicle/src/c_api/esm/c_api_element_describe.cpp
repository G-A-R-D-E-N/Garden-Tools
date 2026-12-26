#include "fo4/c_api_element_ops.h"

#include "../core/c_api_json_reply.hpp"
#include "c_api_element_internal.hpp"

#include <algorithm>
#include <exception>
#include <new>
#include <string>
#include <utility>

namespace {

using namespace radicle_c_element;
using nlohmann::json;

struct Target {
  const fo4::Plugin& plugin;
  const fo4::Record& record;
  fo4::FormKey key;
  std::string path;
  bool writable{false};
};

struct Actions {
  bool add{false};
  bool remove{false};
  bool create{false};
  bool move_up{false};
  bool move_down{false};
  bool clear{false};
  std::string offered;
  std::string element;
  std::size_t count{0};
};

json reply(const Actions& actions) {
  return {{"canAdd", actions.add},
          {"canRemove", actions.remove},
          {"canCreate", actions.create},
          {"templates", actions.add ? json::array({actions.offered}) : json::array()},
          {"elementType", actions.element},
          {"canMoveUp", actions.move_up},
          {"canMoveDown", actions.move_down},
          {"canClear", actions.clear},
          {"count", actions.count}};
}

json unavailable(const std::string& reason) { return {{"error", reason}}; }

// Invariant: every can* answer comes from running the write on a throwaway copy.
template <typename Mutate>
bool probe(const Target& target, Mutate&& mutate) {
  if (!target.writable) return false;
  auto copy = target.plugin;
  try {
    return mutate(copy) == fo4::FieldStatus::ok;
  } catch (const fo4::schema::SubrecordGroupBlockError& refused) {
    if (refused.kind() == fo4::schema::SubrecordGroupBlockError::Kind::malformed) throw;
    return false;
  } catch (const std::exception&) {
    return false;
  }
}

json describe_template(const Target& target, const TemplateTarget& wanted) {
  const auto group = template_group(target.record);
  Actions actions;
  actions.offered = actions.element = "ObjectTemplate";
  if (fo4::record_list_size(target.plugin, target.key, group, actions.count) != fo4::FieldStatus::ok) {
    return unavailable("List container is not present in this record");
  }
  if (wanted.index && *wanted.index >= actions.count) return unavailable("List element index is out of range.");
  actions.add = !wanted.index && probe(target, [&](fo4::Plugin& copy) {
    return fo4::insert_record_list_element(copy, target.key, group, actions.count, nullptr);
  });
  actions.remove = wanted.index && probe(target, [&](fo4::Plugin& copy) {
    return fo4::remove_record_list_element(copy, target.key, group, *wanted.index);
  });
  return reply(actions);
}

bool can_create(const Target& target) {
  auto copy = target.plugin;
  auto status = fo4::create_record(copy, target.record.header.signature, "").status;
  if (status == fo4::RecordCreateStatus::invalid_editor_id) {
    copy = target.plugin;
    status = fo4::create_record(copy, target.record.header.signature, "FO4IDEProbe").status;
  }
  return status == fo4::RecordCreateStatus::created;
}

json describe_subrecord(const Target& target, const AuthoringPath& path) {
  Actions actions;
  actions.element = "Subrecord";
  actions.offered = path.signature.to_string();
  actions.count = static_cast<std::size_t>(
      std::count_if(target.record.subrecords.begin(), target.record.subrecords.end(),
                    [&](const auto& subrecord) { return subrecord.signature == path.signature; }));
  if (!target.writable) return reply(actions);
  auto copy = target.plugin;
  actions.add = fo4::add_record_subrecord(copy, target.key, path.signature) == fo4::SubrecordAddStatus::added;
  if (path.occurrence) {
    copy = target.plugin;
    actions.remove = fo4::remove_record_subrecord(copy, target.key, path.signature, *path.occurrence) ==
                     fo4::SubrecordRemoveStatus::removed;
  }
  actions.create = can_create(target);
  return reply(actions);
}

json describe_generic(const Target& target, std::string link_error) {
  std::string error;
  const auto list = resolve_generic_list(target.plugin, target.key, target.record, target.path, error);
  if (!list) return unavailable(error.empty() ? link_error : error);
  if (list->index && *list->index >= list->count) return unavailable("List element index is out of range.");
  Actions actions;
  actions.offered = actions.element = list->group ? "Struct" : "Element";
  actions.count = list->count;
  const bool indexed = list->index.has_value();
  const auto index = list->index.value_or(0);
  const auto moves = [&](std::size_t to) {
    return probe(target, [&](fo4::Plugin& copy) {
      return fo4::move_record_list_element(copy, target.key, list->path, index, to);
    });
  };
  actions.add = probe(target, [&](fo4::Plugin& copy) {
    return fo4::insert_record_list_element(copy, target.key, list->path, list->index.value_or(list->count), nullptr);
  });
  actions.remove = indexed && probe(target, [&](fo4::Plugin& copy) {
    return fo4::remove_record_list_element(copy, target.key, list->path, index);
  });
  actions.move_up = indexed && index > 0 && moves(index - 1);
  actions.move_down = indexed && index + 1 < list->count && moves(index + 1);
  return reply(actions);
}

std::string link_template(const LinkList& list) {
  const auto targets = list.nested ? fo4::schema::nested_formlink_list_targets(list.inner)
                                   : fo4::schema::formlink_list_targets(list.simple);
  if (targets.size() == 1) return "FormLink<" + targets.front().to_string() + ">";
  return "FormLink";
}

bool can_insert_null(const Target& target, const LinkList& list, std::size_t at) {
  const bool allowed = list.nested ? list.inner.can_insert && list.inner.nullable
                                   : list.simple.can_insert && list.simple.nullable;
  if (!target.writable || !allowed) return false;
  auto copy = target.plugin;
  const auto status = list.nested ? fo4::schema::insert_record_nested_formlink_list_null_element(
                                        copy, target.key, list.inner, list.container, at)
                                  : fo4::schema::insert_record_formlink_list_null_element(
                                        copy, target.key, list.simple, at);
  return status == fo4::schema::FormLinkListMutationStatus::updated;
}

json describe_link(const Target& target, const LinkList& list) {
  const auto count = link_count(target.plugin, target.key, list);
  if (!count) return unavailable("List container is not present in this record.");
  if (list.index && *list.index >= *count) return unavailable("List element index is out of range.");
  Actions actions;
  actions.element = "FormLink";
  actions.offered = link_template(list);
  actions.count = *count;
  const bool indexed = list.index.has_value();
  const auto index = list.index.value_or(0);
  actions.add = can_insert_null(target, list, list.index.value_or(*count));
  actions.remove = target.writable && indexed;
  actions.move_up = target.writable && indexed && index > 0;
  actions.move_down = target.writable && indexed && index + 1 < *count;
  actions.clear = target.writable && !indexed && *count > 0;
  return reply(actions);
}

json describe_path(const Target& target) {
  if (const auto wanted = template_target(target.record, target.path)) return describe_template(target, *wanted);
  if (const auto path = authoring_path(target.record, target.path)) return describe_subrecord(target, *path);
  std::string error;
  if (const auto list = resolve_link_list(target.record, target.path, error)) return describe_link(target, *list);
  return describe_generic(target, std::move(error));
}

json describe(fo4::Plugin& plugin, const char* record_text, const char* path, bool writable) {
  fo4::FormKey key;
  try {
    key = record_key(record_text);
  } catch (const Refusal& refusal) {
    return {{"error", {{"type", refusal.type}, {"message", refusal.message}}}};
  }
  fo4::assign_record_form_keys(plugin);
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return unavailable("Record '" + std::string(record_text) + "' not found.");
  json out;
  try {
    out = describe_path({plugin, *record, key, path, writable});
  } catch (const std::exception& error) {
    out = unavailable(error.what());
  }
  if (const auto raw = raw_path(path)) {
    out["canReset"] = writable && fo4::can_reset_record_struct(plugin, key, raw->signature, raw->ordinal);
    out["canChangeMember"] =
        writable && fo4::can_change_record_union_member(plugin, key, raw->signature, raw->ordinal);
  }
  return out;
}

}  // namespace

radicle_status radicle_plugin_describe_element(radicle_plugin* plugin, const char* record_utf8,
                                               const char* path_utf8, int32_t writable, uint8_t** out_json,
                                               size_t* out_size) {
  using namespace radicle_c_detail;
  clear_error();
  if (!all_present(plugin, record_utf8, path_utf8, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, record, path and outputs are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  try {
    return copy_json(describe(plugin->value, record_utf8, path_utf8, writable != 0), out_json, out_size);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while describing an element");
  }
}
