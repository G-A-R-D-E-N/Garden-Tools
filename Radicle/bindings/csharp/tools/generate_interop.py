#!/usr/bin/env python3
"""Generates the raw C# interop layer and a C layout probe from Radicle's public C headers.

Usage: generate_interop.py <include dir> <C# output> <C probe output> <C effect probe output>

The headers are regular (one declaration per typedef/function, C comments only), so a small
tokenizer is enough. Every public struct, enum and RADICLE_API function is emitted; anything
the mapper does not understand raises instead of being skipped.
"""
import re
import sys
from pathlib import Path

HEADER_ORDER = ["fo4/c_api.h", "fo4/c_api_env.h", "fo4/c_api_records.h", "fo4/c_api_materials.h", "fo4/c_api_maintenance.h", "fo4/c_api_navmesh.h", "fo4/c_api_sound.h", "fo4/c_api_pex.h", "fo4/c_api_material_file.h", "fo4/c_api_seq.h", "fo4/c_api_quest.h", "fo4/c_api_authoring.h", "fo4/c_api_vegetation.h", "fo4/c_api_vmad.h", "fo4/c_api_behavior.h", "fo4/c_api_dialogue.h", "fo4/c_api_dialogue_ext.h", "fo4/c_api_loadorder.h", "fo4/c_api_conditions.h", "fo4/c_api_npc_visual.h", "fo4/c_api_faction.h", "fo4/c_api_components.h", "fo4/c_api_cell.h", "fo4/c_api_cell_edit.h", "fo4/c_api_patch.h", "fo4/c_api_conflict.h", "fo4/c_api_duplicate_formid.h", "fo4/c_api_nif.h", "fo4/c_api_dds.h", "fo4/c_api_terrain.h", "fo4/c_api_swf.h", "fo4/c_api_swf_verbs.h", "fo4/c_api_swf_as3.h", "fo4/c_api_pex_analysis.h", "fo4/c_api_script_set.h", "fo4/c_api_papyrus.h", "fo4/c_api_papyrus_runtime.h", "fo4/c_api_papyrus_save.h", "fo4/c_api_papyrus_quest.h", "fo4/c_api_papyrus_lifecycle.h", "fo4/c_api_papyrus_source.h", "fo4/c_api_papyrus_compiler.h", "fo4/c_api_graph.h", "fo4/c_api_papyrus_analysis.h", "fo4/c_api_lod.h", "fo4/c_api_runtime.h", "fo4/c_api_runtime_art.h", "fo4/c_api_hkx.h", "fo4/c_api_hkx_plain.h", "fo4/c_api_hkx_behavior.h", "fo4/c_api_hkx_edit.h", "fo4/c_api_nif_anim.h", "fo4/c_api_nif_mesh.h", "fo4/c_api_save.h", "fo4/c_api_gameplay.h", "fo4/c_api_collision_plain.h", "fo4/c_api_collision_names.h", "fo4/c_api_spawn.h", "fo4/c_api_actor_state.h", "fo4/c_api_pet_write.h", "fo4/c_api_ui_records.h", "fo4/c_api_video.h", "fo4/c_api_plugin_forms.h"]


