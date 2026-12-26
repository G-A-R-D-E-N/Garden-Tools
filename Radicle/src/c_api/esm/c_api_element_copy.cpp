#include "fo4/c_api_element_ops.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>
#include <exception>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using LoadOrder = std::vector<fo4::MasterDescriptor>;

std::string copy_reason(fo4::SubrecordCopyStatus status) {
  switch (status) {
    case fo4::SubrecordCopyStatus::copied: return "";
    case fo4::SubrecordCopyStatus::record_missing: return "RecordNotFound: Record is not present";
    case fo4::SubrecordCopyStatus::source_missing: return "RecordNotFound: Source record is not present";
    case fo4::SubrecordCopyStatus::source_occurrence_missing:
      return "ElementIndexOutOfRange: Source element is not present";
    case fo4::SubrecordCopyStatus::occurrence_unreachable:
      return "ElementIndexOutOfRange: Element cannot be placed at this occurrence";
    case fo4::SubrecordCopyStatus::owner_not_master:
      return "ElementLinkNeedsMaster: a record this element links to is in a plugin that is not a master of this plugin";
    case fo4::SubrecordCopyStatus::not_authorable:
      return "ElementNotAuthorable: Subrecord is coupled or has no independent authoring rule";
    case fo4::SubrecordCopyStatus::unknown_order:
      return "ElementUnknownOrder: A valid insertion order cannot be established";
    case fo4::SubrecordCopyStatus::no_default:
      return "ElementNoDefault: No usable default is proven for this subrecord";
    case fo4::SubrecordCopyStatus::localized_mismatch:
      return "ElementLocalized: Localized text IDs copy only within one localized plugin or between inline plugins";
    case fo4::SubrecordCopyStatus::localized_unresolved:
      return "ElementLocalized: The source string tables do not hold this localized text";
  }
  return "ElementCopyFailed: Unknown copy status";
}

std::optional<std::size_t> load_index(const LoadOrder& order, const fo4::PluginKey& key) {
  for (std::size_t index = 0; index < order.size(); ++index) {
    if (order[index].key == key) return index;
  }
  return std::nullopt;
}

// Invariant: a new master goes before the first declared master that loads later, and never after the plugin that declares it.
std::string insert_master(fo4::Plugin& plugin, const fo4::PluginKey& owner, const LoadOrder& order) {
  if (owner.empty() || owner == plugin.key) return "";
  const auto& declared = plugin.header.masters;
  if (std::any_of(declared.begin(), declared.end(), [&](const auto& master) { return master.key == owner; })) return "";
  const auto at = load_index(order, owner);
  if (!at) return "";
  const auto target = load_index(order, plugin.key);
  if (target && *target <= *at) {
    return "MasterOrderInvalid: Master " + std::string(owner.filename()) + " does not load before " +
           std::string(plugin.key.filename()) + "; a master must precede the plugin that declares it";
  }
  LoadOrder masters;
  bool placed = false;
  for (const auto& master : declared) {
    const auto position = load_index(order, master.key);
    if (!placed && position && *position > *at) {
      masters.push_back(order[*at]);
      placed = true;
    }
    masters.push_back({master.key, master.kind});
  }
  if (!placed) masters.push_back(order[*at]);
  plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
  fo4::assign_record_form_keys(plugin);
  return "";
}

struct CopyRequest {
  fo4::FormKey destination_key;
  fo4::FormKey source_key;
  fo4::Signature signature;
  std::size_t occurrence;
};

std::string copy_with_masters(fo4::Plugin& destination, const radicle_plugin& source, const CopyRequest& request,
                              const LoadOrder& order) {
  std::vector<fo4::PluginKey> missing;
  fo4::SubrecordCopyOptions options{&missing, source.tables_loaded ? &source.tables : nullptr};
  auto trial = destination;
  auto status = fo4::copy_record_subrecord(trial, request.destination_key, source.value, request.source_key,
                                           request.signature, request.occurrence, options);
  if (status == fo4::SubrecordCopyStatus::owner_not_master && !missing.empty()) {
    trial = destination;
    for (const auto& owner : missing) {
      if (auto refusal = insert_master(trial, owner, order); !refusal.empty()) return refusal;
    }
    status = fo4::copy_record_subrecord(trial, request.destination_key, source.value, request.source_key,
                                        request.signature, request.occurrence, {nullptr, options.source_strings});
  }
  if (status == fo4::SubrecordCopyStatus::copied) destination = std::move(trial);
  return copy_reason(status);
}

}  // namespace

radicle_status radicle_plugin_copy_record_subrecord(radicle_plugin* destination, radicle_form_key destination_key,
                                                    radicle_plugin* source, radicle_form_key source_key,
                                                    const char* signature, size_t occurrence,
                                                    const char* const* load_order, const int32_t* load_order_kinds,
                                                    size_t load_order_count, uint8_t** out_json, size_t* out_size) {
  using namespace radicle_c_detail;
  using namespace radicle_c_env_detail;
  clear_error();
  const auto to = to_form_key(destination_key);
  const auto from = to_form_key(source_key);
  const auto wanted = to_signature(signature);
  if (!all_present(destination, source, load_order, load_order_kinds, out_json, out_size) || !to || !from || !wanted) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugins, record keys, signature, load order and outputs are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  try {
    LoadOrder order;
    for (size_t index = 0; index < load_order_count; ++index) {
      if (load_order[index] == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "load order names are required");
      order.push_back({fo4::PluginKey::from_filename(load_order[index]),
                       load_order_kinds[index] == RADICLE_PLUGIN_LIGHT ? fo4::PluginKind::light
                                                                       : fo4::PluginKind::full});
    }
    fo4::assign_record_form_keys(destination->value);
    fo4::assign_record_form_keys(source->value);
    const auto reason =
        copy_with_masters(destination->value, *source, {*to, *from, *wanted, occurrence}, order);
    return copy_json({{"copied", reason.empty()}, {"reason", reason}}, out_json, out_size);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while copying an element");
  }
}
