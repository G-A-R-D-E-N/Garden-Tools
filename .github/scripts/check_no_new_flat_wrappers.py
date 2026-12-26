#!/usr/bin/env python3
"""Fail when a new C API header or Radicle.Interop source file appears outside the frozen allow-list.

Requires: run from any directory; the repository root is found from this file. Exit codes: 0 clear, 1 a new file.
Policy: Radicle/docs/FLAT_WRAPPERS_FREEZE.md.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HEADER_DIR = ROOT / "Radicle" / "include" / "fo4"
CSHARP_DIR = ROOT / "Radicle" / "bindings" / "csharp" / "Radicle.Interop"

HEADERS = frozenset((
    "c_api.h", "c_api_actor_state.h", "c_api_archive_ops.h", "c_api_authoring.h", "c_api_behavior.h",
    "c_api_cell.h", "c_api_cell_edit.h", "c_api_collision_names.h", "c_api_collision_plain.h",
    "c_api_components.h", "c_api_condition_live.h", "c_api_conditions.h", "c_api_conflict.h", "c_api_dds.h", "c_api_destructible.h", "c_api_dialogue.h", "c_api_dialogue_ext.h", "c_api_duplicate_formid.h", "c_api_effect_records.h", "c_api_element_ops.h", "c_api_filtered.h",
    "c_api_env.h", "c_api_f4se.h", "c_api_faction.h", "c_api_fomod.h", "c_api_gameplay.h", "c_api_graph.h", "c_api_hkx.h", "c_api_hkx_inspect.h",
    "c_api_hkx_behavior.h", "c_api_hkx_edit.h", "c_api_hkx_plain.h", "c_api_image_tools.h", "c_api_itpo.h", "c_api_localization.h", "c_api_object_template.h", "c_api_placed_create.h", "c_api_plugin_ops.h", "c_api_record_json.h", "c_api_record_json_import.h", "c_api_search.h", "c_api_loadorder.h", "c_api_lod.h", "c_api_maintenance.h",
    "c_api_loose_plugins.h", "c_api_material_file.h", "c_api_materials.h", "c_api_mods.h", "c_api_navmesh.h", "c_api_nif.h", "c_api_nif_anim.h",
    "c_api_nif_mesh.h", "c_api_nif_particles.h", "c_api_nif_skin_tools.h", "c_api_npc_visual.h", "c_api_papyrus.h", "c_api_papyrus_analysis.h",
    "c_api_papyrus_compiler.h", "c_api_papyrus_lifecycle.h", "c_api_papyrus_quest.h",
    "c_api_papyrus_runtime.h", "c_api_papyrus_save.h", "c_api_papyrus_source.h", "c_api_patch.h", "c_api_perk.h",
    "c_api_pet_write.h", "c_api_pex.h", "c_api_pex_analysis.h", "c_api_plugin_forms.h", "c_api_policy.h", "c_api_previs.h", "c_api_quest.h", "c_api_records.h",
    "c_api_runtime.h", "c_api_runtime_art.h", "c_api_save.h", "c_api_schema.h", "c_api_script_set.h", "c_api_seq.h",
    "c_api_sound.h", "c_api_spawn.h", "c_api_swf.h", "c_api_swf_as3.h", "c_api_swf_svg.h", "c_api_swf_verbs.h",
    "c_api_terrain.h", "c_api_ui_records.h", "c_api_vegetation.h", "c_api_video.h", "c_api_vmad.h",
))

CSHARP = frozenset((
    "Archive/Archives.cs",
    "Archive/Localization.cs",
    "ArchiveOps.cs",
    "Assets/Bink2.cs",
    "Assets/ClothData.cs",
    "Assets/DdsImage.cs",
    "Assets/HkxBehaviorGraph.cs",
    "Assets/HkxEdit.cs",
    "Assets/HkxFile.cs",
    "Assets/HkxIk.cs",
    "Assets/MaterialFile.cs",
    "Assets/NifExtras.cs",
    "Assets/NifFile.cs",
    "Assets/NifHeader.cs",
    "Assets/NifMesh.cs",
    "Assets/PlainCollision.cs",
    "Core/Core.cs",
    "Core/EnvMaintenance.cs",
    "Core/EnvMaintenance.Patching.cs",
    "Core/RadicleEnvironment.cs",
    "Esm/Behavior.cs",
    "Esm/CellLookup.cs",
    "Esm/Conditions.cs",
    "Esm/Dialogue.cs",
    "Esm/EffectRecords.cs",
    "Esm/GameplayRules.cs",
    "Esm/InteractionRecords.cs",
    "Esm/MaterialSwaps.cs",
    "Esm/Messages.cs",
    "Esm/Navmesh.cs",
    "Esm/NpcGameplay.cs",
    "Esm/NpcVisual.cs",
    "Esm/PackageRules.cs",
    "Esm/PerkEffects.cs",
    "Esm/PlacedReferences.cs",
    "Esm/PluginFile.Authoring.cs",
    "Esm/PluginFile.Fragments.cs",
    "Esm/PluginFile.PetWrite.cs",
    "Esm/PluginFile.cs",
    "Esm/QuestStructure.cs",
    "Esm/RecordFields.cs",
    "Esm/SkyParameters.cs",
    "Esm/SoundRecords.cs",
    "Esm/Spawn.cs",
    "Esm/UiRecords.cs",
    "Esm/Vegetation.cs",
    "Flash/Runtime.cs",
    "Flash/SwfArt.cs",
    "Flash/SwfEditing.cs",
    "Flash/SwfFile.cs",
    "Flash/SwfLayout.cs",
    "Papyrus/PapyrusQuestLifecycle.cs",
    "Papyrus/PapyrusRuntime.cs",
    "Papyrus/ScriptSet.cs",
    "Papyrus/VmadBinder.cs",
    "RadicleNative.g.cs",
    "Saves/SaveFile.cs",
))


def unexpected(found, allowed):
    return sorted(set(found) - set(allowed))


def listed(directory, pattern, skip=()):
    return [path.relative_to(directory).as_posix() for path in directory.rglob(pattern)
            if not any(part in skip for part in path.relative_to(directory).parts)]


def main():
    found = [
        ("Radicle/include/fo4/", unexpected(listed(HEADER_DIR, "c_api*.h"), HEADERS)),
        ("Radicle/bindings/csharp/Radicle.Interop/", unexpected(listed(CSHARP_DIR, "*.cs", ("obj", "bin")), CSHARP)),
    ]
    for prefix, names in found:
        for name in names:
            print("::error::{}{} is a new file outside the flat-wrapper allow-list; use the generic record field API "
                  "(FLAT_WRAPPERS_FREEZE.md under Radicle/docs in the private repo), or add it to the allow-list in this script if it is not a per-record shim.".format(prefix, name))
    return 1 if any(names for _, names in found) else 0


if __name__ == "__main__":
    sys.exit(main())
