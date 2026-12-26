#include "fo4/c_api_hkx.h"

#include "c_api_hkx_request.hpp"
#include "fo4/c_api_hkx_behavior.h"

#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/subgraph.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace hkx = fo4::hkx;

constexpr std::uintmax_t k_max_file_bytes = 64u * 1024u * 1024u;

template <typename Body>
radicle_status guard_sources(const char* what, Body body) {
  return guard_io_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const hkx::AnimationSourceError& error) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    }
  });
}

std::string text_or_empty(const char* text) { return text ? text : ""; }

std::string hex_form_id(std::uint32_t value) {
  char text[11];
  std::snprintf(text, sizeof text, "0x%08X", static_cast<unsigned>(value));
  return text;
}

void add_manifest(Json& reply, std::uint64_t id, const fo4::archive::AssetResolver& assets, const std::string& where) {
  const std::string inner = hkx::subgraph_manifest_path(id);
  const auto manifest = hkx::read_subgraph_manifest(assets, id);
  if (!manifest) {
    reply["notes"].push_back("no " + inner + " under " + where + " as a loose file or inside its .ba2 archives");
    return;
  }
  const auto parsed = hkx::parse_animation_file_data(manifest->text);
  if (!parsed) {
    reply["notes"].push_back("the manifest " + inner + " does not read as an AnimationFileData file");
    return;
  }
  std::size_t present = 0;
  std::vector<std::string> unresolved;
  for (const auto& animation : parsed->animation_paths) {
    if (hkx::animation_exists(assets, animation)) {
      ++present;
    } else {
      unresolved.push_back(animation);
    }
  }
  reply["manifest"] = {{"id", std::to_string(parsed->id)},
                       {"source", manifest->source},
                       {"path", inner},
                       {"behavior_paths", parsed->behavior_paths},
                       {"animation_paths", parsed->animation_paths},
                       {"present", present},
                       {"unresolved", std::move(unresolved)}};
}

Json project_check_json(const hkx::HkxProjectChain& chain, const hkx::HkxProjectCheck& check) {
  std::size_t errors = 0;
  std::size_t warnings = 0;
  auto findings = Json::array();
  for (const auto& finding : check.findings) {
    (finding.level == "error" ? errors : warnings) += 1;
    findings.push_back({{"file", finding.file}, {"level", finding.level}, {"code", finding.code},
                        {"message", finding.message}});
  }
  const auto report_finding = [&check](std::size_t at) {
    const auto& finding = check.findings[at];
    return Json{{"severity", finding.level}, {"code", finding.code}, {"message", finding.message}};
  };
  std::size_t report_errors = 0;
  std::size_t report_warnings = 0;
  auto files = Json::array();
  for (const auto& file : check.per_file) {
    report_errors += file.errors;
    report_warnings += file.warnings;
    auto losses = Json::array();
    for (const auto& loss : file.round_trip) {
      losses.push_back({{"kind", loss.kind}, {"object_id", nullptr}, {"member", nullptr}, {"message", loss.message},
                        {"blocks_save", true}});
    }
    auto file_findings = Json::array();
    if (file.error.empty()) {
      for (std::size_t at = file.first_finding; at < file.first_finding + file.finding_count; ++at) {
        file_findings.push_back(report_finding(at));
      }
    }
    files.push_back({{"path", file.path},
                     {"name", file.name},
                     {"unreadable", file.error.empty() ? Json(nullptr) : Json(file.error)},
                     {"errors", file.errors},
                     {"warnings", file.warnings},
                     {"round_trip_losses", std::move(losses)},
                     {"findings", std::move(file_findings)}});
  }
  auto project_findings = Json::array();
  for (std::size_t at = 0; at < hkx::project_finding_count(check); ++at) {
    auto entry = report_finding(at);
    entry["file"] = check.findings[at].file;
    project_findings.push_back(std::move(entry));
  }
  const std::size_t unreadable = hkx::unreadable_files(check);
  const std::size_t losses = hkx::round_trip_losses(check);
  const std::size_t lossy_files = hkx::files_with_round_trip_losses(check);
  const bool probe_incomplete = std::any_of(check.findings.begin(), check.findings.end(), [](const auto& finding) {
    return finding.code == "chain.weapon_probe_failed";
  });
  const std::string summary = hkx::describe_project_check(check);
  Json report{{"project", chain.root},
              {"summary", summary},
              {"truncated", check.truncated},
              {"totals", {{"files", check.per_file.size()},
                          {"readable", check.per_file.size() - unreadable},
                          {"unreadable", unreadable},
                          {"errors", report_errors},
                          {"warnings", report_warnings},
                          {"round_trip_losses", losses},
                          {"files_with_round_trip_losses", lossy_files}}},
              {"files", std::move(files)},
              {"project_findings", std::move(project_findings)}};
  return {{"root", chain.root},
          {"chain_problems", chain.problems},
          {"chain_warnings", chain.warnings},
          {"files", check.files},
          {"read", check.read},
          {"truncated", check.truncated},
          {"complete", !check.truncated && !probe_incomplete},
          {"errors", errors},
          {"warnings", warnings},
          {"findings", std::move(findings)},
          {"unreadable", unreadable},
          {"round_trip_losses", losses},
          {"files_with_round_trip_losses", lossy_files},
          {"summary", summary},
          {"report", std::move(report)},
          {"ok", chain.problems.empty() && errors == 0 && losses == 0 && !check.truncated && !probe_incomplete}};
}

