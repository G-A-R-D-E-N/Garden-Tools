#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/archive/assets.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/physics.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/nif/skin/skin.hpp"

namespace fo4::hkx {

struct HkxPackfileLoad {
  std::vector<std::byte> bytes;
  HkxPackfile packfile;
};

struct HkxBehaviorModelLoad {
  std::vector<std::byte> bytes;
  HkxGraphModel model;
};

struct HkxAnimationClipLoad {
  HkxAnimation animation;
  HkxAnimationBinding binding;
};

struct NifSkinBindingFileResult {
  fo4::nif::SkinShapesBinding bound;
  std::vector<std::string> skeleton_bones;
};

std::string_view status_name(HkxStatus status) noexcept;
std::string format_status_error(std::string_view step,
                                HkxStatus status,
                                std::span<const std::byte> bytes = {});

HkxPackfileLoad read_packfile_file(const std::filesystem::path& path);
std::vector<std::string> read_skeleton_bone_names_file(const std::filesystem::path& path);
HkxBehaviorModelLoad read_behavior_model_file(const std::filesystem::path& path);
HkxAnimationClipLoad read_animation_clip_file(const std::filesystem::path& path);

NifSkinBindingFileResult check_nif_skin_binding_files(
    const std::filesystem::path& nif_path,
    std::optional<std::uint32_t> shape_block,
    const std::filesystem::path& skeleton_hkx_path,
    const std::filesystem::path& skeleton_nif_path = {});

}

