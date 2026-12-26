#pragma once

#include "fo4/previs/patch.hpp"
#include "fo4/previs/patch_io.hpp"
#include "fo4/previs/patch_prep.hpp"
#include "fo4/previs/precombine_plan.hpp"

#include "fo4/environment/cell_view.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fo4::previs::generate_detail {

struct OcObject {
  std::size_t group_index{0};
  std::vector<const PrecombinePlanInstance*> instances;
};

struct OcFile {
  std::uint32_t oc_id{0};
  std::vector<OcObject> objects;
};

struct GenerateRun {
  Plugin& patch;
  const env::Environment& env;
  const FormKey& key;
  const GenerateOptions& options;
  const PatchProgress& progress;
  std::string patch_name{};
  const Plugin* source{nullptr};
  std::string winner_name{};
  PrecombinePlan plan{};
  std::optional<FormKey> worldspace_key{};
  std::optional<env::CellGrid> cell_grid{};
  std::optional<FormKey> cluster_root{};
  double land_min_height{0.0};
  std::filesystem::path output_root{};
  std::filesystem::path csg_path{};
  std::filesystem::path ledger_path{};
  std::vector<std::byte> existing_csg{};
  std::shared_ptr<void> destination_lock{};
  ReadModelBytes read_model{};
  std::optional<ExteriorGrouping> exterior{};
  std::optional<PrepResult> prepared{};
  std::vector<std::string> materials{};
  std::vector<OcFile> oc_files{};
  std::vector<std::uint32_t> group_ids{};
  std::vector<std::filesystem::path> outputs{};
  std::vector<std::string> plugin_load_order{};
  std::uint16_t stamp{0};
  nlohmann::json result{};
};

struct BakeOutput {
  std::vector<std::vector<std::byte>> images;
  std::string shell;
  std::size_t shell_count{0};
  std::size_t physics_triangles{0};
  std::vector<std::array<float, 9>> occluders;
  std::vector<nif::PhysicsMeshInput> physics_meshes;
  std::filesystem::path physics_path;
  std::vector<std::byte> physics_bytes;
};

struct TomeOutput {
  std::filesystem::path path;
  TomeBuild build;
  bool written{false};
};

struct WrittenFiles {
  nlohmann::json csg;
  nlohmann::json physics;
  nlohmann::json uvd;
  nlohmann::json patched;
  std::optional<std::filesystem::path> data_target;
};

// Constraint: a value ends the run with that reply or error; no value moves to the next stage.
using Stop = std::optional<PatchResult<nlohmann::json>>;

PatchError make_error(PatchFailure kind, std::string code, std::string message);
std::string lower_ascii(std::string text);
std::string hex8(std::uint32_t value);
std::filesystem::path existing_file_ignoring_case(const std::filesystem::path& dir, const std::string& name);
std::optional<std::string> stem_alias(const env::Environment& env, const std::string& patch_name,
                                      const std::filesystem::path& patch_dir, const std::filesystem::path& data_dir);
nlohmann::json cancelled_result(const GenerateRun& run, const char* stage);
bool attach_completeness(nlohmann::json& result, const PrecombinePlan& plan, bool cdx_written, bool tome_written,
                         const std::string& cdx_note);

inline constexpr std::string_view k_no_worldspace_cdx_note = "the exterior cell has no worldspace; no CDX row was written";

Stop check_handle_current(const GenerateRun& run);
Stop plan_cell(GenerateRun& run);
Stop group_exterior(GenerateRun& run);
Stop prepare_plan(GenerateRun& run);
Stop describe_layout(GenerateRun& run);
Stop bake_cell(GenerateRun& run, BakeOutput& baked);
Stop build_cell_tome(GenerateRun& run, BakeOutput& baked, TomeOutput& tome);
void queue_outputs(GenerateRun& run, BakeOutput& baked, const TomeOutput& tome, FileTransaction& files, WrittenFiles& written);
Stop stage_tome_files(GenerateRun& run, const TomeOutput& tome, GeneratedTomeLedger& ledger, FileTransaction& files,
                      WrittenFiles& written);
PatchResult<nlohmann::json> publish_override(GenerateRun& run, const TomeOutput& tome, FileTransaction& files,
                                             WrittenFiles& written);

// Invariant: masters is the table bytes was encoded against, which may differ from the caller's handle.
struct CdxState {
  std::filesystem::path path;
  std::vector<std::byte> bytes;
  std::vector<std::string> masters;
};

CdxState read_cell_cdx(const GenerateRun& run, const GeneratedTomeLedger& ledger);
std::optional<PatchError> stamp_override(GenerateRun& run, Plugin& mutated, const CdxState& before);

struct CdxOutcome {
  bool staged{false};
  std::string note;
  std::optional<nlohmann::json> written;
  std::vector<std::byte> bytes;
};

PatchResult<CdxOutcome> stage_cell_cdx(GenerateRun& run, const Plugin& mutated, const CdxState& before,
                                       GeneratedTomeLedger& ledger);

}  // namespace fo4::previs::generate_detail