bool is_hkx(const fs::path& path) {
  std::string extension = fo4::io::utf8(path.extension());
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return extension == ".hkx";
}

hkx::HkxProjectFile index_entry(const fs::directory_entry& entry) {
  const std::string name = fo4::io::utf8(entry.path());
  hkx::HkxProjectFile failed;
  failed.name = name;
  std::error_code ec;
  if (entry.file_size(ec) > k_max_file_bytes || ec) {
    failed.error = ec ? ec.message() : "the file is larger than 64 MiB";
    return failed;
  }
  try {
    return hkx::index_project_file(name, fo4::io::read_binary_file(entry.path()));
  } catch (const std::exception& error) {
    failed.error = error.what();
    return failed;
  }
}

// Invariant: a link or junction is never followed, so the scan stays below the root the caller validated.
hkx::HkxProjectIndex index_folder(const fs::path& root, std::size_t limit) {
  hkx::HkxProjectIndex index;
  std::error_code ec;
  fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
  for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    std::error_code entry_error;
    const auto type = it->symlink_status(entry_error).type();
    if (type == fs::file_type::directory) continue;
    if (type != fs::file_type::regular) {
      it.disable_recursion_pending();
      continue;
    }
    if (!is_hkx(it->path())) continue;
    if (index.file_count >= limit) {
      index.diagnostics.push_back("scan stopped after " + std::to_string(limit) + " files");
      break;
    }
    ++index.file_count;
    auto file = index_entry(*it);
    if (file.read_ok) {
      index.files.push_back(std::move(file));
      ++index.read_count;
    } else {
      index.unreadable.push_back(std::move(file));
    }
  }
  if (ec) index.diagnostics.push_back("scan stopped: " + ec.message());
  return index;
}

Json project_index_json(const hkx::HkxProjectIndex& index, std::string_view query) {
  auto files = Json::array();
  for (const auto& file : index.files) {
    files.push_back({{"name", file.name},
                     {"object_count", file.object_count},
                     {"behavior_objects", file.behavior_objects},
                     {"animation_objects", file.animation_objects},
                     {"skeleton_objects", file.skeleton_objects},
                     {"behavior_hash", std::to_string(file.behavior_hash)},
                     {"classes", file.classes}});
  }
  auto unreadable = Json::array();
  for (const auto& file : index.unreadable) unreadable.push_back({{"name", file.name}, {"error", file.error}});
  auto duplicates = Json::array();
  for (const auto& group : hkx::duplicate_behavior_groups(index)) {
    auto names = Json::array();
    for (const std::size_t at : group) names.push_back(index.files[at].name);
    duplicates.push_back(std::move(names));
  }
  auto matches = Json::array();
  for (const std::size_t at : hkx::search_project_index(index, query)) matches.push_back(index.files[at].name);
  return {{"query", std::string(query)},
          {"file_count", index.file_count},
          {"read_count", index.read_count},
          {"matches", std::move(matches)},
          {"files", std::move(files)},
          {"unreadable", std::move(unreadable)},
          {"duplicates", std::move(duplicates)},
          {"diagnostics", index.diagnostics}};
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_race_subgraph(const char* plugin_path, uint32_t form_id, const char* data_dir,
                                         uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!plugin_path || !*plugin_path || form_id == 0 || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin_path, a nonzero form_id and every output are required");
  }
  return guard_sources("unknown exception while reading a race subgraph", [&]() -> radicle_status {
    const auto plugin = fo4::read_plugin_file(fo4::io::from_utf8(plugin_path));
    const fo4::Record* race = fo4::find_record(plugin, fo4::RawFormId{form_id});
    if (!race) {
      const auto message = "no record " + hex_form_id(form_id) + " in " + plugin_path;
      return fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
    }
    if (race->header.signature.view() != "RACE") {
      const auto message = hex_form_id(form_id) + " is a " + race->header.signature.to_string() +
                           " record; an animation set is read from RACE";
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    }
    const auto set = hkx::race_animation_set(*race);
    Json reply{{"plugin", plugin_path},
               {"race", hex_form_id(form_id)},
               {"behavior_graphs", set.behavior_graphs},
               {"path_prefixes", set.path_prefixes},
               {"subgraph_ids", Json::array()},
               {"manifest", nullptr},
               {"notes", Json::array()}};
    std::vector<std::uint64_t> loaded;
    for (const auto& found : set.subgraphs) {
      if (!found.ignored.empty()) continue;
      loaded.push_back(found.id);
      reply["subgraph_ids"].push_back(std::to_string(found.id));
    }
    if (set.behavior_graphs.empty()) {
      reply["notes"].push_back("the record names no behaviour graph (SGNM)");
    } else if (loaded.empty()) {
      reply["notes"].push_back("the record has no SRAF block the game loads that names a behaviour graph, so no "
                               "subgraph id is computed");
    }
    const std::string data = text_or_empty(data_dir);
    if (data.empty()) {
      reply["notes"].push_back("no data folder was given, so no AnimationFileData manifest was read");
      return copy_json(reply, out_json, out_size);
    }
    std::error_code ec;
    if (!fs::is_directory(fo4::io::from_utf8(data), ec)) {
      const auto message = "data folder not found: " + data;
      return fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
    }
    if (!loaded.empty()) {
      hkx::AnimationSourceRequest request;
      request.data_dir = fo4::io::from_utf8(data);
      const auto sources = hkx::open_animation_sources(request);
      for (const auto& note : sources.notes) reply["notes"].push_back(note);
      add_manifest(reply, loaded.front(), sources.resolver, data);
    }
    return copy_json(reply, out_json, out_size);
  });
}