FX_PROBE_HEADERS = [
    "fo4/c_api_effect_records.h",
    "fo4/c_api_nif_particles.h",
]
FX_PROBE_STRUCTS = frozenset((
    "radicle_encounter_zone",
    "radicle_transform_record",
    "radicle_npc_ai_behavior",
    "radicle_dialogue_response_presentation",
    "radicle_dialogue_info_presentation",
    "radicle_static_navmesh",
    "radicle_navcut_volume",
    "radicle_roombound",
    "radicle_roombound_list",
    "radicle_portal_ref_link",
    "radicle_portal_data",
    "radicle_portal_list",
    "radicle_power_connection_link",
    "radicle_power_spline",
    "radicle_workshop_bounds",
    "radicle_activator_property",
    "radicle_activator_metadata",
    "radicle_save_health",
    "radicle_save_global_edit",
    "radicle_save_clean_options",
    "radicle_save_clean_report",
    "radicle_image_space",
    "radicle_book_info",
    "radicle_loading_screen_info",
    "radicle_message_button_info",
    "radicle_message_info",
    "radicle_sound_category_info",
    "radicle_music_track_info",
    "radicle_reverb_info",
    "radicle_acoustic_space_info",
    "radicle_weapon_sounds_info",
    "radicle_camera_shot_info",
    "radicle_camera_path_info",
    "radicle_actor_value_info",
    "radicle_companion_affinity_config",
    "radicle_companion_av_prop",
    "radicle_npc_companion_metadata",
    "radicle_vats_config",
    "radicle_combat_grenade_config",
    "radicle_vats_body_part",
    "radicle_vats_body_part_list",
    "radicle_workshop_component_cost",
    "radicle_workshop_recipe",
    "radicle_workshop_static_info",
    "radicle_workshop_keyword_info",
    "radicle_workshop_budget",
    "radicle_game_setting_info",
    "radicle_magic_effect_info",
    "radicle_armor_resistance_entry",
    "radicle_armor_resistance_info",
    "radicle_instance_naming_rule",
    "radicle_instance_naming_ruleset",
    "radicle_instance_naming_info",
    "radicle_legendary_mod_info",
    "radicle_nif_connect_point",
    "radicle_nif_connect_point_list",
    "radicle_radio_receiver_info",
    "radicle_radio_broadcast_entry",
    "radicle_radio_station_info",
    "radicle_barter_curve_config",
    "radicle_barter_price_quote",
    "radicle_vendor_info",
    "radicle_hud_stealth_config",
    "radicle_compass_marker_info",
    "radicle_holotape_info",
    "radicle_pipboy_category_info",
    "radicle_favorites_vats_dialogue_ui_config",
    "radicle_ui_binding_metadata",
    "radicle_quickloot_item",
    "radicle_quickloot_preview",
    "radicle_lockpick_curve_config",
    "radicle_lockpick_difficulty_profile",
    "radicle_terminal_hacking_info",
    "radicle_crafting_category_entry",
    "radicle_crafting_ingredient",
    "radicle_crafting_perk_gate",
    "radicle_crafting_recipe_resolved",
    "radicle_crafting_category_metadata",
    "radicle_hkx_ik_summary",
    "radicle_hkx_foot_ik_gains",
    "radicle_hkx_foot_ik_driver_info",
    "radicle_hkx_foot_ik_leg_info",
    "radicle_hkx_foot_ik_controls_info",
    "radicle_hkx_foot_ik_control_leg_info",
    "radicle_hkx_look_at_info",
    "radicle_hkx_bs_look_at_info",
    "radicle_hkx_bs_look_at_bone_info",
    "radicle_hkx_hand_ik_driver_info",
    "radicle_hkx_hand_ik_hand_info",
    "radicle_hkx_hand_ik_controls_info",
    "radicle_hkx_hand_ik_control_hand_info",
    "radicle_idle_paired_info",
    "radicle_cloth_summary",
    "radicle_cloth_collidable_info",
    "radicle_cloth_capsule_info",
    "radicle_cloth_tapered_capsule_info",
    "radicle_cloth_sim_mesh_info",
    "radicle_cloth_buffer_info",
    "radicle_cloth_profile_bone_info",
    "radicle_combat_sneak_tuning",
    "radicle_survival_tuning",
    "radicle_spell_disease_info",
    "radicle_consumable_survival_info",
    "radicle_power_armor_race_info",
    "radicle_power_armor_piece_info",
    "radicle_dlc_settlement_classification",
    "radicle_speech_check_curve",
    "radicle_dialogue_speech_check_info",
    "radicle_surface_material_info",
    "radicle_surface_impact_result",
))


