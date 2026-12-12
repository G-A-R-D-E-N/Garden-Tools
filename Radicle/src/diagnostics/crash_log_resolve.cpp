#include "fo4/diagnostics/crash_log_resolve.hpp"

#include "fo4/archive/asset_scan.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>

namespace fo4::diagnostics {

namespace {

constexpr std::size_t k_heavy_override_count = 5;

constexpr std::array<HeuristicInfo, 9> k_heuristics{{
    {Heuristic::record_plugin_not_loaded, "record_plugin_not_loaded", Severity::high,
     "Record belongs to a plugin that is not in the current load order",
     "The log names this record's plugin, but that plugin is not loaded now. The load order changed since the crash, or the log "
     "came from another setup, so the record cannot be inspected here."},
    {Heuristic::record_missing, "record_missing", Severity::medium,
     "Record does not exist in its plugin",
     "The plugin is loaded but holds no record with this FormID. The plugin may have been updated since the crash, the log "
     "may be from another version of it, or the value in the log is not a FormID."},
    {Heuristic::record_deleted, "record_deleted", Severity::medium,
     "Winning record is marked deleted",
     "The record that wins in the current load order carries the deleted flag. Anything that still references a deleted "
     "record can crash when it is used."},
    {Heuristic::slot_not_in_log, "slot_not_in_log", Severity::low,
     "FormID uses a plugin slot the log does not list",
     "The top byte of this FormID does not match any entry in the log's own plugin list, so its plugin cannot be named. "
     "The value may be a runtime object or a pointer fragment rather than a plugin record."},
    {Heuristic::heavily_overridden, "heavily_overridden", Severity::info,
     "Record is overridden by many plugins",
     "Five or more plugins change this record. A conflict between them is a common cause of odd behaviour, so check the "
     "conflict view for it."},
    {Heuristic::plugin_missing_now, "plugin_missing_now", Severity::high,
     "Plugin was loaded at crash time but is missing now",
     "The log lists this plugin, but it is not in the current load order. Records that depended on it cannot be resolved, "
     "and the crash may not reproduce without it."},
    {Heuristic::load_order_changed, "load_order_changed", Severity::info,
     "Plugin order differs from the log",
     "These plugins are in both lists but sit in a different order relative to the other shared plugins. FormIDs in the "
     "log are matched by plugin name, so the results stay valid, but conflict winners may differ from the crashed session."},
    {Heuristic::asset_unresolved, "asset_unresolved", Severity::medium,
     "Mesh or texture path does not resolve in the data folder or archives",
     "The log mentions this path, but no loose file or archive in the current data roots provides it. A missing or "
     "misnamed asset is a frequent crash cause."},
    {Heuristic::f4se_plugin_in_stack, "f4se_plugin_in_stack", Severity::medium,
     "An F4SE plugin DLL appears in the call stack",
     "The call stack passes through this F4SE plugin. That shows the plugin was running when the game crashed, which is "
     "not proof that it caused the crash."},
}};

constexpr bool table_in_enum_order() {
  for (std::size_t i = 0; i < k_heuristics.size(); ++i) {
    if (static_cast<std::size_t>(k_heuristics[i].id) != i) return false;
  }
  return true;
}
static_assert(table_in_enum_order());

constexpr std::size_t k_full_plugin_slots = 254;
constexpr std::size_t k_light_plugin_slots = 4096;

constexpr std::array<SignatureInfo, 9> k_signatures{{
    {Signature::stack_overflow, "stack_overflow", Severity::medium, "The game ran out of stack space",
     "The exception is a stack overflow. Deep or endless recursion, for example from a script or a record that refers back "
     "to itself, is a likely cause, but the log alone does not prove which one."},
    {Signature::gpu_driver, "gpu_driver", Severity::medium, "A graphics driver module is involved",
     "The crash happened in, or passed through, a GPU driver module. An outdated or unstable driver, an overclock, or a "
     "mesh or texture the driver cannot handle is a likely cause; it is not proof that the driver is at fault."},
    {Signature::audio_xaudio, "audio_xaudio", Severity::medium, "The XAudio2 audio library is involved",
     "The crash involves XAudio2. A damaged or unsupported sound file, or a problem with the audio device or runtime, is a "
     "likely cause, not a certain one."},
    {Signature::d3d11_dxgi, "d3d11_dxgi", Severity::medium, "Direct3D 11 or DXGI is involved",
     "The crash involves d3d11.dll or dxgi.dll. Graphics overlays, ENB or ReShade style wrappers placed in the game folder, "
     "and driver problems are likely causes; the log does not prove which one."},
    {Signature::archive_read, "archive_read", Severity::medium, "Archive (BA2) reading is in the call stack",
     "The call stack is reading game archives. A damaged, badly packed or wrong-version BA2 is a likely cause, but other "
     "code can also crash while an archive is being read."},
    {Signature::texture_streaming, "texture_streaming", Severity::medium, "Texture loading is in the call stack",
     "The call stack is loading or streaming textures. A damaged or unsupported DDS file, or running out of video memory, "
     "is a likely cause, not proof."},
    {Signature::precombines, "precombines", Severity::medium, "Precombined meshes are in the call stack",
     "The call stack touches precombined meshes. Precombines or previs data that no longer match the plugins and meshes "
     "they were built from are a likely cause; regenerating them is the usual check, not a guaranteed fix."},
    {Signature::plugin_limit, "plugin_limit", Severity::high, "More plugins than the game has slots for",
     "The log lists more than 254 full plugins or more than 4096 light plugins. Going over the slot limit is a likely cause "
     "of crashes and broken references; merge plugins or flag eligible ones as light."},
    {Signature::version_mismatch, "version_mismatch", Severity::high, "F4SE runtime does not match the game version",
     "The F4SE runtime DLL named in the log is built for another game version than the one the log reports. A script "
     "extender or plugin built for another game version is a likely cause of crashes at startup or load."},
}};

constexpr bool signatures_in_enum_order() {
  for (std::size_t i = 0; i < k_signatures.size(); ++i) {
    if (static_cast<std::size_t>(k_signatures[i].id) != i) return false;
  }
  return true;
}
static_assert(signatures_in_enum_order());

constexpr std::array<std::string_view, 14> k_system_modules{
    "ntdll.dll", "kernel32.dll", "kernelbase.dll", "user32.dll", "win32u.dll",   "gdi32.dll",       "ucrtbase.dll",
    "combase.dll", "ole32.dll",  "d3d11.dll",     "dxgi.dll",   "msvcp140.dll", "vcruntime140.dll", "msvcrt.dll"};

bool is_logger_module(std::string_view name) {
  const auto folded = text::fold(name);
  return folded.find("buffout") != std::string::npos || folded.find("crashlogger") != std::string::npos;
}

bool outside_windows_folder(std::string_view path) {
  if (path.empty()) return false;
  auto folded = text::fold(path);
  std::ranges::replace(folded, '/', '\\');
  return folded.find("\\windows\\") == std::string::npos;
}

bool is_graphics_wrapper(const CrashLog& log, std::string_view name) {
  if (!text::equals_folded(name, "d3d11.dll") && !text::equals_folded(name, "dxgi.dll")) return false;
  return std::ranges::any_of(log.modules, [&](const CrashLogModule& module) {
    return text::equals_folded(module.name, name) && outside_windows_folder(module.path);
  });
}

ModuleKind module_kind(const CrashLog& log, std::string_view name) {
  if (name.size() > 4 && text::equals_folded(name.substr(name.size() - 4), ".exe")) return ModuleKind::game;
  for (const auto& dll : log.f4se_plugins) {
    if (text::equals_folded(dll.name, name)) return ModuleKind::f4se_plugin;
  }
  if (is_graphics_wrapper(log, name)) return ModuleKind::graphics_wrapper;
  for (const auto known : k_system_modules) {
    if (text::equals_folded(known, name)) return ModuleKind::system;
  }
  return ModuleKind::other;
}

std::string hex8(std::uint32_t raw) {
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "0x%08X", static_cast<unsigned>(raw));
  return buffer;
}

void add_finding(CrashAnalysis& analysis, Heuristic id, std::string subject) {
  const auto& info = heuristic_info(id);
  analysis.findings.push_back({std::string(info.key), info.severity, std::string(info.title), std::string(info.explanation),
                               std::move(subject)});
}

ResolvedFormId resolve_form_id(const CrashLog& log, const env::Environment& environment, std::uint32_t raw) {
  ResolvedFormId row;
  row.raw = raw;
  const auto mapped = resolve_log_form_id(log, raw);
  if (!mapped) return row;
  row.log_plugin = mapped->plugin;
  row.local = mapped->local;
  const FormKey key{PluginKey::from_filename(mapped->plugin), LocalFormId{mapped->local}};
  row.form_key = key.to_string();
  if (!environment.find_plugin(mapped->plugin)) {
    row.status = FormIdStatus::plugin_not_loaded;
    return row;
  }
  const auto* winner = environment.winner(key);
  if (winner == nullptr) {
    row.status = FormIdStatus::record_missing;
    return row;
  }
  const auto meta = environment.metadata(*winner);
  row.status = FormIdStatus::resolved;
  row.signature = meta.signature.to_string();
  if (meta.editor_id) row.editor_id = text::bytes_to_utf8(*meta.editor_id);
  row.winner_plugin = text::bytes_to_utf8(environment.plugins().at(winner->plugin).key.filename());
  row.deleted = meta.deleted;
  const auto versions = environment.versions(key).size();
  row.override_count = versions > 0 ? versions - 1 : 0;
  return row;
}

void collect_form_ids(CrashAnalysis& analysis, const env::Environment& environment) {
  std::map<std::uint32_t, std::size_t> seen;
  for (std::size_t i = 0; i < analysis.log.objects.size(); ++i) {
    const auto& object = analysis.log.objects[i];
    if (!object.form_id) continue;
    const auto raw = *object.form_id;
    if (raw == 0 || (raw >> 24u) == 0xFFu) continue;
    const auto [it, inserted] = seen.try_emplace(raw, analysis.form_ids.size());
    if (inserted) analysis.form_ids.push_back(resolve_form_id(analysis.log, environment, raw));
    auto& row = analysis.form_ids[it->second];
    row.objects.push_back(i);
    row.labelled = row.labelled || object.form_id_labelled;
  }
  std::erase_if(analysis.form_ids, [](const ResolvedFormId& row) { return !row.labelled && row.status != FormIdStatus::resolved; });
}

void compare_plugins(CrashAnalysis& analysis, const env::Environment& environment) {
  const auto& listed = analysis.log.plugins;
  std::unordered_map<std::string, std::size_t> in_log;
  for (std::size_t i = 0; i < listed.size(); ++i) in_log.try_emplace(text::fold(listed[i].name), i);
  std::unordered_map<std::string, std::size_t> in_env;
  for (std::size_t i = 0; i < environment.plugins().size(); ++i) {
    in_env.try_emplace(text::fold(environment.plugins()[i].key.filename()), i);
  }

  std::vector<std::string> log_common;
  for (const auto& plugin : listed) {
    if (in_env.contains(text::fold(plugin.name))) {
      log_common.push_back(plugin.name);
    } else {
      analysis.plugins.missing_now.push_back(plugin.name);
    }
  }
  std::vector<std::string> env_common;
  for (const auto& info : environment.plugins()) {
    const std::string name = text::bytes_to_utf8(info.key.filename());
    if (in_log.contains(text::fold(name))) {
      env_common.push_back(name);
    } else {
      analysis.plugins.added_since.push_back(name);
    }
  }
  for (std::size_t rank = 0; rank < log_common.size() && rank < env_common.size(); ++rank) {
    if (!text::equals_folded(log_common[rank], env_common[rank])) analysis.plugins.reordered.push_back(log_common[rank]);
  }
}

bool asset_found(const archive::AssetResolver& resolver, const std::string& path, bool& usable) {
  try {
    const auto candidates = archive::asset_path_candidates(path);
    return std::ranges::any_of(candidates, [&](const std::string& candidate) { return resolver.locate(candidate).has_value(); });
  } catch (const std::exception&) {
    usable = false;
    return false;
  }
}

void collect_assets(CrashAnalysis& analysis, const archive::AssetResolver* resolver) {
  analysis.assets_checked = resolver != nullptr && !(resolver->roots().empty() && resolver->archives().empty());
  std::unordered_map<std::string, std::size_t> seen;
  for (std::size_t i = 0; i < analysis.log.objects.size(); ++i) {
    for (const auto& path : analysis.log.objects[i].paths) {
      const auto [it, inserted] = seen.try_emplace(text::fold(path), analysis.assets.size());
      if (inserted) {
        CrashAssetRef ref;
        ref.path = path;
        if (analysis.assets_checked) {
          bool usable = true;
          const bool found = asset_found(*resolver, path, usable);
          ref.status = !usable ? AssetStatus::unchecked : (found ? AssetStatus::resolved : AssetStatus::missing);
        }
        analysis.assets.push_back(std::move(ref));
      }
      analysis.assets[it->second].objects.push_back(i);
    }
  }
}

void collect_modules(CrashAnalysis& analysis) {
  std::unordered_map<std::string, std::size_t> seen;
  const auto touch = [&](const std::string& name, bool crash_module, bool frame) {
    if (name.empty() || is_logger_module(name)) return;
    const auto [it, inserted] = seen.try_emplace(text::fold(name), analysis.modules.size());
    if (inserted) {
      CrashSuspectModule suspect;
      suspect.name = name;
      suspect.kind = module_kind(analysis.log, name);
      analysis.modules.push_back(std::move(suspect));
    }
    auto& suspect = analysis.modules[it->second];
    suspect.crash_module = suspect.crash_module || crash_module;
    if (frame) ++suspect.frames;
  };
  touch(analysis.log.crash_module, true, false);
  for (const auto& frame : analysis.log.call_stack) touch(frame.module, false, true);
}

void collect_findings(CrashAnalysis& analysis) {
  if (analysis.load_order_loaded) {
    for (const auto& row : analysis.form_ids) {
      std::string subject = row.form_key.empty() ? hex8(row.raw) : row.form_key;
      if (!row.editor_id.empty()) subject += " (" + row.editor_id + ")";
      switch (row.status) {
        case FormIdStatus::slot_not_in_log:
          add_finding(analysis, Heuristic::slot_not_in_log, std::move(subject));
          break;
        case FormIdStatus::plugin_not_loaded:
          add_finding(analysis, Heuristic::record_plugin_not_loaded, std::move(subject));
          break;
        case FormIdStatus::record_missing:
          add_finding(analysis, Heuristic::record_missing, std::move(subject));
          break;
        case FormIdStatus::resolved:
          if (row.deleted) add_finding(analysis, Heuristic::record_deleted, subject);
          if (row.override_count >= k_heavy_override_count) add_finding(analysis, Heuristic::heavily_overridden, std::move(subject));
          break;
      }
    }
  }
  for (const auto& name : analysis.plugins.missing_now) add_finding(analysis, Heuristic::plugin_missing_now, name);
  if (!analysis.plugins.reordered.empty()) {
    const auto& moved = analysis.plugins.reordered;
    add_finding(analysis, Heuristic::load_order_changed,
                moved.size() == 1 ? moved.front() : moved.front() + " and " + std::to_string(moved.size() - 1) + " more");
  }
  for (const auto& asset : analysis.assets) {
    if (asset.status == AssetStatus::missing) add_finding(analysis, Heuristic::asset_unresolved, asset.path);
  }
  for (const auto& suspect : analysis.modules) {
    if (suspect.kind == ModuleKind::f4se_plugin) add_finding(analysis, Heuristic::f4se_plugin_in_stack, suspect.name);
  }
  std::ranges::stable_sort(analysis.findings, [](const CrashFinding& a, const CrashFinding& b) { return a.severity > b.severity; });
}

void add_signature(CrashAnalysis& analysis, Signature id, std::string subject) {
  const auto& info = signature_info(id);
  if (std::ranges::any_of(analysis.signatures, [&](const CrashFinding& hit) { return hit.heuristic == info.key; })) return;
  analysis.signatures.push_back({std::string(info.key), info.severity, std::string(info.title), std::string(info.explanation),
                                 std::move(subject)});
}

bool starts_with_folded(std::string_view folded, std::string_view prefix) { return folded.substr(0, prefix.size()) == prefix; }

bool ends_with_folded(std::string_view folded, std::string_view suffix) {
  return folded.size() >= suffix.size() && folded.substr(folded.size() - suffix.size()) == suffix;
}

std::vector<std::string> involved_modules(const CrashLog& log) {
  std::vector<std::string> names;
  const auto add = [&](const std::string& name) {
    if (name.empty()) return;
    if (std::ranges::none_of(names, [&](const std::string& known) { return text::equals_folded(known, name); })) names.push_back(name);
  };
  add(log.crash_module);
  for (const auto& frame : log.call_stack) add(frame.module);
  return names;
}

std::string first_text_match(const CrashLog& log, std::initializer_list<std::string_view> needles) {
  const auto search = [&](std::string_view haystack) -> std::string {
    const auto folded = text::fold(haystack);
    for (const auto needle : needles) {
      if (folded.find(text::fold(needle)) != std::string::npos) return std::string(needle);
    }
    return {};
  };
  for (const auto& frame : log.call_stack) {
    if (auto hit = search(frame.text); !hit.empty()) return hit;
  }
  for (const auto& object : log.objects) {
    if (auto hit = search(object.type_name); !hit.empty()) return hit;
  }
  return {};
}

std::vector<int> version_numbers(std::string_view text) {
  std::vector<int> numbers;
  std::size_t at = 0;
  while (at < text.size() && numbers.size() < 3) {
    if (text[at] < '0' || text[at] > '9') break;
    int value = 0;
    std::size_t digits = 0;
    while (at < text.size() && text[at] >= '0' && text[at] <= '9' && digits < 6) {
      value = value * 10 + (text[at] - '0');
      ++at;
      ++digits;
    }
    numbers.push_back(value);
    if (at < text.size() && (text[at] == '.' || text[at] == '_')) {
      ++at;
    } else {
      break;
    }
  }
  return numbers;
}

std::string f4se_runtime_module(const CrashLog& log) {
  const auto matches = [](std::string_view name) {
    const auto folded = text::fold(name);
    return starts_with_folded(folded, "f4se_") && ends_with_folded(folded, ".dll") && folded.size() > 9 && folded[5] >= '0' &&
           folded[5] <= '9';
  };
  for (const auto& module : log.modules) {
    if (matches(module.name)) return module.name;
  }
  for (const auto& name : involved_modules(log)) {
    if (matches(name)) return name;
  }
  return {};
}

void collect_signatures(CrashAnalysis& analysis) {
  const auto& log = analysis.log;
  if (text::fold(log.exception).find("stack_overflow") != std::string::npos) {
    add_signature(analysis, Signature::stack_overflow, log.exception);
  }
  for (const auto& name : involved_modules(log)) {
    const auto folded = text::fold(name);
    if (starts_with_folded(folded, "nvwgf2um") || starts_with_folded(folded, "atidxx") || starts_with_folded(folded, "amdxx") ||
        (starts_with_folded(folded, "igd") && ends_with_folded(folded, ".dll"))) {
      add_signature(analysis, Signature::gpu_driver, name);
    }
    if (starts_with_folded(folded, "xaudio2")) add_signature(analysis, Signature::audio_xaudio, name);
    if (folded == "d3d11.dll" || folded == "dxgi.dll") {
      add_signature(analysis, Signature::d3d11_dxgi,
                    is_graphics_wrapper(log, name) ? name + " (loaded from outside the Windows folder)" : name);
    }
  }
  if (auto hit = first_text_match(log, {"BSResource", "BSArchive"}); !hit.empty()) {
    add_signature(analysis, Signature::archive_read, std::move(hit));
  }
  if (auto hit = first_text_match(log, {"BSTextureStreamer", "NiTexture", ".dds"}); !hit.empty()) {
    add_signature(analysis, Signature::texture_streaming, std::move(hit));
  }
  if (auto hit = first_text_match(log, {"BSPackedCombined", "BSCombinedTriShape"}); !hit.empty()) {
    add_signature(analysis, Signature::precombines, std::move(hit));
  }
  const auto light = static_cast<std::size_t>(std::ranges::count_if(log.plugins, [](const CrashLogPlugin& plugin) { return plugin.light; }));
  const auto full = log.plugins.size() - light;
  if (full > k_full_plugin_slots) {
    add_signature(analysis, Signature::plugin_limit, std::to_string(full) + " full plugins");
  } else if (light > k_light_plugin_slots) {
    add_signature(analysis, Signature::plugin_limit, std::to_string(light) + " light plugins");
  }
  if (const auto runtime = f4se_runtime_module(log); !runtime.empty() && !log.game_version.empty()) {
    const auto built_for = version_numbers(std::string_view(runtime).substr(5));
    const auto game = version_numbers(log.game_version);
    if (built_for.size() == 3 && game.size() == 3 && built_for != game) {
      add_signature(analysis, Signature::version_mismatch, runtime + " with game " + log.game_version);
    }
  }
  std::ranges::stable_sort(analysis.signatures, [](const CrashFinding& a, const CrashFinding& b) { return a.severity > b.severity; });
}

}  // namespace

std::span<const HeuristicInfo> crash_heuristics() { return k_heuristics; }

const HeuristicInfo& heuristic_info(Heuristic id) { return k_heuristics.at(static_cast<std::size_t>(id)); }

std::span<const SignatureInfo> crash_signatures() { return k_signatures; }

const SignatureInfo& signature_info(Signature id) { return k_signatures.at(static_cast<std::size_t>(id)); }

CrashAnalysis analyze_crash_log(CrashLog log, const env::Environment& environment, const archive::AssetResolver* assets) {
  CrashAnalysis analysis;
  analysis.log = std::move(log);
  analysis.load_order_loaded = !environment.plugins().empty();
  collect_form_ids(analysis, environment);
  if (analysis.load_order_loaded) {
    compare_plugins(analysis, environment);
  } else {
    analysis.log.warnings.emplace_back("load a load order to resolve plugins and FormIDs");
  }
  collect_assets(analysis, assets);
  collect_modules(analysis);
  collect_findings(analysis);
  collect_signatures(analysis);
  return analysis;
}

}  // namespace fo4::diagnostics
