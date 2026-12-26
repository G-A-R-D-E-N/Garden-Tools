#include "fo4/c_api_hkx_inspect.h"

#include "../core/c_api_json_reply.hpp"

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using namespace radicle_c_detail;
using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace hkx = fo4::hkx;

constexpr std::size_t k_row_default = 200;
constexpr std::size_t k_row_max = 5000;
constexpr std::size_t k_site_limit = 100;
constexpr std::size_t k_scan_files = 5000;
constexpr std::size_t k_scan_entries = 200000;
constexpr std::uintmax_t k_max_file_bytes = 64u * 1024u * 1024u;

constexpr const char* k_inspect_note =
    "objects are addressed by packfile index; a field shows its decoded value where the layout table states a type and width, "
    "every field keeps its raw hex capped at 16 bytes, and a field that is not decoded says why in reason (members whose width "
    "the tables do not state such as ulong, variant and matrix4, members the game never stores, classes with no layout); "
    "structs, vectors, matrices and arrays of them are decoded, enum values carry their name, and a half is shown as its raw 16 "
    "bits";
constexpr const char* k_tree_note =
    "objects are addressed by packfile index; summary shows the decoded string members of classes with a generated layout, and a "
    "class with no layout shows its class and offset only";
constexpr const char* k_usage_note =
    "event sites are limited to clip triggers, state machine events, transitions and the object event slots the class table "
    "types as events (object_member); a class or slot the table does not type is not decoded. Use hkx_behavior_validate for "
    "dangling reference errors.";

std::size_t bounded(std::size_t limit, std::size_t fallback, std::size_t ceiling) {
  return limit == 0 ? fallback : std::min(limit, ceiling);
}

std::string status_text(hkx::HkxStatus status) { return std::string(hkx::status_name(status)); }

std::string hex_signature(std::uint32_t signature) {
  char text[11];
  std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(signature));
  return text;
}

std::span<const std::byte> byte_view(const uint8_t* bytes, std::size_t size) {
  return {reinterpret_cast<const std::byte*>(bytes), size};
}

radicle_status refuse(std::string_view step, hkx::HkxStatus status, std::span<const std::byte> bytes = {}) {
  const std::string message = hkx::format_status_error(step, status, bytes);
  return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
}

template <typename Body>
radicle_status with_packfile(const uint8_t* bytes, std::size_t size, uint8_t** out_json, std::size_t* out_size, Body body) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!bytes || !out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and every output are required");
  return guard_exceptions("unknown exception while inspecting a packfile", [&]() -> radicle_status {
    hkx::HkxPackfile packfile;
    const auto view = byte_view(bytes, size);
    if (const auto status = hkx::read_packfile(view, packfile); status != hkx::HkxStatus::Ok) {
      return refuse("packfile read", status, view);
    }
    return body(packfile);
  });
}

template <typename Rows, typename Emit>
Json capped_rows(const Rows& rows, std::size_t limit, Emit emit) {
  auto out = Json::array();
  for (std::size_t at = 0; at < rows.size() && at < limit; ++at) out.push_back(emit(rows[at]));
  return out;
}

Json link_json(const hkx::HkxObjectLink& link) {
  return {{"source_object", link.source_object},   {"source_offset", link.source_offset}, {"member", link.member},
          {"target_section", link.target_section}, {"target_offset", link.target_offset}, {"target_object", link.target_object},
          {"target_class", link.target_class},     {"inner", link.inner}};
}

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

// Invariant: a link or junction below the target is never followed, so the scan stays under the path the caller validated.
radicle_status list_hkx(const fs::path& target, std::vector<fs::path>& files, bool& truncated,
                        std::size_t& links) {
  truncated = false;
  links = 0;
  std::error_code ec;
  if (fs::is_regular_file(target, ec)) {
    files.push_back(target);
    return RADICLE_STATUS_OK;
  }
  if (!fs::is_directory(target, ec)) {
    const std::string message = "HKX file or folder not found: " + fo4::io::utf8(target);
    return fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
  }
  fs::recursive_directory_iterator it(target, fs::directory_options::skip_permission_denied, ec);
  for (std::size_t seen = 0; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (++seen > k_scan_entries) {
      truncated = true;
      break;
    }
    std::error_code entry_error;
    const auto type = it->symlink_status(entry_error).type();
    if (type == fs::file_type::directory) continue;
    if (type != fs::file_type::regular) {
      // Links are not followed; .hkx ones are reported as skipped.
      if (type == fs::file_type::symlink && lowered(fo4::io::utf8(it->path().extension())) == ".hkx") ++links;
      it.disable_recursion_pending();
      continue;
    }
    if (lowered(fo4::io::utf8(it->path().extension())) != ".hkx") continue;
    if (files.size() >= k_scan_files) {
      truncated = true;
      break;
    }
    files.push_back(it->path());
  }
  if (ec) truncated = true;
  std::sort(files.begin(), files.end());
  return RADICLE_STATUS_OK;
}

