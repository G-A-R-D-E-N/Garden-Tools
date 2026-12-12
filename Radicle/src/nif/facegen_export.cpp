#include "fo4/forms/facegen_export.hpp"

#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_assembly.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shape/facegen_bones.hpp"
#include "fo4/nif/shape/facegen_shape.hpp"
#include "fo4/nif/tri_file.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <stdexcept>

namespace fo4::forms {
namespace {

constexpr std::uint32_t k_part_head = 1;
constexpr std::uint32_t k_part_chargen_tri = 2;
constexpr std::string_view k_character_assets = "meshes/actors/character/characterassets/";
constexpr std::string_view k_mesh_dir = "Meshes/Actors/Character/FaceGenData/FaceGeom/";
constexpr std::string_view k_texture_dir = "Textures/Actors/Character/FaceCustomization/";

std::string local_hex(const FormKey& key) {
  char id[9];
  std::snprintf(id, sizeof(id), "%08X", static_cast<unsigned int>(key.local().value()));
  return id;
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

std::optional<std::uint32_t> first_shape(const nif::NifFile& file) {
  for (std::uint32_t block = 0; block < file.blocks().size(); ++block) {
    if (nif::is_shape_block_type(file.blocks()[block].type)) return block;
  }
  return std::nullopt;
}

const HeadPartTri* chargen_tri(const HeadPart& part) {
  for (const auto& tri : part.tri_parts) {
    if (tri.part_type == k_part_chargen_tri && !tri.mesh_entry.empty()) return &tri;
  }
  return nullptr;
}

struct FaceBoneTables {
  std::vector<nif::FaceBoneRegion> regions;
  nif::NifFile skeleton;
  std::vector<nif::FaceBoneMorph> morphs;
  float intensity{1.0f};
};

std::string region_table(std::string_view race, bool female) {
  return std::string(k_character_assets) + lower(std::string(race)) + "facialboneregions" + (female ? "female" : "male") + ".txt";
}

std::optional<FaceBoneTables> load_face_bones(const NpcFaceGen& data, const FaceGenAssetReader& read, std::vector<std::string>& notes) {
  if (data.face_bone_morphs.empty()) return std::nullopt;
  const std::string human = "humanrace";
  const std::string race = data.race_editor_id.value_or(human);
  auto regions = read(region_table(race, data.female));
  if (!regions && lower(race) != human) {
    regions = read(region_table(human, data.female));
    if (regions) notes.push_back("face-bone regions for " + race + " come from the humanrace table, which has no " + race + " table of its own");
  }
  const auto skeleton = read(std::string(k_character_assets) + (data.female ? "skeleton_female_facebones.nif" : "skeleton_facebones.nif"));
  if (!regions || !skeleton) {
    notes.push_back("face-bone morphs (FMRS) are not applied: the " + race + " facial bone region table or the facebones skeleton was not found");
    return std::nullopt;
  }
  try {
    FaceBoneTables out{nif::parse_face_bone_regions(std::string_view(reinterpret_cast<const char*>(regions->data()), regions->size())),
                       nif::read_nif(*skeleton), {}, data.facial_morph_intensity.value_or(1.0f)};
    for (const auto& morph : data.face_bone_morphs) {
      out.morphs.push_back({morph.region_index, {morph.position[0], morph.position[1], morph.position[2], morph.rotation[0],
                                                 morph.rotation[1], morph.rotation[2], morph.scale}});
    }
    return out;
  } catch (const std::exception& error) {
    notes.push_back(std::string("face-bone morphs (FMRS) are not applied: ") + error.what());
    return std::nullopt;
  }
}

bool tri_morph(std::vector<float>& positions, const HeadPart& part, const NpcFaceGen& data, const FaceGenAssetReader& read,
               std::vector<std::string>& notes) {
  const auto* tri_entry = chargen_tri(part);
  if (tri_entry == nullptr) return false;
  const auto tri_bytes = read(tri_entry->mesh_entry);
  if (!tri_bytes) {
    notes.push_back(part.editor_id + ": chargen tri " + tri_entry->mesh_entry + " not found, shape left unmorphed");
    return false;
  }
  const auto tri = nif::parse_tri(*tri_bytes);
  if (tri.vertex_count * 3 > positions.size()) {
    notes.push_back(part.editor_id + ": chargen tri has more vertices than the shape, shape left unmorphed");
    return false;
  }
  bool moved = false;
  for (const auto& slider : data.morph_sliders) {
    const auto* morph = tri.find(slider.tri_morph_name);
    if (morph == nullptr || slider.tri_weight == 0.0f) continue;
    const auto deltas = nif::tri_morph_deltas(*morph);
    for (std::size_t i = 0; i < tri.vertex_count * 3 && i < deltas.size(); ++i) positions[i] += slider.tri_weight * deltas[i];
    moved = true;
  }
  return moved;
}

std::optional<std::vector<std::byte>> face_rig(const HeadPart& part, const FaceGenAssetReader& read, std::vector<std::string>& unrigged) {
  std::string path = part.model_entry;
  if (lower(path).ends_with(".nif")) path.resize(path.size() - 4);
  auto bytes = read(path + "_facebones.nif");
  if (!bytes) unrigged.push_back(part.editor_id);
  return bytes;
}

bool bone_morph(std::vector<float>& positions, const HeadPart& part, const FaceBoneTables& bones,
                const std::vector<std::byte>& rig_bytes, std::vector<std::string>& notes) {
  try {
    const auto rig = nif::read_nif(rig_bytes);
    const auto shape = first_shape(rig);
    if (!shape) throw std::invalid_argument("the _facebones.nif has no shape");
    auto moved = nif::apply_face_bones(rig, *shape, bones.skeleton, bones.regions, bones.morphs, bones.intensity, positions);
    if (!moved) return false;
    positions = std::move(*moved);
    return true;
  } catch (const std::exception& error) {
    notes.push_back(part.editor_id + ": face-bone morphs left off this part, " + error.what());
    return false;
  }
}

std::optional<std::vector<std::byte>> morph_part(const nif::NifFile& file, std::uint32_t shape_block,
                                                 const HeadPart& part, const NpcFaceGen& data,
                                                 const FaceGenAssetReader& read, const std::optional<FaceBoneTables>& bones,
                                                 std::vector<std::string>& notes, std::vector<std::string>& unrigged) {
  std::optional<std::vector<std::byte>> rig;
  if (bones) rig = face_rig(part, read, unrigged);
  if (chargen_tri(part) == nullptr && !rig) return std::nullopt;
  auto positions = nif::read_shape(file, shape_block).verts;
  const bool tri_moved = tri_morph(positions, part, data, read, notes);
  const bool bone_moved = rig && bone_morph(positions, part, *bones, *rig, notes);
  if (!tri_moved && !bone_moved) return std::nullopt;
  return nif::write_shape_positions(file, shape_block, positions);
}

}

std::string facegen_mesh_path(const FormKey& npc) {
  return std::string(k_mesh_dir) + std::string(npc.owner().filename()) + "/" + local_hex(npc) + ".nif";
}

std::string facegen_texture_stem(const FormKey& npc) {
  return std::string(k_texture_dir) + std::string(npc.owner().filename()) + "/" + local_hex(npc);
}

FaceGenExport build_facegen_nif(const NpcFaceGen& data, const FaceGenAssetReader& read, std::string_view texture_stem) {
  std::vector<const HeadPart*> order;
  for (const auto& part : data.head_parts) {
    if (!part.model_entry.empty() && part.part_type == k_part_head) order.push_back(&part);
  }
  if (order.empty()) throw FaceGenExportError("the NPC has no head part with a model");
  for (const auto& part : data.head_parts) {
    if (!part.model_entry.empty() && part.part_type != k_part_head) order.push_back(&part);
  }

  FaceGenExport out;
  const auto bones = load_face_bones(data, read, out.notes);
  std::vector<std::string> unrigged;
  std::vector<std::byte> merged;
  std::uint32_t head_shape = 0;
  for (const auto* part : order) {
    const auto source = read(part->model_entry);
    if (!source) {
      if (merged.empty()) throw FaceGenExportError("head mesh " + part->model_entry + " was not found");
      out.notes.push_back(part->editor_id + ": " + part->model_entry + " was not found, part skipped");
      continue;
    }
    auto file = nif::read_nif(*source);
    const auto shape = first_shape(file);
    if (!shape) {
      if (merged.empty()) throw FaceGenExportError("the head mesh has no shape");
      out.notes.push_back(part->editor_id + ": the mesh has no shape, part skipped");
      continue;
    }
    std::vector<std::byte> bytes = *source;
    if (auto morphed = morph_part(file, *shape, *part, data, read, bones, out.notes, unrigged)) {
      const auto before = merged.empty() ? std::optional<nif::Shape>(nif::read_shape(file, *shape)) : std::nullopt;
      bytes = std::move(*morphed);
      file = nif::read_nif(bytes);
      if (before) out.head_morph = FaceGenHeadMorph{before->verts, nif::read_shape(file, *shape).verts, before->uvs, before->tris};
    }
    if (merged.empty()) {
      merged = std::move(bytes);
      head_shape = *shape;
      continue;
    }
    const auto base = nif::read_nif(merged);
    if (base.roots().empty()) throw FaceGenExportError("the head mesh has no root node");
    try {
      merged = nif::merge_nif_into(base, file, base.roots().front());
    } catch (const std::invalid_argument& error) {
      out.notes.push_back(part->editor_id + ": part skipped, " + error.what());
    }
  }

  if (!unrigged.empty()) {
    std::string names;
    for (const auto& name : unrigged) names += (names.empty() ? "" : ", ") + name;
    out.notes.push_back("no _facebones.nif for " + names + ", face-bone morphs left off those parts");
  }

  std::string stem = "Data\\" + std::string(texture_stem);
  std::replace(stem.begin(), stem.end(), '/', '\\');
  const std::vector<nif::Edit> edits{
      {head_shape, "tex0", stem + "_d.dds"},
      {head_shape, "tex1", stem + "_msn.dds"},
      {head_shape, "tex7", stem + "_s.dds"},
  };
  const auto textured = nif::apply_edits(nif::read_nif(merged), edits);
  std::vector<std::byte> grouped = textured;
  try {
    grouped = nif::group_shapes_under_node(nif::read_nif(textured), "BSFaceGenNiNodeSkinned");
  } catch (const std::exception& error) {
    out.notes.push_back(std::string("shapes were left under the root node, ") + error.what());
  }
  out.files.push_back({facegen_mesh_path(data.npc), nif::mark_facegen_shapes(nif::read_nif(grouped))});
  return out;
}

FaceGenState classify_facegen(const NpcFaceGen& data, std::span<const std::byte> existing_nif,
                              const FaceGenAssetReader& read) {
  if (existing_nif.empty()) return FaceGenState::missing;
  std::set<std::string> names;
  try {
    for (const auto& shape : nif::read_shapes(nif::read_nif(existing_nif))) names.insert(lower(shape.name));
  } catch (const std::exception&) {
    return FaceGenState::stale;
  }
  for (const auto& part : data.head_parts) {
    if (part.model_entry.empty()) continue;
    const auto source = read(part.model_entry);
    if (!source) continue;
    try {
      const auto file = nif::read_nif(*source);
      const auto shape = first_shape(file);
      if (shape && names.count(lower(nif::read_shape(file, *shape).name)) == 0) return FaceGenState::stale;
    } catch (const std::exception&) {
      continue;
    }
  }
  return FaceGenState::current;
}

namespace {

FaceGenAssetReader resolver_reader(const archive::AssetResolver& assets) {
  return [&assets](std::string_view path) -> std::optional<std::vector<std::byte>> {
    const auto location = assets.locate(path);
    if (!location) return std::nullopt;
    return assets.read(*location);
  };
}

}

FaceGenExport export_npc_facegen(const env::Environment& environment, const env::RecordRef& npc,
                                 const archive::AssetResolver& assets) {
  const auto data = decode_npc_facegen(environment, npc);
  const auto read = resolver_reader(assets);
  const auto stem = facegen_texture_stem(data.npc);
  auto out = build_facegen_nif(data, read, stem);
  auto textures = build_facegen_textures(data, read, facegen_base_textures(environment, data, read), stem,
                                         out.head_morph ? &*out.head_morph : nullptr);
  for (auto& file : textures.files) out.files.push_back(std::move(file));
  for (auto& note : textures.notes) out.notes.push_back(std::move(note));
  return out;
}

FaceGenState npc_facegen_state(const env::Environment& environment, const env::RecordRef& npc,
                               const archive::AssetResolver& assets) {
  const auto data = decode_npc_facegen(environment, npc);
  const auto existing = resolver_reader(assets)(facegen_mesh_path(data.npc));
  return classify_facegen(data, existing ? std::span<const std::byte>(*existing) : std::span<const std::byte>{},
                          resolver_reader(assets));
}

}  // namespace fo4::forms