radicle_status radicle_hkx_project_check(const char* project_hkx, const char* data_dir, const char* mo2_instance,
                                         const char* profile, size_t file_limit, const char* format,
                                         uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!project_hkx || !*project_hkx || file_limit == 0 || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "project_hkx, a file_limit above 0 and every output are required");
  }
  return guard_sources("unknown exception while checking an HKX project", [&]() -> radicle_status {
    const std::string report_format = text_or_empty(format);
    if (!report_format.empty() && report_format != "csv" && report_format != "html") {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "format must be csv or html, or empty for none");
    }
    hkx::AnimationSourceRequest request;
    request.data_dir = fo4::io::from_utf8(text_or_empty(data_dir));
    request.mo2_instance = fo4::io::from_utf8(text_or_empty(mo2_instance));
    request.profile = text_or_empty(profile);
    if (request.mo2_instance.empty() && !request.profile.empty()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "mo2_profile needs mo2_instance_dir");
    }
    const auto sources = hkx::open_animation_sources(request);
    const auto chain = hkx::resolve_project_chain(sources.resolver, project_hkx);
    const auto check = hkx::check_project_behaviors(sources.resolver, chain, file_limit);
    Json reply = project_check_json(chain, check);
    reply["notes"] = sources.notes;
    if (!report_format.empty()) {
      reply["format"] = report_format;
      reply["rendered"] = hkx::render_project_report(
          chain, check, report_format == "csv" ? hkx::HkxReportFormat::Csv : hkx::HkxReportFormat::Html);
    }
    return copy_json(reply, out_json, out_size);
  });
}

radicle_status radicle_hkx_project_index(const char* root, const char* query, size_t limit, uint8_t** out_json,
                                         size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!root || !*root || limit == 0 || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "root, a limit above 0 and every output are required");
  }
  return guard_io_exceptions("unknown exception while indexing an HKX project", [&]() -> radicle_status {
    const auto folder = fo4::io::from_utf8(root);
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
      const auto message = "project root is not a directory: " + std::string(root);
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    }
    Json reply = project_index_json(index_folder(folder, limit), text_or_empty(query));
    reply["root"] = root;
    return copy_json(reply, out_json, out_size);
  });
}

}  // extern "C"

radicle_status radicle_hkx_subgraph_manifest(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while reading a subgraph manifest", request_json, out_json, out_size,
                   [](const Json& request) {
    const auto id_text = hkx_text(request, "id");
    const auto behavior = hkx_text(request, "behavior_path");
    if (id_text.empty() == behavior.empty()) {
      hkx_refuse("give either id or behavior_path, not both and not neither");
    }
    std::vector<std::string> prefixes;
    for (const auto& prefix : request.value("path_prefixes", Json::array())) {
      if (prefix.is_string()) prefixes.push_back(prefix.get<std::string>());
    }
    std::uint64_t id = 0;
    if (!id_text.empty()) {
      const auto* end = id_text.data() + id_text.size();
      const auto [stop, error] = std::from_chars(id_text.data(), end, id);
      if (error != std::errc{} || stop != end) hkx_refuse("id must be a decimal unsigned 64-bit number");
    } else {
      if (prefixes.empty()) hkx_refuse("behavior_path needs at least one path prefix");
      id = hkx::subgraph_id(behavior, prefixes);
    }

    Json reply{{"id", std::to_string(id)},
               {"id_source", id_text.empty() ? "computed" : "given"},
               {"behavior_path", behavior},
               {"path_prefixes", prefixes},
               {"manifest", nullptr},
               {"notes", Json::array()}};
    const auto wanted = hkx_sources(request);
    if (wanted.data_dir.empty() && wanted.mo2_instance.empty()) {
      reply["notes"].push_back("no data folder was given, so no AnimationFileData manifest was read");
      return reply;
    }
    const auto sources = hkx::open_animation_sources(wanted);
    for (const auto& note : sources.notes) reply["notes"].push_back(note);
    add_manifest(reply, id, sources.resolver,
                 wanted.mo2_instance.empty() ? fo4::io::utf8(wanted.data_dir)
                                             : "the MO2 instance " + fo4::io::utf8(wanted.mo2_instance));
    return reply;
  });
}
