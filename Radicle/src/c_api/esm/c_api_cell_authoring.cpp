#include "c_api_forms_internal.hpp"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_authoring.hpp"
#include "fo4/forms/placed_reference_batch.hpp"

#include <nlohmann/json.hpp>

#include <new>

#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

namespace {

using namespace radicle_c_forms_detail;
using nlohmann::json;

fo4::FormKey key_of(const json& value, const char* name) {
  if (!value.is_string()) throw std::invalid_argument(std::string(name) + " must be a FormKey");
  return fo4::FormKey::parse(value.get<std::string>());
}

std::optional<fo4::FormKey> optional_key(const json& object, const char* name) {
  const auto found = object.find(name);
  if (found == object.end() || found->is_null()) return std::nullopt;
  return key_of(*found, name);
}

std::optional<float> number_of(const json& object, const char* name) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(name);
  if (found == object.end() || !found->is_number()) return std::nullopt;
  const auto value = found->get<float>();
  return std::isfinite(value) ? std::optional<float>{value} : std::nullopt;
}

std::optional<std::array<float, 3>> triple(const json& object, const char* name) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(name);
  if (found == object.end()) return std::nullopt;
  const auto x = number_of(*found, "x");
  const auto y = number_of(*found, "y");
  const auto z = number_of(*found, "z");
  if (!x || !y || !z) return std::nullopt;
  return std::array<float, 3>{*x, *y, *z};
}

std::string signature_of(const fo4::env::Environment& env, const fo4::FormKey& key) {
  const auto* winner = env.winner(key);
  if (winner == nullptr || winner->record == nullptr) return {};
  return winner->record->header.signature.to_string();
}

std::optional<fo4::FormKey> by_editor_id(const fo4::env::Environment& env, const char* editor_id, const char* signature) {
  const auto* found = env.find_by_editor_id(editor_id, fo4::Signature::from_string(signature));
  if (found == nullptr || found->record == nullptr) return std::nullopt;
  return found->record->form_key;
}

json parse_request(const char* text) {
  auto request = json::parse(text);
  if (!request.is_object()) throw std::invalid_argument("the request must be an object");
  return request;
}

template <class Fn>
radicle_status json_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::forms::CellError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::forms::PlacedReferenceError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

struct ParsedCollection {
  fo4::forms::CollectionKind kind{fo4::forms::CollectionKind::static_collection};
  std::vector<fo4::FormKey> references;
  std::optional<std::array<float, 3>> pivot;
  fo4::forms::CollectionOptions options;
};

ParsedCollection parse_collection(const fo4::env::Environment& env, const json& request, bool for_create) {
  const auto kind = request.find("kind");
  const auto references = request.find("references");
  if (kind == request.end() || !kind->is_string() || references == request.end() || !references->is_array()) {
    throw std::invalid_argument("the request needs kind and a references array");
  }
  ParsedCollection parsed;
  if (*kind == "scol") {
    parsed.kind = fo4::forms::CollectionKind::static_collection;
  } else if (*kind == "pkin") {
    parsed.kind = fo4::forms::CollectionKind::pack_in;
  } else {
    throw std::invalid_argument("kind must be scol or pkin");
  }
  for (const auto& item : *references) parsed.references.push_back(key_of(item, "references item"));
  if (const auto cell = optional_key(request, "cell")) {
    const auto base = optional_key(request, "matchBase");
    if (!base) throw std::invalid_argument("gathering a cell's references needs matchBase");
    fo4::forms::BatchSelection selection;
    selection.scope = fo4::forms::BatchScope::cell;
    selection.cell = *cell;
    selection.match_base = base;
    for (const auto& key : fo4::forms::collect_batch_targets(env, selection).references) parsed.references.push_back(key);
  }
  if (const auto pivot = request.find("pivot"); pivot != request.end() && !pivot->is_null()) {
    parsed.pivot = triple(request, "pivot");
    if (!parsed.pivot) throw std::invalid_argument("pivot needs finite numeric x, y and z");
  }
  if (for_create) {
    parsed.options.editor_id = request.value("editorId", std::string());
    if (parsed.options.editor_id.empty()) throw std::invalid_argument("the collection needs an editorId");
    parsed.options.replace_members = request.value("replaceMembers", false);
  }
  return parsed;
}

struct MarkerKind {
  const char* name;
  fo4::forms::AuthoredKind kind;
  const char* marker_id;
};

constexpr std::array<MarkerKind, 5> k_kinds{{
    {"room", fo4::forms::AuthoredKind::room, "RoomMarker"},
    {"portal", fo4::forms::AuthoredKind::portal, "PortalMarker"},
    {"occlusionPlane", fo4::forms::AuthoredKind::occlusion_plane, "PlaneMarker"},
    {"multibound", fo4::forms::AuthoredKind::multibound, "MultiBoundMarker"},
    {"primitive", fo4::forms::AuthoredKind::primitive, nullptr},
}};

