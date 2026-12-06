#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/physics.hpp"
#include "fo4/hkx/project_chain.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/hkx/skeleton_document.hpp"
#include "fo4/nif/skin/skin_binding.hpp"
#include "fo4/nif/skin/skin_validate.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