// Invariant: empty when the packfile was read, else why it was not.
std::string load_packfile(const fs::path& file, hkx::HkxPackfile& packfile) {
  std::error_code ec;
  const auto size = fs::file_size(file, ec);
  if (ec) return ec.message();
  if (size > k_max_file_bytes) return "the file is larger than 64 MiB";
  try {
    const auto status = hkx::read_packfile(fo4::io::read_binary_file(file), packfile);
    if (status != hkx::HkxStatus::Ok) return "packfile read failed: " + status_text(status);
  } catch (const std::exception& error) {
    return error.what();
  }
  return {};
}

Json object_tree_json(const hkx::HkxPackfile& packfile, const hkx::HkxObjectTree& tree) {
  std::map<std::size_t, std::string> names;
  std::map<std::size_t, std::string> animations;
  hkx::HkxGraphModel model;
  if (hkx::read_behavior_model(packfile, model) == hkx::HkxStatus::Ok) {
    for (const auto& node : model.nodes) names[node.object] = node.name;
    for (const auto& state : model.states) names[state.object] = state.name;
    for (const auto& clip : model.clips) {
      if (clip.node < model.nodes.size()) animations[model.nodes[clip.node].object] = clip.animation;
    }
  }
  auto nodes = Json::array();
  for (std::size_t at = 0; at < tree.nodes.size(); ++at) {
    const auto& node = tree.nodes[at];
    const auto& object = packfile.objects[node.object];
    nodes.push_back({{"node", at},
                     {"object", node.object},
                     {"parent", node.parent},
                     {"depth", node.depth},
                     {"class_name", std::string(object.class_name)},
                     {"name", names[node.object]},
                     {"animation", animations[node.object]},
                     {"offset", object.offset},
                     {"member", node.member},
                     {"summary", node.summary},
                     {"repeated", node.repeated},
                     {"cut", node.cut}});
  }
  return {{"object_count", tree.object_count}, {"roots", tree.roots},     {"nodes", std::move(nodes)},
          {"unreachable", tree.unreachable},   {"truncated", tree.truncated}, {"partial", true},
          {"note", k_tree_note}};
}

Json diagnostics_json(const hkx::HkxPackfileDiagnostics& report) {
  static constexpr std::array<const char*, 3> k_layout_status{"match", "signature_mismatch", "no_layout"};
  auto sections = Json::array();
  for (const auto& section : report.sections) {
    sections.push_back({{"tag", section.tag},
                        {"size", section.size},
                        {"local_fixups", section.local_fixups},
                        {"global_fixups", section.global_fixups},
                        {"virtual_fixups", section.virtual_fixups}});
  }
  auto classes = Json::array();
  for (const auto& row : report.classes) {
    classes.push_back({{"name", row.name},
                       {"signature", hex_signature(row.signature)},
                       {"count", row.count},
                       {"layout_status", k_layout_status[static_cast<std::size_t>(row.status)]},
                       {"layout_size", row.layout_size},
                       {"shortest_span", row.shortest_span}});
  }
  return {{"readable", true},
          {"file_version", report.file_version},
          {"user_tag", report.user_tag},
          {"pointer_size", report.pointer_size},
          {"object_count", report.object_count},
          {"object_links", report.object_links},
          {"inner_links", report.inner_links},
          {"external_links", report.external_links},
          {"stray_links", report.stray_links},
          {"unreferenced_objects", report.unreferenced_objects},
          {"sections", std::move(sections)},
          {"classes", std::move(classes)},
          {"issues", report.issues}};
}