const MarkerKind& marker_kind(const json& request) {
  const auto kind_name = request.find("kind");
  if (kind_name == request.end() || !kind_name->is_string()) throw std::invalid_argument("the request needs a kind");
  for (const auto& candidate : k_kinds) {
    if (*kind_name == candidate.name) return candidate;
  }
  throw std::invalid_argument("unknown kind " + kind_name->get<std::string>());
}

fo4::forms::PositionRotation transform_of(const json& request) {
  const auto transform = request.value("transform", json());
  const auto x = number_of(transform, "x");
  const auto y = number_of(transform, "y");
  const auto z = number_of(transform, "z");
  if (!x || !y || !z) throw std::invalid_argument("transform needs numeric x, y and z");
  return {*x, *y, *z, number_of(transform, "rx").value_or(0.0f), number_of(transform, "ry").value_or(0.0f),
          number_of(transform, "rz").value_or(0.0f)};
}

void read_shape(const json& request, fo4::forms::AuthoredSpec& spec) {
  if (const auto size = triple(request, "size")) spec.size = *size;
  if (const auto color = request.find("color"); color != request.end() && color->is_array() && color->size() == 4) {
    for (std::size_t i = 0; i < 4; ++i) {
      if (!(*color)[i].is_number()) throw std::invalid_argument("color must be four numbers");
      spec.color[i] = (*color)[i].get<float>();
    }
  }
  spec.primitive_type = static_cast<std::uint32_t>(request.value("primitiveType", 1));
  spec.width = number_of(request, "width").value_or(0.0f);
  spec.height = number_of(request, "height").value_or(0.0f);
  spec.editor_id = request.value("editorId", std::string());
}

fo4::FormKey base_of(const fo4::env::Environment& env, const json& request, const MarkerKind& kind) {
  if (const auto chosen = optional_key(request, "base")) return *chosen;
  const char* wanted = kind.marker_id != nullptr ? kind.marker_id : "DefaultEmptyTrigger";
  auto base = by_editor_id(env, wanted, kind.marker_id != nullptr ? "STAT" : "ACTI");
  if (!base && kind.marker_id != nullptr) base = by_editor_id(env, wanted, "MSTT");
  if (!base) throw std::invalid_argument(std::string("no base was chosen and ") + wanted + " is not in the load order");
  return *base;
}

fo4::forms::AuthoredSpec parse_authored(const fo4::env::Environment& env, const fo4::Plugin& patch, const json& request) {
  const auto& kind = marker_kind(request);
  fo4::forms::AuthoredSpec spec;
  spec.kind = kind.kind;
  spec.cell = key_of(request.value("cell", json()), "cell");
  const auto* local_cell = fo4::find_record(patch, spec.cell);
  const bool is_cell = local_cell != nullptr ? local_cell->header.signature == fo4::Signature::from_string("CELL")
                                             : signature_of(env, spec.cell) == "CELL";
  if (!is_cell) throw std::invalid_argument("no CELL with that key");

  spec.transform = transform_of(request);
  read_shape(request, spec);
  spec.base = base_of(env, request, kind);
  if (spec.kind == fo4::forms::AuthoredKind::primitive && signature_of(env, spec.base) != "ACTI") {
    throw std::invalid_argument("a primitive needs an ACTI base");
  }
  if (spec.kind == fo4::forms::AuthoredKind::portal) {
    spec.room_a = key_of(request.value("roomA", json()), "roomA");
    spec.room_b = key_of(request.value("roomB", json()), "roomB");
  }
  return spec;
}

}  // namespace

extern "C" {

radicle_status radicle_env_plan_collection(const radicle_env* env, const char* request_json, char** out_plan_json) {
  clear_error();
  if (out_plan_json != nullptr) *out_plan_json = nullptr;
  if (!all_present(env, request_json, out_plan_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, request_json and out_plan_json are required");
  }
  return json_guarded("unknown exception while planning a collection", [&] {
    const auto parsed = parse_collection(env->value, parse_request(request_json), false);
    if (parsed.references.size() > fo4::forms::k_batch_target_limit) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "too many references for one collection");
    }
    const auto plan = fo4::forms::plan_collection(env->value, parsed.kind, parsed.references, parsed.pivot);
    json members = json::array();
    for (const auto& member : plan.members) {
      members.push_back({{"reference", member.reference.to_string()}, {"base", member.base.to_string()}, {"baseType", member.base_type}});
    }
    const json out{{"cell", plan.members.empty() ? std::string() : plan.cell.to_string()},
                   {"pivot", {{"x", plan.pivot[0]}, {"y", plan.pivot[1]}, {"z", plan.pivot[2]}}},
                   {"members", members},
                   {"refused", plan.refused},
                   {"skipped", plan.skipped}};
    return copy_out_string(out.dump(), out_plan_json);
  });
}