def discover_headers(include_dir):
    found = sorted(f"fo4/{path.name}" for path in (include_dir / "fo4").glob("c_api*.h"))
    missing = [header for header in HEADER_ORDER if header not in found]
    if missing:
        raise SystemExit(f"HEADER_ORDER names headers that are not on disk: {missing}")
    known = set(HEADER_ORDER)
    return HEADER_ORDER + [header for header in found if header not in known]

SCALARS = {
    "int8_t": "sbyte", "uint8_t": "byte", "int16_t": "short", "uint16_t": "ushort",
    "int": "int", "int32_t": "int", "uint32_t": "uint", "int64_t": "long", "uint64_t": "ulong",
    "size_t": "nuint", "float": "float", "double": "double", "char": "byte",
}


def strip_comments(text):
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def pascal(name):
    return "".join(part[:1].upper() + part[1:] for part in name.split("_") if part)


def type_name(c_name):
    return pascal(c_name[len("radicle_"):]) if c_name.startswith("radicle_") else pascal(c_name)


class Model:
    def __init__(self):
        self.enums = {}      # name -> [(member, value)]
        self.structs = {}    # name -> [(ctype, field, array_len)]
        self.opaque = set()
        self.functions = []  # (ret, name, [(ctype, pname, array_len)])
        self.order = []      # (kind, name) in header order
        self.struct_header = {}  # struct name -> header that declares it
        self.abi_major = None
        self.abi_minor = None
        self.headers = []


def parse(include_dir):
    model = Model()
    model.headers = discover_headers(include_dir)
    abi = {}
    for part in ("MAJOR", "MINOR"):
        found = re.search(rf"^#define\s+RADICLE_ABI_{part}\s+(\d+)u?\s*$", (include_dir / model.headers[0]).read_text(), flags=re.M)
        if found is None:
            raise SystemExit(f"{model.headers[0]} does not define RADICLE_ABI_{part}")
        abi[part] = int(found.group(1))
    model.abi_major, model.abi_minor = abi["MAJOR"], abi["MINOR"]
    for header in model.headers:
        text = strip_comments((include_dir / header).read_text())
        text = re.sub(r"^\s*#.*$", "", text, flags=re.M)
        text = text.replace('extern "C" {', "")
        for match in re.finditer(r"typedef\s+enum\s+(\w+)\s*\{(.*?)\}\s*(\w+)\s*;", text, flags=re.S):
            members = []
            for item in match.group(2).split(","):
                item = item.strip()
                if not item:
                    continue
                name, value = [part.strip() for part in item.split("=")]
                members.append((name, int(value, 0)))
            model.enums[match.group(1)] = members
            model.order.append(("enum", match.group(1)))
        for match in re.finditer(r"typedef\s+struct\s+(\w+)\s+(\w+)\s*;", text):
            model.opaque.add(match.group(1))
        for match in re.finditer(r"typedef\s+struct\s+(\w+)\s*\{(.*?)\}\s*(\w+)\s*;", text, flags=re.S):
            fields = []
            for decl in match.group(2).split(";"):
                decl = " ".join(decl.split())
                if not decl:
                    continue
                pointer = re.match(r".*\(\s*\*\s*(\w+)\s*\)\s*\(.*\)$", decl)
                if pointer:
                    fields.append(("__fnptr__", pointer.group(1), None))
                else:
                    fields.append(parse_decl(decl))
            model.structs[match.group(1)] = fields
            model.struct_header[match.group(1)] = header
            model.order.append(("struct", match.group(1)))
        for match in re.finditer(r"RADICLE_API\s+(.*?)\s*(radicle_\w+)\s*\((.*?)\)\s*;", text, flags=re.S):
            ret = " ".join(match.group(1).replace("*", " * ").split())
            params = []
            raw = " ".join(match.group(3).split())
            if raw and raw != "void":
                params = [parse_decl(p.strip()) for p in raw.split(",")]
            model.functions.append((ret, match.group(2), params))
    return model