namespace fo4::hkx {

// Requires an x64 packfile; the first hkbProjectStringData supplies characterFilenames, and a file with none comes back as MissingObject.
HkxStatus read_project_characters(const HkxPackfile& packfile, std::vector<std::string>& out);

struct HkxCharacterLinks {
  std::string behavior;
  std::string rig;
  // Constraint: the flattened assetNames of animationBundleNameData, de-duplicated in file order; the class has no animationNames member in Fallout 4.
  std::vector<std::string> animations;
};

// Requires an x64 packfile; a file with no hkbCharacterStringData comes back as MissingObject, and a class with no layout for the file's signature as UnsupportedLayout.
HkxStatus read_character_links(const HkxPackfile& packfile, HkxCharacterLinks& out);

struct HkxChainLink {
  std::string role;
  std::string declared;
  // Invariant: resolved is empty for a blocked link, which is never looked up.
  std::string resolved;
  // Invariant: source is "loose", an archive file name, or empty when the link is absent.
  std::string source;
  bool exists{false};
  bool blocked{false};
  std::string note;
};

struct HkxProjectChain {
  std::string root;
  std::vector<HkxChainLink> links;
  std::vector<HkxChainLink> animations;
  std::vector<std::string> problems;
  // Invariant: a warning never makes a chain fail; a problem always does.
  std::vector<std::string> warnings;
  // Constraint: root + the project's animationPath; declared and clip animations resolve here. Empty when no project file was read.
  std::string animation_root{};
};

// Constraint: at most this many declared animations are resolved; a character that declares more is cut and reports a problem.
inline constexpr std::size_t k_max_declared_animations = 10000;

// Constraint: paths are data-relative and must stay below meshes; a declared link that leaves it is blocked and never opened, and `..` is collapsed before the resolver sees the path.
HkxProjectChain resolve_project_chain(const archive::AssetResolver& assets, std::string_view any_project_hkx);

// Constraint: the component after the last `..` of a declared path names the project it borrows from; empty when the path borrows nothing.
std::string borrowed_from(std::string_view declared);

struct HkxCheckFinding {
  std::string file;
  // Invariant: level is "error" or "warning".
  std::string level;
  // Invariant: code is a stable dotted name a consumer may switch on; graph rules keep the code validate_behavior_model gave them.
  std::string code;
  std::string message;
};

// Invariant: kind is UnsupportedClass (the BGS kind) or RewriteFailed, RereadFailed, RepackDiffers (from repack_check); every loss blocks a native save.
// Invariant: a repack_check refusal is not a loss; it is the warning finding repack.refused, because its rate on vanilla files is unmeasured.
struct HkxRoundTripLoss {
  std::string kind;
  std::string message;
};

struct HkxFileCheck {
  std::string path;
  std::string name;
  // Invariant: empty when the file was read; otherwise the reason it could not be unpacked.
  std::string error;
  // Invariant: errors and warnings count this file's findings and never its round-trip losses.
  std::size_t errors{0};
  std::size_t warnings{0};
  // Invariant: the file's findings are the contiguous range [first_finding, first_finding + finding_count) of HkxProjectCheck::findings, which holds an unreadable file's own error too.
  std::size_t first_finding{0};
  std::size_t finding_count{0};
  std::vector<HkxRoundTripLoss> round_trip;
};

struct HkxProjectCheck {
  std::size_t files{0};
  std::size_t read{0};
  std::vector<HkxCheckFinding> findings;
  // Invariant: one entry per file counted in `files`, in scan order.
  std::vector<HkxFileCheck> per_file;
  bool truncated{false};
};

// Invariant: a scan that stops at `file_limit` says so through `truncated`, so a short list never reads as a small project.
// Constraint: runs validate_behavior_model on every behaviour graph, checks each clip animation against the project and reports round-trip losses per file without writing anything.
HkxProjectCheck check_project_behaviors(const archive::AssetResolver& assets, const HkxProjectChain& chain,
                                        std::size_t file_limit);

// Requires project_root to be the data-relative project folder below meshes; a declared path is joined and collapsed as the chain tool does, and one that leaves meshes comes back blocked.
HkxChainLink resolve_declared_animation(const archive::AssetResolver& assets, std::string_view project_root, std::string_view declared);

// Invariant: the same losses check_project_behaviors reports per file; a file that is not a readable packfile gives none, so it is never also counted as a loss.
std::vector<HkxRoundTripLoss> project_round_trip_losses(std::span<const std::byte> bytes);

// Invariant: the findings before the first file's range belong to no file (a behaviours listing that failed or was cut short).
std::size_t project_finding_count(const HkxProjectCheck& check);
std::size_t unreadable_files(const HkxProjectCheck& check);
std::size_t round_trip_losses(const HkxProjectCheck& check);
std::size_t files_with_round_trip_losses(const HkxProjectCheck& check);

// Invariant: the sentence and its plurals are those of BGS ProjectCheck.Result.ToString; errors and warnings are the per-file sums.
std::string describe_project_check(const HkxProjectCheck& check);

enum class HkxReportFormat : std::uint8_t { Csv, Html };

// Constraint: output is LF-terminated text, spreadsheet-formula cells are neutralised and HTML text is encoded; project-level findings follow the file rows.
std::string render_project_report(const HkxProjectChain& chain, const HkxProjectCheck& check, HkxReportFormat format);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxProjectFile {
  std::string name;
  bool read_ok{false};
  std::string error;
  std::size_t object_count{0};
  std::size_t behavior_objects{0};
  std::size_t animation_objects{0};
  std::size_t skeleton_objects{0};
  // Constraint: a file with no behavior objects keeps this at zero, so it never groups as a duplicate graph.
  std::uint64_t behavior_hash{0};
  std::vector<std::string> classes;
};

struct HkxProjectIndex {
  std::size_t file_count{0};
  std::size_t read_count{0};
  std::vector<HkxProjectFile> files;
  std::vector<HkxProjectFile> unreadable;
  std::vector<std::string> diagnostics;
};

// Invariant: a file that does not parse is kept with its error, so a scan never drops a file silently.
HkxProjectFile index_project_file(std::string_view name, std::span<const std::byte> bytes);

// Constraint: the query matches the file name or any class name it holds, ignoring case.
std::vector<std::size_t> search_project_index(const HkxProjectIndex& index, std::string_view query);

// Requires at least two files with the same non-zero behavior hash to form a group.
std::vector<std::vector<std::size_t>> duplicate_behavior_groups(const HkxProjectIndex& index);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class CharacterLevel : std::uint8_t { error, warning, info };

const char* character_level_name(CharacterLevel level) noexcept;

struct CharacterFinding {
  CharacterLevel level{CharacterLevel::error};
  std::string area;
  std::string where;
  std::string message;
};

std::vector<CharacterFinding> validate_skeleton(const HkxSkeleton& skeleton);

struct SkeletonMirrorReport {
  std::size_t pairs{0};
  std::vector<std::string> ambiguous;
  std::vector<std::string> unconfirmed;
  std::int32_t lane{-1};
  float typical{0.0f};
  float worst{0.0f};
};

SkeletonMirrorReport inspect_mirror_pairs(const HkxSkeleton& skeleton);

struct CharacterAssets {
  std::span<const std::byte> skeleton;
  std::span<const std::byte> ragdoll;
  std::span<const std::byte> mapper;
  std::span<const std::byte> body_nif;
  std::span<const std::byte> skeleton_nif;
  std::string skeleton_nif_label{"skeleton.nif"};
  const archive::AssetResolver* assets{nullptr};
  std::string project_hkx;
};

enum class CharacterRepairKind : std::uint8_t { normalize_weights, set_influences };

const char* character_repair_kind_name(CharacterRepairKind kind) noexcept;

struct CharacterSkinRepair {
  CharacterRepairKind kind{CharacterRepairKind::normalize_weights};
  std::uint32_t block{0};
  std::vector<std::uint32_t> vertices;
  std::size_t total{0};
  std::string reason;
};

struct CharacterSkinShape {
  nif::SkinBindingReport binding;
  nif::SkinReport skin;
  std::size_t unbound_vertices{0};
  std::vector<CharacterSkinRepair> repairs;
};

struct CharacterRagdollSummary {
  bool present{false};
  std::string status;
  std::string headline;
  std::size_t bodies{0};
  std::size_t shapes{0};
  std::size_t constraints{0};
  std::size_t bone_bindings{0};
  std::size_t physics_bones{0};
  std::size_t animation_bones{0};
};

struct CharacterMapperSummary {
  std::size_t object_index{0};
  std::string skeleton_a;
  std::string skeleton_b;
  std::size_t bones_a{0};
  std::size_t bones_b{0};
  std::size_t rows{0};
  std::size_t chains{0};
  bool a_has_character_bones{false};
  bool b_has_character_bones{false};
};

struct CharacterChainSummary {
  bool checked{false};
  std::string root;
  std::size_t links{0};
  std::size_t animations{0};
  std::size_t missing_animations{0};
  std::vector<std::string> problems;
  std::vector<std::string> warnings;
};

struct CharacterReport {
  std::string refusal;
  std::string skeleton_name;
  std::size_t bones{0};
  SkeletonMirrorReport mirror;
  CharacterRagdollSummary ragdoll;
  std::vector<CharacterMapperSummary> mappers;
  CharacterChainSummary chain;
  std::vector<CharacterSkinShape> shapes;
  std::vector<nif::SkinShapeRefusal> skin_refused;
  std::size_t unskinned_shapes{0};
  std::string skin_status;
  std::vector<CharacterFinding> findings;
  std::size_t errors() const noexcept;
  std::size_t warnings() const noexcept;
  bool ok() const noexcept { return refusal.empty() && errors() == 0; }
};

CharacterReport check_character(const CharacterAssets& assets);

enum class CharacterDocumentKind : std::uint8_t { skeleton, ragdoll, mapper, skin };

const char* character_document_kind_name(CharacterDocumentKind kind) noexcept;

struct CharacterSaveDocument {
  CharacterDocumentKind kind{CharacterDocumentKind::skeleton};
  std::string source;
  std::string target;
};

struct CharacterSaveInput {
  std::vector<CharacterSaveDocument> documents;
  std::span<const std::byte> skeleton;
  std::span<const HkxSkeletonEdit> skeleton_edits;
  std::span<const std::byte> ragdoll;
  std::span<const std::byte> mapper;
  bool overwrite{false};
};

std::string character_path_key(std::string_view path);
bool character_same_file(std::string_view a, std::string_view b);

struct CharacterSaveStep {
  std::size_t document{0};
  CharacterDocumentKind kind{CharacterDocumentKind::skeleton};
  std::string reads;
  std::string writes;
  bool reads_previous_output{false};
};

struct CharacterSavePlan {
  std::vector<CharacterSaveStep> steps;
  std::vector<CharacterFinding> findings;
  std::size_t shifted_references{0};
  bool ok() const noexcept;
};

CharacterSavePlan plan_character_save(const CharacterSaveInput& input);

}

