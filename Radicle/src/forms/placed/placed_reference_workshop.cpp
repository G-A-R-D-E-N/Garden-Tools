#include "fo4/forms/cell_edit.hpp"

#include "fo4/binary/raw.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_authoring.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

bool live_reference(const fo4::env::RecordRef* ref) {
  return ref != nullptr && ref->record != nullptr && !ref->record->header.flags.is_deleted() &&
         ref->record->header.signature == Signature::from_string("REFR");
}

std::optional<FormKey> link_field(const fo4::env::Environment& env, const fo4::env::RecordRef& ref, const char* signature) {
  const auto wanted = Signature::from_string(signature);
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != wanted || sub.data.size() != 4) continue;
    const auto key = env.resolve_link(ref, RawFormId{binary::raw::read_u32(sub.data, 0)});
    if (key.owner().empty() && key.local().value() == 0) return std::nullopt;
    return key;
  }
  return std::nullopt;
}

bool links_to(const fo4::env::PlacedReferenceData& from, const FormKey& keyword, const FormKey& target) {
  for (const auto& link : from.linked_references) {
    if (link.keyword == keyword && link.reference == target) return true;
  }
  return false;
}

struct Findings {
  const fo4::env::RecordRef* workbench{nullptr};
  fo4::env::PlacedReferenceData data;
  std::optional<FormKey> primitive;
  std::optional<FormKey> location;
};

Findings inspect(const fo4::env::Environment& env, const WorkshopSetup& setup, WorkshopReport& report) {
  Findings found;
  found.workbench = env.winner(setup.workbench);
  if (!live_reference(found.workbench)) {
    report.issues.push_back({"workbench_missing", "The workbench is not a live placed reference.", false, false});
    found.workbench = nullptr;
    return found;
  }
  found.data = fo4::env::decode_placed_reference(env, *found.workbench);
  const auto* base = found.data.base ? env.winner(*found.data.base) : nullptr;
  const auto type = base != nullptr && base->record != nullptr ? base->record->header.signature.to_string() : std::string();
  if (type != "CONT" && type != "FURN") {
    report.issues.push_back({"workbench_base", "The workbench base must be a container or furniture record" +
                                                   (type.empty() ? std::string(".") : " (it is " + type + ")."),
                             false, false});
  }

  const auto cell = env.cell_of(*found.workbench);
  const auto* cell_ref = cell ? env.winner(*cell) : nullptr;
  found.location = link_field(env, *found.workbench, "XLCN");
  if (!found.location && cell_ref != nullptr && cell_ref->record != nullptr) found.location = link_field(env, *cell_ref, "XLCN");
  report.location = found.location;
  if (!found.location) {
    report.issues.push_back({"location_missing", "Neither the workbench nor its cell has a location.", setup.location.has_value(), false});
  }

  const auto candidate = [&](const FormKey& key) {
    const auto* ref = env.winner(key);
    return live_reference(ref) ? std::optional<fo4::env::PlacedReferenceData>(fo4::env::decode_placed_reference(env, *ref))
                               : std::nullopt;
  };
  for (const auto& link : found.data.linked_references) {
    if (link.keyword != setup.primitive_keyword) continue;
    const auto target = candidate(link.reference);
    if (target && target->primitive) found.primitive = link.reference;
  }
  if (!found.primitive && setup.primitive) {
    const auto target = candidate(*setup.primitive);
    if (target && target->primitive && links_to(*target, setup.primitive_keyword, setup.workbench)) found.primitive = *setup.primitive;
  }
  report.linked_primitive = found.primitive;
  if (!found.primitive) {
    const auto supplied = setup.primitive ? candidate(*setup.primitive) : std::nullopt;
    if (setup.primitive && !(supplied && supplied->primitive)) {
      report.issues.push_back({"primitive_invalid", "The chosen build-area reference has no primitive.", false, false});
    } else {
      const bool fixable = setup.primitive.has_value() || setup.primitive_base.has_value();
      report.issues.push_back({"primitive_missing",
                               "No build-area primitive is linked to the workbench with the workshop primitive keyword.",
                               fixable, false});
    }
  }
  return found;
}