radicle_status radicle_plugin_create_collection(radicle_plugin* patch, const radicle_env* env, const char* request_json,
                                                char** out_result_json) {
  clear_error();
  if (out_result_json != nullptr) *out_result_json = nullptr;
  if (!all_present(patch, env, request_json, out_result_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, request_json and out_result_json are required");
  }
  return json_guarded("unknown exception while creating a collection", [&] {
    const auto parsed = parse_collection(env->value, parse_request(request_json), true);
    if (parsed.references.size() > fo4::forms::k_batch_target_limit) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "too many references for one collection");
    }
    const auto plan = fo4::forms::plan_collection(env->value, parsed.kind, parsed.references, parsed.pivot);
    if (!plan.refused.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, plan.refused.front().c_str());
    if (plan.members.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "no usable placed reference was chosen");
    for (const auto& member : plan.members) {
      if (fo4::find_record(patch->value, member.reference) != nullptr) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                    ("the reference " + member.reference.to_string() + " has patch edits; a collection is planned from the load order only").c_str());
      }
    }
    auto work = patch->value;
    const auto result = fo4::forms::apply_collection(work, env->value, plan, parsed.options);
    auto skipped = plan.skipped;
    skipped.insert(skipped.end(), result.skipped.begin(), result.skipped.end());
    const json out{{"record", result.record.to_string()},
                   {"cell", result.pack_in_cell ? result.pack_in_cell->to_string() : std::string()},
                   {"replacement", result.replacement ? result.replacement->to_string() : std::string()},
                   {"members", result.members},
                   {"skipped", skipped}};
    const auto status = copy_out_string(out.dump(), out_result_json);
    if (status == RADICLE_STATUS_OK) patch->value = std::move(work);
    return status;
  });
}

radicle_status radicle_plugin_create_authored_reference(radicle_plugin* patch, const radicle_env* env,
                                                        const char* request_json, char** out_result_json) {
  clear_error();
  if (out_result_json != nullptr) *out_result_json = nullptr;
  if (!all_present(patch, env, request_json, out_result_json)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, request_json and out_result_json are required");
  }
  return json_guarded("unknown exception while creating an authored reference", [&] {
    auto request = parse_request(request_json);
    const bool box = request.value("kind", std::string()) == "occlusionBox";
    if (box) request["kind"] = "occlusionPlane";
    const auto spec = parse_authored(env->value, patch->value, request);
    auto work = patch->value;
    json out;
    if (box) {
      const auto keys = fo4::forms::create_occlusion_box(work, env->value, {spec.cell, spec.base, spec.transform, spec.size});
      json references = json::array();
      for (const auto& key : keys) references.push_back(key.to_string());
      out = {{"reference", keys.front().to_string()}, {"base", spec.base.to_string()}, {"references", references}};
    } else {
      const auto key = fo4::forms::create_authored_reference(work, env->value, spec);
      out = {{"reference", key.to_string()}, {"base", spec.base.to_string()}};
    }
    const auto status = copy_out_string(out.dump(), out_result_json);
    if (status == RADICLE_STATUS_OK) patch->value = std::move(work);
    return status;
  });
}

radicle_status radicle_plugin_assign_multibound(radicle_plugin* patch, const radicle_env* env, int32_t has_multibound,
                                                radicle_form_key multibound, const radicle_form_key* references,
                                                size_t count, size_t* out_changed, char** out_skipped_json) try {
  clear_error();
  if (out_changed != nullptr) *out_changed = 0;
  if (out_skipped_json != nullptr) *out_skipped_json = nullptr;
  if (!all_present(patch, env, out_changed, out_skipped_json) || references == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch, env, references, out_changed and out_skipped_json are required");
  }
  if (count == 0 || count > fo4::forms::k_batch_target_limit) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "choose between 1 and 2000 references");
  }
  std::optional<fo4::FormKey> link;
  if (has_multibound != 0) {
    link = to_form_key(multibound);
    if (!link) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid multibound key is required");
  }
  std::vector<fo4::FormKey> keys;
  keys.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    const auto key = to_form_key(references[i]);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid reference key is required");
    keys.push_back(*key);
  }
  return json_guarded("unknown exception while assigning a multibound", [&] {
    auto work = patch->value;
    const auto result = fo4::forms::assign_multibound(work, env->value, link, keys);
    const auto status = copy_out_string(json(result.skipped).dump(), out_skipped_json);
    if (status != RADICLE_STATUS_OK) return status;
    if (result.changed > 0) patch->value = std::move(work);
    *out_changed = result.changed;
    return RADICLE_STATUS_OK;
  });
} catch (const std::bad_alloc&) {
  return fail(RADICLE_STATUS_OUT_OF_MEMORY, "out of memory");
}

}  // extern "C"
