# FO4IDE Native → Rust + Tauri v2 Migration Checklist (Completed)

> **Status: Cutover complete.** Legacy `PluginEditTool/native/` and `PluginEditTool/web/` have been retired and removed from the repository. FO4IDE now runs solely on standalone `radicle.dll` + `PluginEditTool/rust-host/` + `PluginEditTool/rust-host/frontend/`.

This document records the `radicle.dll` C ABI surface (`Radicle/include/fo4/c_api*.h`, ABI `7.696+`) that enabled retiring `PluginEditTool/native/` and `PluginEditTool/web/` so FO4IDE runs solely on:

- **Core engine:** `radicle.dll` (C++ / C ABI — single source of truth for all Fallout 4 binary formats, records, load order, assets, Papyrus, and validation).
- **Thin desktop waiter:** `PluginEditTool/rust-host/` (Rust + Tauri v2 native WebView2/WebKitGTK shell + loopback HTTP/RPC/SSE + stdio `--mcp` + OpenCode CLI/MCP setup).
- **UI:** `PluginEditTool/rust-host/frontend/` (ground-up React + TypeScript + Vite + Tailwind CSS frontend for Tauri v2, which replaced the retired `PluginEditTool/web/`).

## 1. Already Wired in `radicle-ffi` + `fo4ide-host`

| Area | Radicle C ABI Header | Exports Wired | Status |
|---|---|---|---|
| ABI handshake & errors | `c_api.h` | `radicle_abi_version`, `radicle_abi_major`, `radicle_abi_minor`, `radicle_last_error`, `radicle_free_bytes`, `radicle_free_string_array` | Wired |
| Plugin file I/O & metadata | `c_api.h` | `radicle_plugin_read_file`, `radicle_plugin_destroy`, `radicle_plugin_write_file`, `radicle_plugin_write_bytes`, `radicle_plugin_masters`, `radicle_plugin_add_master`, `radicle_plugin_set_author`, `radicle_plugin_set_description`, `radicle_plugin_set_master_flag`, `radicle_plugin_set_localized_flag`, `radicle_plugin_collect_form_keys`, `radicle_plugin_collect_form_links` | Wired |
| Load-order environment | `c_api_env.h` | `radicle_env_load`, `radicle_env_destroy`, `radicle_env_plugin_count`, `radicle_env_get_plugin_info`, `radicle_env_check_errors` | Wired |
| MO2 & Data load order | `c_api_loadorder.h` | `radicle_load_order_assemble`, `radicle_mo2_instance_read`, `radicle_mo2_plugin_paths`, `radicle_mo2_asset_roots` | Wired |
| Host waiter / IPC / MCP | Rust (`fo4ide-host` + `fo4ide-desktop`) | Loopback `/api/health`, `/rpc`, `/events` SSE, `gui-endpoint.json`, Tauri v2 commands, stdio `--mcp` + `--attach`, `settings` + OpenCode MCP setup | Wired |
| Live editing workspace & history | `c_api_cell_edit.h`, `c_api_record_json_import.h`, `c_api_pet_write.h`, `c_api_plugin_ops.h` | `radicle_plugin_history_*`, `radicle_plugin_apply_record_json`, `radicle_plugin_set_record_field`, `radicle_plugin_make_empty`, `radicle_plugin_clean_unused_masters` | Wired |
| 3D NIF/Cell viewport & DDS preview | `c_api_nif_mesh.h`, `c_api_dds.h`, `c_api_cell.h`, `c_api_navmesh.h` | `radicle_nif_mesh_*`, `radicle_dds_info`, `radicle_dds_decode_rgba`, `radicle_cell_*`, `radicle_navmesh_*` | Wired |

## 2. Existing Radicle C ABI Headers Ready to Bind Next in `radicle-ffi`

These already exist in `Radicle/include/fo4/` and only need thin `radicle-ffi` wrappers + RPC target dispatchers in `fo4ide-host`:

1. **Record browsing, search, and JSON import/export (`backend`, `records`, `appInterop.GetChildren`, `appInterop.OpenRecord`):**
   - `c_api_env.h`: `radicle_env_winner`, `radicle_env_versions`, `radicle_env_find_editor_id`, `radicle_env_winners_of`, `radicle_env_referenced_by`, `radicle_env_references_from`, `radicle_record_get_info`
   - `c_api_record_json.h` & `c_api_record_json_import.h`: record JSON serialization and round-trip edit import
   - `c_api_search.h`: cross-plugin record search