Json usage_json(const hkx::HkxGraphModel& model, const hkx::HkxSymbolUsage& usage, std::size_t cap) {
  static constexpr std::array<const char*, 6> k_owner_kinds{"", "state_machine", "state", "blender", "blend_child", "clip"};
  auto events = capped_rows(usage.events, cap, [](const hkx::HkxEventUsage& row) {
    auto sites = capped_rows(row.sites, k_site_limit, [](const hkx::HkxEventSiteRow& site) {
      return Json{{"site", hkx::hkx_event_site_name(site.site)},
                  {"node", site.node},
                  {"state", site.state},
                  {"owner", site.owner},
                  {"object", site.object},
                  {"member", site.member}};
    });
    return Json{{"event_id", row.event_id},
                {"name", row.name},
                {"in_range", row.in_range},
                {"no_decoded_site", row.in_range && row.sites.empty()},
                {"site_total", row.sites.size()},
                {"sites", std::move(sites)}};
  });
  auto variables = capped_rows(usage.variables, cap, [](const hkx::HkxVariableUsage& row) {
    auto sites = capped_rows(row.sites, k_site_limit, [](const hkx::HkxVariableSiteRow& site) {
      const auto kind = static_cast<std::size_t>(site.owner_kind);
      return Json{{"owner_kind", kind < k_owner_kinds.size() ? k_owner_kinds[kind] : ""},
                  {"owner_index", site.owner_index},
                  {"member_path", site.member_path}};
    });
    return Json{{"variable_index", row.variable_index},
                {"name", row.name},
                {"in_range", row.in_range},
                {"no_decoded_site", row.in_range && row.sites.empty()},
                {"site_total", row.sites.size()},
                {"sites", std::move(sites)}};
  });
  auto states = capped_rows(usage.states, cap, [](const hkx::HkxStateUsage& row) {
    return Json{{"state", row.state},
                {"name", row.name},
                {"state_id", row.state_id},
                {"state_machine", row.state_machine},
                {"incoming", row.incoming},
                {"outgoing", row.outgoing},
                {"is_start", row.is_start}};
  });
  return {{"graph_name", model.graph_name},
          {"events", std::move(events)},
          {"event_total", usage.events.size()},
          {"variables", std::move(variables)},
          {"variable_total", usage.variables.size()},
          {"states", std::move(states)},
          {"state_total", usage.states.size()},
          {"partial", true},
          {"note", k_usage_note}};
}

Json channel_row(const std::string& file, const hkx::HkxChannelAudit& audit) {
  auto offsets = capped_rows(audit.offsets, k_site_limit, [](const hkx::HkxChannelTrack& track) {
    return Json{{"track", track.track},
                {"bone", track.bone},
                {"bone_name", track.bone_name},
                {"translation_undriven", track.translation_undriven},
                {"rotation_undriven", track.rotation_undriven},
                {"scale_undriven", track.scale_undriven},
                {"rest_translation_length", track.rest_translation_length},
                {"rest_rotation_degrees", track.rest_rotation_degrees},
                {"rest_scale_deviation", track.rest_scale_deviation}};
  });
  return {{"file", file},
          {"tracks", audit.tracks},
          {"no_translation", audit.no_translation},
          {"no_rotation", audit.no_rotation},
          {"no_scale", audit.no_scale},
          {"offset_translation", audit.offset_translation},
          {"offset_rotation", audit.offset_rotation},
          {"offset_scale", audit.offset_scale},
          {"max_translation_offset", audit.max_translation_offset},
          {"max_rotation_degrees", audit.max_rotation_degrees},
          {"offsets", std::move(offsets)},
          {"offset_total", audit.offsets.size()}};
}

