#include "fo4/patch/delta_patch.hpp"

#include "fo4/plugin/plugin_delta.hpp"

#include <string>
#include <utility>

namespace fo4::patch {
namespace {

std::size_t loaded_index(const env::Environment& env, const PluginKey& key) {
  const auto index = env.find_plugin(key.filename());
  if (!index.has_value()) {
    throw DeltaPatchError("plugin is not loaded: " + std::string(key.filename()));
  }
  return *index;
}

}  // namespace

DeltaPatchResult build_delta_patch(const env::Environment& env,
                                   const PluginKey& older,
                                   const PluginKey& newer) {
  const auto older_index = loaded_index(env, older);
  const auto newer_index = loaded_index(env, newer);
  if (older_index == newer_index) {
    throw DeltaPatchError("the delta patch needs two different plugin files");
  }

  auto delta = create_plugin_delta(env.plugin(older_index), env.plugin(newer_index),
                                   PluginDeltaOptions{false, false});
  DeltaPatchResult result;
  result.patch = std::move(delta.plugin);
  result.counts.kept = delta.kept;
  result.counts.removed = delta.removed_identical;
  return result;
}

}  // namespace fo4::patch
