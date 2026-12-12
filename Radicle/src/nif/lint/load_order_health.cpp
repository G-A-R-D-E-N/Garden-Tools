#include "fo4/nif/lint/load_order_health.hpp"

#include "fo4/archive/asset_scan.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/describe.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/texture/dds.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

namespace fo4::nif {

namespace {

std::string lower(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}

bool has_extension(std::string_view path, std::string_view extension) {
  return path.size() >= extension.size() &&
         lower(path.substr(path.size() - extension.size())) == extension;
}

struct AssetState {
  std::optional<archive::AssetLocation> location;
  std::string candidate;
  bool unusable{false};
  std::optional<std::string> nif_failure;
  std::optional<std::string> dds_failure;
  std::optional<std::string> material_failure;
  std::vector<std::string> nested;
};

constexpr std::size_t k_nested_depth = 2;

bool over_cap(std::size_t seen, std::size_t cap) { return cap != 0 && seen > cap; }

struct Bucket {
  std::size_t count{0};
  std::vector<std::string> examples;

  void add(std::string text, std::size_t cap) {
    ++count;
    if (examples.size() < cap) examples.push_back(std::move(text));
  }
};

std::string nif_failure_text(const archive::AssetResolver& resolver, const archive::AssetLocation& location,
                             std::vector<std::string>& nested) {
  try {
    const auto bytes = resolver.read(location);
    const auto file = nif::read_nif(bytes);
    try {
      for (const auto& shape : nif::inspect_nif(file).shapes) {
        if (!shape.material.empty()) nested.push_back(shape.material);
        for (const auto& slot : shape.textures) {
          if (!slot.path.empty()) nested.push_back(slot.path);
        }
      }
    } catch (const std::exception&) {
      nested.clear();
    }
    const auto report = nif::verify_nif(file);
    const auto failed = report.failed();
    for (const auto& check : report.checks) {
      if (check.failure.empty()) continue;
      auto text = check.name + ": " + check.failure;
      if (failed > 1) text += " (+" + std::to_string(failed - 1) + " more)";
      return text;
    }
    return {};
  } catch (const std::exception& error) {
    return std::string("header parses: ") + error.what();
  }
}

std::string material_failure_text(const archive::AssetResolver& resolver, const archive::AssetLocation& location,
                                  std::vector<std::string>& nested) {
  try {
    const auto file = material::read_material_file(resolver.read(location));
    for (const auto& field : file.fields) {
      const auto* value = std::get_if<std::string>(&field.value);
      if (value == nullptr || !field.name.ends_with("Texture")) continue;
      const auto path = material::text(*value);
      if (!path.empty()) nested.emplace_back(path);
    }
    return {};
  } catch (const std::exception& error) {
    return std::string("unreadable: ") + error.what();
  }
}

std::string builtin_dds_probe(std::string_view, std::span<const std::byte> bytes) {
  try {
    const std::span<const std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
    const auto info = texture::read_dds(data);
    if (static_cast<std::int64_t>(info.data_offset) + info.payload_size() > static_cast<std::int64_t>(bytes.size())) {
      return "file is shorter than its header declares";
    }
    return {};
  } catch (const std::exception& error) {
    return error.what();
  }
}

std::string dds_failure_text(const archive::AssetResolver& resolver, const archive::AssetLocation& location,
                             std::string_view path, const DdsProbe& probe) {
  try {
    const auto bytes = resolver.read(location);
    return probe ? probe(path, bytes) : builtin_dds_probe(path, bytes);
  } catch (const std::exception& error) {
    return std::string("unreadable: ") + error.what();
  }
}

}  // namespace

std::string_view health_severity_name(HealthSeverity severity) noexcept {
  switch (severity) {
    case HealthSeverity::info: return "info";
    case HealthSeverity::warning: return "warning";
    case HealthSeverity::error: return "error";
  }
  return "info";
}

LoadOrderHealthReport build_load_order_report(std::span<const HealthPluginInput> plugins,
                                              const archive::AssetResolver& resolver,
                                              const HealthOptions& options) {
  LoadOrderHealthReport report;
  report.limits = options.limits;
  report.counts.ba2_archives = resolver.archives().size();

  std::vector<std::pair<std::size_t, HealthRow>> keyed;
  const auto emit = [&](std::size_t position, HealthSeverity severity, std::string code, const std::string& plugin,
                        std::string message, Bucket bucket) {
    HealthRow row;
    row.severity = severity;
    row.code = std::move(code);
    row.plugin = plugin;
    row.message = std::move(message);
    row.count = bucket.count;
    row.examples = std::move(bucket.examples);
    keyed.emplace_back(position, std::move(row));
  };
  const auto emit_limit = [&](const char* code, const char* what, std::size_t used, std::size_t limit,
                              HealthSeverity over) {
    if (limit == 0 || used < limit) return;
    const auto text = std::to_string(used) + " " + what + " loaded against a configured limit of " +
                      std::to_string(limit) + (used == limit ? "; the limit is reached" : "; the limit is exceeded");
    emit(0, used == limit ? HealthSeverity::warning : over, code, {}, text, Bucket{1, {}});
  };

  std::unordered_map<std::string, std::size_t> position;
  for (std::size_t index = 0; index < plugins.size(); ++index) {
    position.emplace(lower(plugins[index].name), index);
    (plugins[index].light ? report.counts.light_plugins : report.counts.full_plugins) += 1;
  }

  emit_limit("LIMIT_FULL_PLUGINS", "full plugins", report.counts.full_plugins, options.limits.full_plugins,
             HealthSeverity::error);
  emit_limit("LIMIT_LIGHT_PLUGINS", "light plugins", report.counts.light_plugins, options.limits.light_plugins,
             HealthSeverity::error);
  emit_limit("LIMIT_BA2_ARCHIVES", "BA2 archives", report.counts.ba2_archives, options.limits.ba2_archives,
             HealthSeverity::warning);

  const bool have_data = !resolver.roots().empty() || !resolver.archives().empty();
  if (!have_data && !plugins.empty()) {
    emit(0, HealthSeverity::info, "NO_DATA_ROOTS", {},
         "No data roots or archives are known, so asset, NIF and DDS checks were skipped. Load a modlist or set a Data folder.",
         Bucket{1, {}});
  }

  std::unordered_map<std::string, AssetState> states;
  archive::LooseLookupCache loose_cache;
  for (std::size_t index = 0; index < plugins.size(); ++index) {
    if (options.progress) options.progress(index, plugins.size());
    const auto& plugin = plugins[index];
    const auto cap = options.max_examples;

    Bucket missing_masters;
    Bucket late_masters;
    for (const auto& master : plugin.masters) {
      const auto found = position.find(lower(master));
      if (found == position.end()) {
        missing_masters.add(master, cap);
      } else if (found->second >= index) {
        late_masters.add(master + " (position " + std::to_string(found->second) + ")", cap);
      }
    }
    if (missing_masters.count > 0) {
      emit(index, HealthSeverity::error, "MISSING_MASTER", plugin.name,
           "Declared masters are not in the load order, so the game cannot load this plugin.", std::move(missing_masters));
    }
    if (late_masters.count > 0) {
      emit(index, HealthSeverity::error, "MASTER_AFTER_DEPENDENT", plugin.name,
           "Masters load at or after this plugin; a master must load first or its FormIDs resolve wrong.",
           std::move(late_masters));
    }
    if (!have_data) continue;

    auto paths = plugin.asset_paths;
    std::sort(paths.begin(), paths.end());
    paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

    Bucket missing;
    Bucket unusable;
    Bucket nif_bad;
    Bucket dds_bad;
    Bucket material_bad;
    Bucket nested_missing;
    std::size_t nif_seen = 0;
    std::size_t dds_seen = 0;
    std::unordered_set<std::string> visited;

    const auto resolve = [&](const std::string& path) -> AssetState& {
      auto [slot, fresh] = states.try_emplace(path);
      auto& state = slot->second;
      if (fresh) {
        try {
          for (auto& candidate : archive::asset_path_candidates(path)) {
            state.candidate = candidate;
            state.location = resolver.locate(candidate, loose_cache);
            if (state.location) break;
          }
        } catch (const archive::AssetPathError&) {
          state.unusable = true;
        }
      }
      return state;
    };

    std::function<void(AssetState&, std::size_t)> visit = [&](AssetState& state, std::size_t depth) {
      if (!visited.insert(state.candidate).second) return;
      const bool model = has_extension(state.candidate, ".nif");
      const bool material = has_extension(state.candidate, ".bgsm") || has_extension(state.candidate, ".bgem");
      if (model || material) {
        if (over_cap(++nif_seen, options.max_nifs_per_plugin)) return;
        if (model) {
          if (!state.nif_failure) state.nif_failure = nif_failure_text(resolver, *state.location, state.nested);
          if (!state.nif_failure->empty()) nif_bad.add(state.candidate + " - " + *state.nif_failure, cap);
        } else {
          if (!state.material_failure) state.material_failure = material_failure_text(resolver, *state.location, state.nested);
          if (!state.material_failure->empty()) material_bad.add(state.candidate + " - " + *state.material_failure, cap);
        }
        if (depth >= k_nested_depth) return;
        const auto parent = state.candidate;
        const auto nested = state.nested;
        for (const auto& path : nested) {
          auto& child = resolve(path);
          if (child.unusable) {
            nested_missing.add(parent + " -> " + path + " (not a Data-relative path)", cap);
          } else if (!child.location) {
            if (visited.insert(child.candidate).second) nested_missing.add(parent + " -> " + child.candidate, cap);
          } else {
            visit(child, depth + 1);
          }
        }
      } else if (has_extension(state.candidate, ".dds")) {
        if (over_cap(++dds_seen, options.max_dds_per_plugin)) return;
        if (!state.dds_failure) {
          state.dds_failure = dds_failure_text(resolver, *state.location, state.candidate, options.dds_probe);
        }
        if (!state.dds_failure->empty()) dds_bad.add(state.candidate + " - " + *state.dds_failure, cap);
      }
    };

    for (const auto& path : paths) {
      auto& state = resolve(path);
      if (state.unusable) {
        unusable.add(path, cap);
        continue;
      }
      if (!state.location) {
        missing.add(state.candidate, cap);
        continue;
      }
      visit(state, 0);
    }
    if (missing.count > 0) {
      emit(index, HealthSeverity::warning, "ASSET_MISSING", plugin.name,
           "Asset paths named by its records resolve to nothing in the loaded data.", std::move(missing));
    }
    if (nif_bad.count > 0) {
      emit(index, HealthSeverity::warning, "NIF_LINT_FAILED", plugin.name,
           "Models it references fail the NIF lint.", std::move(nif_bad));
    }
    if (dds_bad.count > 0) {
      emit(index, HealthSeverity::warning, "DDS_PROBLEM", plugin.name,
           "Textures it references have DDS problems.", std::move(dds_bad));
    }
    if (material_bad.count > 0) {
      emit(index, HealthSeverity::warning, "MATERIAL_PROBLEM", plugin.name,
           "Materials it uses cannot be read.", std::move(material_bad));
    }
    if (nested_missing.count > 0) {
      emit(index, HealthSeverity::warning, "NESTED_ASSET_MISSING", plugin.name,
           "Textures or materials named inside its models and materials resolve to nothing.", std::move(nested_missing));
    }
    if (over_cap(nif_seen, options.max_nifs_per_plugin)) {
      emit(index, HealthSeverity::info, "NIF_LINT_SKIPPED", plugin.name,
           "Models and materials beyond the per-plugin check limit were not checked.",
           Bucket{nif_seen - options.max_nifs_per_plugin, {}});
    }
    if (over_cap(dds_seen, options.max_dds_per_plugin)) {
      emit(index, HealthSeverity::info, "DDS_SKIPPED", plugin.name,
           "Textures beyond the per-plugin DDS limit were not checked.",
           Bucket{dds_seen - options.max_dds_per_plugin, {}});
    }
    if (unusable.count > 0) {
      emit(index, HealthSeverity::info, "ASSET_PATH_UNUSABLE", plugin.name,
           "Asset paths its records hold cannot be turned into a Data-relative path.", std::move(unusable));
    }
  }

  if (options.progress) options.progress(plugins.size(), plugins.size());
  std::stable_sort(keyed.begin(), keyed.end(), [](const auto& left, const auto& right) {
    if (left.second.severity != right.second.severity) return left.second.severity > right.second.severity;
    const auto left_key = left.second.plugin.empty() ? 0 : left.first + 1;
    const auto right_key = right.second.plugin.empty() ? 0 : right.first + 1;
    if (left_key != right_key) return left_key < right_key;
    return left.second.code < right.second.code;
  });
  for (auto& entry : keyed) {
    auto& row = entry.second;
    (row.severity == HealthSeverity::error     ? report.errors
     : row.severity == HealthSeverity::warning ? report.warnings
                                               : report.infos) += 1;
    report.rows.push_back(std::move(row));
  }
  return report;
}

}  // namespace fo4::nif