2. **Conflict analysis & maintenance (`backend`, `masters`, `appInterop.ScanConflicts`):**
   - `c_api_conflict.h`: override/conflict graph and field-level conflict classification
   - `c_api_itpo.h` & `c_api_maintenance.h` & `c_api_duplicate_formid.h`: ITM/ITPO cleaning, unused master removal, FormID renumbering
   - `c_api_pet_write.h`, `c_api_plugin_ops.h`, `c_api_authoring.h`, `c_api_patch.h`: record creation, copy-as-override, delta/merged patch generation
3. **Cell & Worldspace editing (`cell`, `lod`, `previs`):**
   - `c_api_cell.h`, `c_api_cell_edit.h`, `c_api_placed_create.h`, `c_api_terrain.h`, `c_api_navmesh.h`, `c_api_lod.h`, `c_api_previs.h`
4. **Assets, Meshes, Materials, Audio, SWF, HKX (`archive`, `nif`, `material`, `audio`, `hkx`, `swf`, `strings`):**
   - `c_api_nif.h`, `c_api_nif_mesh.h`, `c_api_nif_anim.h`, `c_api_nif_skin_tools.h`, `c_api_nif_particles.h`
   - `c_api_materials.h`, `c_api_material_file.h`, `c_api_dds.h`
   - `c_api_sound.h`, `c_api_hkx.h`, `c_api_hkx_behavior.h`, `c_api_swf.h`, `c_api_swf_as3.h`, `c_api_localization.h`
5. **Papyrus, Saves, Quests, Dialogue, Graph (`papyrus`, `save`, `graph`, `destructible`):**
   - `c_api_papyrus*.h`, `c_api_pex*.h`, `c_api_vmad.h`, `c_api_save.h`, `c_api_quest.h`, `c_api_dialogue.h`, `c_api_graph.h`, `c_api_destructible.h`

## 3. C ABI Gaps Resolved in `Radicle` Prior to Retiring `PluginEditTool/native/`

All 8 capabilities that previously lived in `PluginEditTool/native/src/` have been exported through `Radicle` C ABI headers and wired into `radicle-ffi` + `fo4ide-host`:

| Gap | Current Location in `PluginEditTool/native/` | Proposed Radicle C ABI Export |
|---|---|---|
| **Session-scoped mutable plugin workspace** | `src/plugin/RadiclePluginBackend.cpp` | `radicle_workspace_create`, `radicle_workspace_load_env`, `radicle_workspace_mark_dirty`, `radicle_workspace_list_pending`, `radicle_workspace_save_plugin`, `radicle_workspace_discard_plugin`, `radicle_workspace_destroy` |
| **BA2 archive reader + VFS asset index** | `src/archive/RadicleArchiveBackend.cpp`, `src/assets/DataAssetIndex.cpp` | `radicle_archive_open`, `radicle_archive_list`, `radicle_archive_extract`, `radicle_vfs_open_roots`, `radicle_vfs_read_asset`, `radicle_vfs_destroy` |
| **NIF → glTF 2.0 export & preview mesh packing** | `src/assets/NifGltfService.cpp`, `src/assets/NifRender.cpp` | `radicle_nif_to_glb(const uint8_t* nif, size_t len, radicle_vfs* vfs, uint8_t** out_glb, size_t* out_len)` |
| **DDS → PNG/RGBA texture decode for WebView** | `src/textures/TextureResolver.cpp` | `radicle_dds_to_rgba8(const uint8_t* dds, size_t len, uint32_t* w, uint32_t* h, uint8_t** out_rgba, size_t* out_len)` |
| **FOMOD XML installer parser & evaluator** | `src/fomod/` | `radicle_fomod_parse_json(const char* module_config_xml, char** out_json)` |
| **Audio transcode helpers (XWM/FUZ/LIP)** | `src/audio/` | `radicle_fuz_unpack`, `radicle_fuz_pack`, `radicle_lip_inspect_json` (ffmpeg stays an external CLI invoked by Rust) |
| **Cell undo/redo transaction log** | `src/plugin/ops/` | `radicle_workspace_undo`, `radicle_workspace_redo`, `radicle_workspace_history_json` |
| **Plugin tree lazy children (`GetChildren`)** | `src/app/AppInteropTarget.cpp` + backend | `radicle_env_tree_children_json(const radicle_env* env, const char* path, char** out_json)` |