// Invariant: empty when the clip was audited, else why it was skipped.
std::string audit_file(const fs::path& file, const hkx::HkxSkeleton& skeleton, hkx::HkxChannelAudit& audit) {
  hkx::HkxPackfile packfile;
  if (auto reason = load_packfile(file, packfile); !reason.empty()) return reason;
  hkx::HkxAnimation animation;
  if (const auto status = hkx::read_animation(packfile, animation); status != hkx::HkxStatus::Ok) {
    std::string reason = "animation read failed: " + status_text(status);
    const auto& refusal = animation.refusal;
    if (status == hkx::HkxStatus::UnsupportedLayout && !refusal.class_name.empty()) {
      reason += " (" + refusal.class_name + (refusal.feature.empty() ? std::string{} : ": " + refusal.feature) + ")";
    }
    return reason;
  }
  if (animation.tracks.empty()) return "the clip has no transform tracks";
  hkx::HkxAnimationBinding binding;
  if (const auto status = hkx::read_binding(packfile, binding); status != hkx::HkxStatus::Ok) {
    return "binding read failed: " + status_text(status);
  }
  if (const auto status = hkx::audit_channels(skeleton, animation, binding, audit); status != hkx::HkxStatus::Ok) {
    return "the clip cannot be posed on this skeleton: " + status_text(status);
  }
  return {};
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_inspect_objects(const uint8_t* bytes, size_t size, const char* class_prefix,
                                           int32_t known_layout_only, size_t limit, uint8_t** out_json, size_t* out_size) {
  return with_packfile(bytes, size, out_json, out_size, [&](const hkx::HkxPackfile& packfile) -> radicle_status {
    hkx::HkxObjectQuery query;
    query.class_prefix = class_prefix ? class_prefix : "";
    query.known_layout_only = known_layout_only != 0;
    query.limit = bounded(limit, 2000, k_row_max);
    query.decode_values = false;
    hkx::HkxObjectReport view;
    if (const auto status = hkx::inspect_objects(packfile, query, view); status != hkx::HkxStatus::Ok) {
      return refuse("object inspection", status);
    }
    auto objects = Json::array();
    for (const auto& object : view.objects) {
      auto fields = Json::array();
      for (const auto& field : object.fields) {
        fields.push_back({{"name", field.name}, {"offset", field.offset}, {"size", field.size}, {"hex", field.hex}});
      }
      auto references = Json::array();
      for (const auto& reference : object.references) {
        references.push_back({{"source", reference.source},
                              {"member", reference.member},
                              {"target_section", reference.target_section},
                              {"target_offset", reference.target_offset},
                              {"target_object", reference.target_object},
                              {"target_class", reference.target_class}});
      }
      objects.push_back({{"index", object.index},
                         {"offset", object.offset},
                         {"signature", object.signature},
                         {"class_name", object.class_name},
                         {"layout_size", object.layout_size},
                         {"size", object.size},
                         {"layout_known", object.layout_known},
                         {"fields", std::move(fields)},
                         {"references", std::move(references)}});
    }
    return copy_json({{"object_count", view.object_count},
                      {"matched", view.matched},
                      {"classes", view.classes},
                      {"objects", std::move(objects)},
                      {"diagnostics", view.diagnostics}},
                     out_json, out_size);
  });
}

radicle_status radicle_hkx_inspect_object(const uint8_t* bytes, size_t size, size_t object, size_t limit,
                                          uint8_t** out_json, size_t* out_size) {
  return with_packfile(bytes, size, out_json, out_size, [&](const hkx::HkxPackfile& packfile) -> radicle_status {
    hkx::HkxObjectLookup lookup;
    const auto status = hkx::lookup_object(packfile, object, lookup);
    if (status == hkx::HkxStatus::MissingObject) {
      const std::string message = "object " + std::to_string(object) + " is not in the file, which has " +
                                  std::to_string(packfile.objects.size()) + " objects";
      return fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
    }
    if (status != hkx::HkxStatus::Ok) return refuse("object read", status);
    const std::size_t shown = bounded(limit, 50, 200);
    const auto& detail = lookup.detail;
    auto fields = capped_rows(detail.fields, shown, [](const hkx::HkxObjectField& field) {
      return Json{{"name", field.name}, {"offset", field.offset}, {"size", field.size},    {"hex", field.hex},
                  {"type", field.type}, {"value", field.value},   {"reason", field.reason}};
    });
    const bool partial = !detail.layout_known ||
                         std::any_of(detail.fields.begin(), detail.fields.end(), [](const hkx::HkxObjectField& field) {
                           return field.value.empty() || !field.reason.empty();
                         });
    const bool truncated = detail.fields.size() > shown || lookup.outgoing.size() > shown || lookup.incoming.size() > shown;
    return copy_json({{"object", detail.index},
                      {"object_count", packfile.objects.size()},
                      {"offset", detail.offset},
                      {"signature", hex_signature(detail.signature)},
                      {"class_name", detail.class_name},
                      {"size", detail.size},
                      {"layout_known", detail.layout_known},
                      {"layout_size", detail.layout_size},
                      {"fields", std::move(fields)},
                      {"field_total", detail.fields.size()},
                      {"outgoing", capped_rows(lookup.outgoing, shown, link_json)},
                      {"outgoing_total", lookup.outgoing.size()},
                      {"incoming", capped_rows(lookup.incoming, shown, link_json)},
                      {"incoming_total", lookup.incoming.size()},
                      {"truncated", truncated},
                      {"partial", partial},
                      {"note", k_inspect_note}},
                     out_json, out_size);
  });
}

radicle_status radicle_hkx_object_tree(const uint8_t* bytes, size_t size, size_t depth, size_t limit, uint8_t** out_json,
                                       size_t* out_size) {
  return with_packfile(bytes, size, out_json, out_size, [&](const hkx::HkxPackfile& packfile) -> radicle_status {
    hkx::HkxTreeQuery query;
    query.max_depth = depth == 0 ? 32 : depth;
    query.max_nodes = bounded(limit, k_row_default, k_row_max);
    hkx::HkxObjectTree tree;
    if (const auto status = hkx::build_object_tree(packfile, query, tree); status != hkx::HkxStatus::Ok) {
      return refuse("object tree", status);
    }
    return copy_json(object_tree_json(packfile, tree), out_json, out_size);
  });
}

radicle_status radicle_hkx_packfile_diagnostics(const uint8_t* bytes, size_t size, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!bytes || !out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and every output are required");
  return guard_exceptions("unknown exception while diagnosing a packfile", [&]() -> radicle_status {
    const auto view = byte_view(bytes, size);
    hkx::HkxPackfile packfile;
    if (const auto status = hkx::read_packfile(view, packfile); status != hkx::HkxStatus::Ok) {
      std::string reason = hkx::describe_packfile_refusal(view);
      if (reason.empty()) reason = "the packfile reader refused the file: " + status_text(status);
      return copy_json({{"readable", false}, {"status", status_text(status)}, {"issues", Json::array({reason})}},
                       out_json, out_size);
    }
    hkx::HkxPackfileDiagnostics report;
    if (const auto status = hkx::diagnose_packfile(packfile, report); status != hkx::HkxStatus::Ok) {
      return refuse("packfile diagnostics", status);
    }
    return copy_json(diagnostics_json(report), out_json, out_size);
  });
}

radicle_status radicle_hkx_repack_check(const uint8_t* bytes, size_t size, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!bytes || !out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and every output are required");
  return guard_exceptions("unknown exception while repacking a packfile", [&]() -> radicle_status {
    // Invariant: the order of fo4::hkx::HkxRepackVerdict.
    static constexpr std::array<const char*, 6> k_verdicts{"equal",          "read_failed",   "refused",
                                                           "rewrite_failed", "reread_failed", "differs"};
    const auto view = byte_view(bytes, size);
    const auto report = hkx::repack_check(view);
    Json reply{{"verdict", k_verdicts[static_cast<std::size_t>(report.verdict)]},
               {"model_equal", report.verdict == hkx::HkxRepackVerdict::Equal},
               {"status", status_text(report.status)},
               {"bytes_identical", report.bytes_identical},
               {"source_size", report.source_size},
               {"rewritten_size", report.rewritten_size},
               {"first_difference", report.difference}};
    if (report.verdict == hkx::HkxRepackVerdict::ReadFailed) reply["reason"] = hkx::describe_packfile_refusal(view);
    return copy_json(reply, out_json, out_size);
  });
}

radicle_status radicle_hkx_summary(const uint8_t* bytes, size_t size, size_t limit, uint8_t** out_json,
                                   size_t* out_size) {
  return with_packfile(bytes, size, out_json, out_size, [&](const hkx::HkxPackfile& packfile) -> radicle_status {
    const auto summary = hkx::read_summary(packfile);
    const auto cap = bounded(limit, k_row_default, k_row_max);
    return copy_json({{"summary", hkx::render_summary(summary, cap)},
                      {"bone_total", summary.bone_names.size()},
                      {"truncated", summary.bone_names.size() > cap}},
                     out_json, out_size);
  });
}

radicle_status radicle_hkx_symbol_usage(const uint8_t* bytes, size_t size, size_t limit, uint8_t** out_json,
                                        size_t* out_size) {
  return with_packfile(bytes, size, out_json, out_size, [&](const hkx::HkxPackfile& packfile) -> radicle_status {
    hkx::HkxGraphModel model;
    if (const auto status = hkx::read_behavior_model(packfile, model); status != hkx::HkxStatus::Ok) {
      return refuse("behavior model read", status);
    }
    hkx::HkxSymbolUsage usage;
    hkx::collect_symbol_usage(model, usage);
    hkx::collect_object_event_sites(packfile, usage);
    return copy_json(usage_json(model, usage, bounded(limit, k_row_default, k_row_max)), out_json, out_size);
  });
}

radicle_status radicle_hkx_search(const char* target, const char* query, size_t limit, uint8_t** out_json,
                                  size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!target || !*target || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "target and every output are required");
  }
  return guard_io_exceptions("unknown exception while searching HKX files", [&]() -> radicle_status {
    std::string_view text = query ? query : "";
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    std::vector<fs::path> files;
    bool truncated = false;
    std::size_t links = 0;
    if (const auto status = list_hkx(fo4::io::from_utf8(target), files, truncated, links); status != RADICLE_STATUS_OK) {
      return status;
    }
    const std::size_t cap = bounded(limit, k_row_default, k_row_max);
    const std::string needle = lowered(text);
    auto hits = Json::array();
    std::size_t skipped = links;
    for (const auto& file : files) {
      if (text.empty()) break;
      if (hits.size() >= cap) {
        truncated = true;
        break;
      }
      const std::string shown = fo4::io::utf8(file);
      const std::string name = fo4::io::utf8(file.filename());
      if (lowered(name).find(needle) != std::string::npos) {
        hits.push_back({{"file", shown}, {"kind", "file"}, {"text", name}, {"object", -1}});
      }
      hkx::HkxPackfile packfile;
      hkx::HkxSearchResult result;
      if (!load_packfile(file, packfile).empty() ||
          hkx::search_symbols(packfile, text, cap - hits.size(), result) != hkx::HkxStatus::Ok) {
        ++skipped;
        continue;
      }
      for (const auto& hit : result.hits) {
        hits.push_back({{"file", shown}, {"kind", hkx::hkx_hit_kind_name(hit.kind)}, {"text", hit.text}, {"object", hit.object}});
      }
      if (result.truncated) truncated = true;
    }
    const std::size_t hit_count = hits.size();
    return copy_json({{"query", std::string(text)},
                      {"file_count", files.size()},
                      {"skipped", skipped},
                      {"hits", std::move(hits)},
                      {"hit_count", hit_count},
                      {"truncated", truncated}},
                     out_json, out_size);
  });
}