namespace fo4::hkx {

std::string parse_skeleton_edits(const nlohmann::json& edits, std::vector<HkxSkeletonEdit>& out);

std::string parse_skin_edit(const nlohmann::json& item, nif::SkinEditRequest& out);

std::string parse_ragdoll_edits(const nlohmann::json& source, HkxRagdollEdits& out);

struct MapperRowDelta {
  std::string error;
  HkxMapperTransform recomputed = HkxMapperTransform::identity();
  float translation_delta{0.0f};
  float rotation_delta{0.0f};
};

MapperRowDelta mapper_row_delta(const HkxSkeletonMapper& mapper, const HkxMapperSimpleRow& row);

using CharacterTransform = std::function<std::string(std::span<const std::byte> in, std::vector<std::byte>& out)>;

CharacterTransform skeleton_transform(std::vector<HkxSkeletonEdit> edits);
CharacterTransform ragdoll_transform(HkxRagdollEdits edits);
CharacterTransform skin_transform(std::vector<nif::SkinEditRequest> edits);
CharacterTransform mapper_transform(std::size_t mapper, std::function<std::string(HkxSkeletonMapper&)> apply);

struct CharacterSaveStage {
  CharacterDocumentKind kind{CharacterDocumentKind::skeleton};
  std::string source;
  std::string target;
  std::string expected_source_sha256;
  CharacterTransform transform;
};

struct CharacterSaveRequest {
  std::vector<CharacterSaveStage> stages;
  std::vector<HkxSkeletonEdit> skeleton_edits;
  bool overwrite{false};
  std::function<std::string(const std::string& target, CharacterDocumentKind kind)> target_policy;
};

struct CharacterSaveStepResult {
  std::size_t stage{0};
  CharacterDocumentKind kind{CharacterDocumentKind::skeleton};
  std::string reads;
  std::string writes;
  bool changed{false};
  bool written{false};
  std::size_t bytes{0};
  std::string source_sha256;
  std::string output_sha256;
};

struct CharacterSaveResult {
  bool saved{false};
  std::string refusal;
  bool partial{false};
  std::size_t failed_stage{0};
  std::vector<std::string> written;
  std::vector<std::string> backups;
  CharacterSavePlan plan;
  std::vector<CharacterSaveStepResult> steps;
};

CharacterSaveResult save_character(const CharacterSaveRequest& request);

}