## 4. Retirement Criteria for `PluginEditTool/native/` (Met)

All criteria for deleting `PluginEditTool/native/` and `PluginEditTool/web/` have been met:
1. All 8 C ABI gaps in Section 3 are exported by `radicle.dll` (and verified by `Radicle` C++ unit tests).
2. All core studio views (Home, Records, Cell & Navmesh, Assets & BA2, Papyrus & Quests, 3D NIF/Cell Viewport & DDS Preview, Live Editing Workspace, Settings & OpenCode MCP) are routed through `fo4ide-host` + `radicle-ffi`.
3. `fo4ide-desktop` (Tauri v2) and `PluginEditTool/rust-host/frontend/` pass build, lint, unit, and smoke verification, including `--mcp --attach` and OpenCode CLI/MCP setup.

> **Deferred specialized mutations:** Legacy C++-only specialized authoring endpoints (placed-reference editing, scene/ESL/copy-as-override operations, and quest stage/alias/objective/fragment authoring) were intentionally retired along with `PluginEditTool/native/`. Their underlying Fallout 4 domain logic lives in `Radicle` (`c_api_placed_create.h`, `c_api_authoring.h`, `c_api_quest.h`) and can be exposed via thin `fo4ide-host` RPC wrappers in follow-up PRs without reviving the C++ host.

## 5. Cutover Checklist — Completed

All cutover items are complete and legacy `PluginEditTool/native/` and `PluginEditTool/web/` have been removed:

- [x] `PluginEditTool/rust-host/frontend/` builds cleanly (`npm run build`), passes ESLint (`npm run lint`), and passes Vitest (`npm test`).
- [x] `crates/fo4ide-desktop/tauri.conf.json` points `frontendDist` to `../../frontend/dist` and `devUrl` to `http://localhost:5173`.
- [x] Core wired studio views implemented in `rust-host/frontend`: Home, Records (`list_plugins` + `check_for_errors`), Settings & OpenCode (CLI sign-in check, model picker, one-click MCP install, copy `opencode.json`), `Ctrl+K` QuickSearch, and 4-step Onboarding Wizard with auto-advance on folder load.
- [x] `Cell & Navmesh` view wired to live Radicle cell & navmesh RPC (`c_api_cell.h`, `c_api_navmesh.h`) — PR #2313.
- [x] `Assets` view wired to live Radicle archive, policy, NIF, HKX, Material, Audio & FOMOD RPC (`c_api_archive_ops.h`, `c_api_policy.h`, `c_api_nif.h`, `c_api_hkx.h`, `c_api_material_file.h`, `c_api_sound.h`, `c_api_fomod.h`) — PR #2312.
- [x] `Papyrus & Quests` view wired to live Radicle Papyrus & Quest RPC (`c_api_papyrus_compiler.h`, `c_api_pex.h`, `c_api_quest.h`, `c_api_dialogue.h`) — PR #2311.
- [x] `3D NIF/Cell Viewport` & `DDS-to-PNG Texture Preview` wired to live Radicle mesh/DDS RPC (`c_api_nif_mesh.h`, `c_api_dds.h`) — PR #2314.
- [x] `Live Editing Workspace` (record JSON apply, field edits, transactional undo/redo history, save round-trip with write guard, TopBar dirty indicator) wired to Radicle C ABI — PR #2315.
- [x] All Section 3 capabilities wired through Radicle C ABI (`radicle-ffi` + `fo4ide-host`).
- [x] Core studio workflows (live record editing, 3D NIF/Cell viewport, BA2 extraction, and Papyrus compile/save round-trips) are live in `rust-host/frontend`.
- [x] CI workflows and release packaging build `fo4ide-desktop` from `PluginEditTool/rust-host/frontend/dist` with zero references to `PluginEditTool/native/` or `PluginEditTool/web/` — PR #2316.
- [x] Legacy `PluginEditTool/native/` and `PluginEditTool/web/` retired and deleted in final Wave 4C-2 cutover PR.