def parse_decl(decl):
    array = None
    arr = re.match(r"(.*?)\s*\[(\d+)\]$", decl)
    if arr:
        decl, array = arr.group(1), int(arr.group(2))
    m = re.match(r"(.*?[\s\*])(\w+)$", decl)
    if not m:
        raise SystemExit(f"cannot parse declaration: {decl!r}")
    ctype = " ".join(m.group(1).replace("*", " * ").split())
    return ctype, m.group(2), array


def base_and_depth(ctype):
    parts = [p for p in ctype.split() if p != "const"]
    depth = parts.count("*")
    base = " ".join(p for p in parts if p != "*")
    return base, depth


def field_cs(model, ctype, name, array):
    cs_name = pascal(name)
    if ctype == "__fnptr__":
        return [f"public IntPtr {cs_name};"], [(name, None)]
    base, depth = base_and_depth(ctype)
    if depth > 0:
        cs_type = "IntPtr"
    elif base in SCALARS:
        cs_type = SCALARS[base]
    elif base in model.enums:
        cs_type = type_name(base)
    elif base in model.structs:
        cs_type = type_name(base)
    else:
        raise SystemExit(f"unmapped field type {ctype} {name}")
    if array is None:
        return [f"public {cs_type} {cs_name};"], [(name, None)]
    if depth == 0 and base in SCALARS:
        return [f"public fixed {cs_type} {cs_name}[{array}];"], [(name, None)]
    return ([f"public {cs_type} {cs_name}{i};" for i in range(array)],
            [(f"{name}[{i}]", None) for i in range(array)])


def param_cs(model, ctype, name, array):
    base, depth = base_and_depth(ctype)
    ident = "@" + name if name in ("object", "string", "base", "internal", "params", "out", "ref") else name
    if array is not None:
        return f"{SCALARS[base]}* {ident}"
    if depth == 0:
        if base in SCALARS:
            return f"{SCALARS[base]} {ident}"
        if base in model.enums or base in model.structs:
            return f"{type_name(base)} {ident}"
        raise SystemExit(f"unmapped parameter {ctype} {name}")
    if base == "char" and depth == 1 and "const" in ctype:
        return f"[MarshalUsing(typeof(Utf8NoNulMarshaler))] string? {ident}"
    if base in model.opaque or base == "char" or base == "void":
        return "IntPtr" + "*" * (depth - 1) + f" {ident}"
    if base in SCALARS or base in model.enums or base in model.structs:
        inner = SCALARS.get(base) or type_name(base)
        return inner + "*" * depth + f" {ident}"
    raise SystemExit(f"unmapped parameter {ctype} {name}")


def ret_cs(model, ret):
    base, depth = base_and_depth(ret)
    if depth:
        return "IntPtr"
    if base == "void":
        return "void"
    if base in model.enums:
        return type_name(base)
    return SCALARS[base]


def emit_cs(model):
    out = ["// <auto-generated> by Radicle/bindings/csharp/tools/generate_interop.py from fo4/c_api*.h; edits must go through the generator.",
           "#nullable enable",
           "using System;",
           "using System.Runtime.CompilerServices;",
           "using System.Runtime.InteropServices;",
           "using System.Runtime.InteropServices.Marshalling;",
           "",
           "namespace Radicle.Interop.Native;",
           ""]
    for kind, name in model.order:
        if kind == "enum":
            out.append(f"public enum {type_name(name)} : int")
            out.append("{")
            members = [m for m, _ in model.enums[name]]
            prefix = members[0][: members[0].rfind("_") + 1]
            while not all(m.startswith(prefix) for m in members):
                prefix = prefix[: prefix[:-1].rfind("_") + 1]
            for member, value in model.enums[name]:
                out.append(f"    {pascal(member[len(prefix):].lower())} = {value},")
            out.append("}")
            out.append("")
        else:
            out.append("[StructLayout(LayoutKind.Sequential)]")
            out.append(f"public unsafe struct {type_name(name)}")
            out.append("{")
            for ctype, field, array in model.structs[name]:
                for line in field_cs(model, ctype, field, array)[0]:
                    out.append("    " + line)
            out.append("}")
            out.append("")
    out.append("public static unsafe partial class RadicleNative")
    out.append("{")
    out.append('    public const string Library = "radicle";')
    out.append(f"    public const uint CompiledAbiMajor = {model.abi_major}u;")
    out.append(f"    public const uint CompiledAbiMinor = {model.abi_minor}u;")
    out.append("    public const uint CompiledAbiVersion = CompiledAbiMajor * 100000u + CompiledAbiMinor;")
    out.append("")
    for ret, name, params in model.functions:
        args = ", ".join(param_cs(model, *p) for p in params)
        out.append(f"    [LibraryImport(Library, EntryPoint = \"{name}\")]")
        out.append("    [UnmanagedCallConv(CallConvs = new[] { typeof(CallConvCdecl) })]")
        out.append(f"    public static partial {ret_cs(model, ret)} {pascal(name[len('radicle_'):])}({args});")
        out.append("")
    out.append("}")
    return "\n".join(out) + "\n"


