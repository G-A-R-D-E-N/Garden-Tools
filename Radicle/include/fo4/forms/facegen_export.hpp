#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/npc_visual.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {

class FaceGenExportError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Invariant: the path is data relative; an unreadable or missing file is nullopt.
using FaceGenAssetReader = std::function<std::optional<std::vector<std::byte>>(std::string_view path)>;

struct FaceGenFile {
  std::string path;
  std::vector<std::byte> bytes;
};

struct FaceGenHeadMorph {
  std::vector<float> base_positions;
  std::vector<float> morphed_positions;
  std::vector<float> uvs;
  std::vector<std::uint16_t> tris;
};

struct FaceGenExport {
  std::vector<FaceGenFile> files;
  std::vector<std::string> notes;
  std::optional<FaceGenHeadMorph> head_morph;
};

enum class FaceGenState : std::uint8_t { missing = 0, stale = 1, current = 2 };

// Invariant: facegen_mesh_path is Meshes/Actors/Character/FaceGenData/FaceGeom/<Plugin>/<8 hex>.nif, facegen_texture_stem is Textures/Actors/Character/FaceCustomization/<Plugin>/<8 hex> with no suffix.
std::string facegen_mesh_path(const FormKey& npc);
std::string facegen_texture_stem(const FormKey& npc);

// Requires a head part (part type 1) with a readable model.
// Invariant: only vertex positions of parts with a chargen tri (part type 2) move, by the sum of tri_weight times the tri delta, in the tri's own frame; then the NPC's face-bone morphs (FMRI/FMRS times FMIN) move each part through its <model>_facebones.nif skin, for any race, with the regions from <race editor id>facialboneregions<sex>.txt in CharacterAssets (the humanrace table when the race has none, said in notes); a part without that file or a missing region table or facebones skeleton is named in notes and left as is.
// Invariant: a part NIF the merge refuses (for example one with an effect shader) is skipped and named in notes.
// Invariant: the head shape's texture slots 0, 1 and 7 name <texture_stem>_d.dds, _msn.dds and _s.dds.
// Invariant: head_morph is set when the head part's vertices moved: its shape's positions before and after, UVs and triangles, in the shape's own frame.
FaceGenExport build_facegen_nif(const NpcFaceGen& data, const FaceGenAssetReader& read, std::string_view texture_stem);

// Invariant: stale means the existing NIF lacks the first shape name of a readable head part source mesh; it ignores morph and tint values.
struct FaceGenBaseTextures {
  std::string diffuse;
  std::string normal;
  std::string specular;
};

// Invariant: the paths are the head part's texture set (TX00, TX01, TX07), falling back to the head NIF's texture slots 0, 1 and 7; it throws FaceGenExportError when neither names all three.
FaceGenBaseTextures facegen_base_textures(const env::Environment& environment, const NpcFaceGen& data,
                                          const FaceGenAssetReader& read);

// Invariant: writes <texture_stem>_d.dds (BC1 1024, 11 mips), _msn.dds (BC1 1024, 11 mips, blue 0) and _s.dds (BC5 512, 10 mips).
// Invariant: _d is the base diffuse with the skin tone soft-lit on (the skin tone layer unmasked, or the NPC skin tint when it has none), then each other NPC tint layer blended on in record order (colour layers through the race mask by blend op, texture layers by their own alpha); the mean error against vanilla is a few levels, not zero. _s is the base smooth spec map.
// Invariant: _msn is the base normal map with the scar and face detail layers blended in, then, given head_morph, each texel its UVs cover turned by the rotation from the base to the morphed surface normal there; the two stored channels are matched to model axes and signs by fitting the base map to the base mesh normals, and a map no axis pair fits within a mean error of 0.25 is left unturned and named in notes.
// Requires every base texture to be readable; an unreadable tint mask only skips that layer and is named in notes.
FaceGenExport build_facegen_textures(const NpcFaceGen& data, const FaceGenAssetReader& read,
                                     const FaceGenBaseTextures& base, std::string_view texture_stem,
                                     const FaceGenHeadMorph* head_morph = nullptr);

FaceGenState classify_facegen(const NpcFaceGen& data, std::span<const std::byte> existing_nif,
                              const FaceGenAssetReader& read);

FaceGenExport export_npc_facegen(const env::Environment& environment, const env::RecordRef& npc,
                                 const archive::AssetResolver& assets);

FaceGenState npc_facegen_state(const env::Environment& environment, const env::RecordRef& npc,
                               const archive::AssetResolver& assets);

}  // namespace fo4::forms
