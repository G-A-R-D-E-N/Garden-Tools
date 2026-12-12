#pragma once

#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/ragdoll_edit.hpp"
#include "fo4/hkx/skeleton_document.hpp"
#include "fo4/hkx/skeleton_mapper.hpp"
#include "fo4/nif/skin/skin.hpp"

#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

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
