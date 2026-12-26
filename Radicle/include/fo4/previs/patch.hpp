#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::previs {

enum class PatchFailure { invalid_argument, not_found, io, parse, internal };

struct PatchError {
  PatchFailure kind{PatchFailure::internal};
  std::string code;
  std::string message;
};

template <class T>
using PatchResult = std::expected<T, PatchError>;

// Constraint: the cancel flag is read with relaxed atomics between stages only, so a stage in flight always finishes.
struct PatchProgress {
  void (*report)(void* user, const char* stage, std::size_t done, std::size_t total){nullptr};
  void* user{nullptr};
  std::int32_t* cancel{nullptr};

  void step(const char* stage, std::size_t done, std::size_t total) const {
    if (report != nullptr) report(user, stage, done, total);
  }
  bool cancelled() const {
    return cancel != nullptr && std::atomic_ref<std::int32_t>(*cancel).load(std::memory_order_relaxed) != 0;
  }
};

// Invariant: a patch must be a new plugin: not a master of any loaded plugin and owning no record of its own.
std::optional<PatchError> previs_patch_error(const env::Environment& env, const Plugin& patch);

// Constraint: called with the reply before anything is changed; false leaves files and the patch as they were.
using PatchAcknowledge = std::function<bool(const nlohmann::json& reply)>;

struct StampOptions {
  std::uint16_t pcmb{0};
  std::uint16_t visi{0};
  nlohmann::json xcri = nlohmann::json::object();
  std::string source_plugin;
  bool apply{true};
  PatchAcknowledge acknowledge{};
};

// Invariant: the patch is replaced only when every step succeeded.
PatchResult<std::string> stamp_cell_previs_patch(Plugin& patch, const env::Environment& env, const FormKey& cell,
                                                 const StampOptions& options);

PatchResult<std::string> disable_cell_previs_patch(Plugin& patch, const env::Environment& env, const FormKey& cell,
                                                   const std::string& source_plugin, bool apply,
                                                   const PatchAcknowledge& acknowledge = {});

struct PlanOptions {
  std::string plugin;
  std::size_t min_instances{2};
  nlohmann::json lod_targets;
  std::size_t group_limit{0};
  bool include_instances{true};
};

PatchResult<nlohmann::json> precombine_plan_json(const env::Environment& env, const FormKey& cell,
                                                 const PlanOptions& options);

struct BakeOptions {
  std::filesystem::path source;
  std::filesystem::path output;
  nlohmann::json placements;
  std::size_t group_index{0};
  std::filesystem::path shell;
  PatchAcknowledge acknowledge{};
};

PatchResult<std::string> bake_oc_patch(const BakeOptions& options);

PatchResult<std::string> write_previs_container(const std::string& kind, const std::filesystem::path& source,
                                                const std::filesystem::path& output,
                                                const PatchAcknowledge& acknowledge = {});

struct GenerateOptions {
  std::filesystem::path data_dir;
  std::filesystem::path output_root;
  std::filesystem::path patch_dir;
  std::vector<std::filesystem::path> asset_roots;
  std::string source_plugin;
  std::string shell;
  nlohmann::json lod_targets;
  bool apply{true};
  bool copy_vanilla_tome{false};
  bool patch_into_data{false};
  PatchAcknowledge acknowledge{};
};

// Invariant: a cancelled or refused run writes no file and leaves the patch plugin as it was.
PatchResult<nlohmann::json> generate_cell_previs(Plugin& patch, const env::Environment& env, const FormKey& cell,
                                                 const GenerateOptions& options, const PatchProgress& progress);

struct BuildCdxOptions {
  std::filesystem::path data_dir;
  std::filesystem::path patch_dir;
  bool apply{true};
};

struct BuiltCdx {
  nlohmann::json report;
  std::vector<std::byte> bytes;
};

// Invariant: writes no file; bytes is the whole <patch stem>.cdx to publish, empty when no cell got a row.
PatchResult<BuiltCdx> build_patch_cdx(const env::Environment& env, const std::string& patch_name,
                                      std::span<const FormKey> cells, const BuildCdxOptions& options);

// Constraint: shared by stamp, disable and generate so each copies the CELL override and clears NoPreVis the same way.
std::optional<PatchError> copy_cell_override(Plugin& patch, const Plugin& source, const FormKey& cell);
void set_no_previs_flag(Plugin& plugin, const FormKey& cell, bool value);
bool record_has_subrecord(const Plugin& plugin, const FormKey& key, Signature signature);
PatchResult<const Plugin*> source_plugin_for(const env::Environment& env, const FormKey& cell, const std::string& named,
                                             std::string& out_name);

}  // namespace fo4::previs