std::vector<LinkedReferenceEdit> current_links(const Plugin& plugin, const Record& record) {
  std::vector<LinkedReferenceEdit> links;
  const auto context = plugin_form_id_context(plugin);
  for (const auto& sub : record.subrecords) {
    if (sub.signature != Signature::from_string("XLKR") || (sub.data.size() != 4 && sub.data.size() != 8)) continue;
    const auto read = [&](std::size_t at) {
      const auto raw = binary::raw::read_u32(sub.data, at);
      return raw == 0 ? std::optional<FormKey>{} : std::optional<FormKey>{resolve_plugin_form_id(RawFormId{raw}, context)};
    };
    LinkedReferenceEdit link;
    if (sub.data.size() == 8) {
      link.keyword = read(0);
      const auto reference = read(4);
      if (!reference) continue;
      link.reference = *reference;
    } else {
      const auto reference = read(0);
      if (!reference) continue;
      link.reference = *reference;
    }
    links.push_back(std::move(link));
  }
  return links;
}

bool holds_primitive(const Plugin& plugin, const fo4::env::Environment& env, const FormKey& key) {
  if (const auto* local = find_record(plugin, key)) {
    return !local->header.flags.is_deleted() && find_subrecord(*local, Signature::from_string("XPRM"));
  }
  const auto* ref = env.winner(key);
  return live_reference(ref) && fo4::env::decode_placed_reference(env, *ref).primitive.has_value();
}

// The environment is as loaded, so an earlier unsaved apply shows only in the patch's workbench record.
void drop_issues_fixed_in_patch(const Plugin& plugin, const fo4::env::Environment& env, const WorkshopSetup& setup,
                                WorkshopReport& report) {
  const auto* record = find_record(plugin, setup.workbench);
  if (record == nullptr) return;
  for (const auto& link : current_links(plugin, *record)) {
    if (link.keyword == setup.primitive_keyword && holds_primitive(plugin, env, link.reference)) {
      report.linked_primitive = link.reference;
    }
  }
  const auto* location = find_subrecord(*record, Signature::from_string("XLCN"));
  if (location != nullptr && location->data.size() == 4) {
    report.location = resolve_plugin_form_id(RawFormId{binary::raw::read_u32(location->data, 0)},
                                             plugin_form_id_context(plugin));
  }
  std::erase_if(report.issues, [&](const auto& issue) {
    return (issue.code == "location_missing" && location != nullptr) ||
           (issue.code == "primitive_missing" && report.linked_primitive.has_value());
  });
}

}  // namespace

WorkshopReport validate_workshop_setup(const fo4::env::Environment& env, const WorkshopSetup& setup) {
  WorkshopReport report;
  inspect(env, setup, report);
  return report;
}

WorkshopReport apply_workshop_setup(Plugin& patch, const fo4::env::Environment& env, const WorkshopSetup& setup) {
  WorkshopReport report;
  const auto found = inspect(env, setup, report);
  if (found.workbench == nullptr) return report;

  auto next = patch;
  assign_record_form_keys(next);
  const auto ensured = ensure_reference_override(next, env, setup.workbench);
  if (ensured.unavailable()) {
    throw PlacedReferenceError("the workbench cannot be overridden: " + ensured.message);
  }
  drop_issues_fixed_in_patch(next, env, setup, report);
  for (auto& issue : report.issues) {
    if (!issue.fixable) continue;
    if (issue.code == "location_missing") {
      set_placed_reference_persist_location(next, setup.workbench, setup.location);
      report.location = setup.location;
      issue.fixed = true;
    } else if (issue.code == "primitive_missing") {
      FormKey primitive;
      if (setup.primitive) {
        primitive = *setup.primitive;
      } else {
        const auto cell = env.cell_of(*found.workbench);
        if (!cell || !found.data.position) throw PlacedReferenceError("the workbench has no cell or position");
        AuthoredSpec spec;
        spec.kind = AuthoredKind::primitive;
        spec.cell = *cell;
        spec.base = *setup.primitive_base;
        spec.transform = PositionRotation{(*found.data.position)[0], (*found.data.position)[1], (*found.data.position)[2], 0.0f, 0.0f, 0.0f};
        spec.size = setup.primitive_size;
        spec.primitive_type = 1;
        primitive = create_authored_reference(next, env, spec);
      }
      const auto* record = find_record(next, setup.workbench);
      if (record == nullptr) throw PlacedReferenceError("the workbench override is missing from the patch");
      auto links = current_links(next, *record);
      links.push_back(LinkedReferenceEdit{setup.primitive_keyword, primitive});
      set_placed_reference_linked_references(next, setup.workbench, links);
      report.linked_primitive = primitive;
      issue.fixed = true;
    }
  }
  next.original_range.clear();
  patch = std::move(next);
  return report;
}

}  // namespace fo4::forms