def is_fx_struct(model, name):
    return model.struct_header[name] in FX_PROBE_HEADERS or name in FX_PROBE_STRUCTS


def probe_blocks(model, in_fx):
    blocks = []
    for kind, name in model.order:
        if kind != "struct" or is_fx_struct(model, name) != in_fx:
            continue
        cs = type_name(name)
        out = [f'  printf("{cs} %zu\\n", sizeof({name}));']
        for ctype, field, array in model.structs[name]:
            for c_member, _ in field_cs(model, ctype, field, array)[1]:
                cs_member = pascal(field) + (c_member[c_member.index("[") + 1:-1] if "[" in c_member else "")
                out.append(f'  printf("{cs}.{cs_member} %zu\\n", offsetof({name}, {c_member}));')
        blocks.append((cs, out))
    return blocks


def probe_lines(model, in_fx):
    return [line for _, lines in probe_blocks(model, in_fx) for line in lines]


def emit_probe(model):
    out = ["/* Generated by Radicle/bindings/csharp/tools/generate_interop.py from source:Radicle/include/fo4/c_api*.h; edits must go through the generator. */",
           *[f'#include "{header}"' for header in model.headers[2:] if header not in FX_PROBE_HEADERS],
           "#include <cstddef>",
           "#include <cstdio>",
           ""]
    blocks = probe_blocks(model, False)
    for cs, lines in blocks:
        out.append(f"static void probe_{cs}() {{")
        out.extend(lines)
        out.append("}")
    out.append("int main() {")
    out.extend(f"  probe_{cs}();" for cs, _ in blocks)
    out.append("  return 0;")
    out.append("}")
    return "\n".join(out) + "\n"


def emit_fx_probe(model):
    fx_headers = list(FX_PROBE_HEADERS)
    for kind, name in model.order:
        if kind == "struct" and is_fx_struct(model, name):
            header = model.struct_header[name]
            if header not in fx_headers:
                fx_headers.append(header)
    out = ["// clang-format off",
           "/* Generated by Radicle/bindings/csharp/tools/generate_interop.py from source:Radicle/include/fo4/c_api*.h; edits must go through the generator. */",
           *[f'#include "{header}"' for header in fx_headers],
           "#include <cstddef>",
           "#include <cstdio>",
           "",
           "namespace {",
           "struct FxLayouts {",
           "  FxLayouts() {"]
    out.extend(probe_lines(model, True))
    out.extend(["  }", "} const fx_layouts;", "}"])
    return "\n".join(out) + "\n"


def main():
    include_dir, cs_path, probe_path, fx_probe_path = map(Path, sys.argv[1:5])
    model = parse(include_dir)
    Path(cs_path).write_bytes(emit_cs(model).encode("utf-8"))
    Path(probe_path).write_bytes(emit_probe(model).encode("utf-8"))
    Path(fx_probe_path).write_bytes(emit_fx_probe(model).encode("utf-8"))


if __name__ == "__main__":
    main()