radicle_status radicle_hkx_audit_channels(const uint8_t* skeleton_bytes, size_t skeleton_size, const char* animations,
                                          size_t limit, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!skeleton_bytes || !animations || !*animations || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "skeleton_bytes, animations and every output are required");
  }
  return guard_io_exceptions("unknown exception while auditing animation channels", [&]() -> radicle_status {
    const auto view = byte_view(skeleton_bytes, skeleton_size);
    hkx::HkxPackfile skeleton_pack;
    if (const auto status = hkx::read_packfile(view, skeleton_pack); status != hkx::HkxStatus::Ok) {
      return refuse("packfile read", status, view);
    }
    hkx::HkxSkeleton skeleton;
    if (const auto status = hkx::read_skeleton(skeleton_pack, skeleton); status != hkx::HkxStatus::Ok) {
      return refuse("skeleton read", status);
    }
    std::vector<fs::path> files;
    bool truncated = false;
    std::size_t links = 0;
    if (const auto status = list_hkx(fo4::io::from_utf8(animations), files, truncated, links); status != RADICLE_STATUS_OK) {
      return status;
    }
    const std::size_t cap = bounded(limit, k_row_default, k_row_max);
    auto rows = Json::array();
    auto skipped_rows = Json::array();
    std::size_t audited = 0;
    std::size_t with_offsets = 0;
    std::size_t skipped = links;
    for (const auto& file : files) {
      hkx::HkxChannelAudit audit;
      const std::string reason = audit_file(file, skeleton, audit);
      if (!reason.empty()) {
        ++skipped;
        if (skipped_rows.size() < cap) {
          skipped_rows.push_back({{"file", fo4::io::utf8(file)}, {"reason", reason}});
        } else {
          truncated = true;
        }
        continue;
      }
      ++audited;
      if (audit.offset_translation != 0 || audit.offset_rotation != 0 || audit.offset_scale != 0) ++with_offsets;
      if (rows.size() < cap) {
        rows.push_back(channel_row(fo4::io::utf8(file), audit));
      } else {
        truncated = true;
      }
    }
    return copy_json({{"skeleton", skeleton.name},
                      {"bone_count", skeleton.bone_names.size()},
                      {"file_count", files.size()},
                      {"audited", audited},
                      {"with_offsets", with_offsets},
                      {"skipped", skipped},
                      {"files", std::move(rows)},
                      {"skipped_files", std::move(skipped_rows)},
                      {"truncated", truncated}},
                     out_json, out_size);
  });
}

}  // extern "C"
