# FO4IDE as an MCP server

`fo4ide-host.exe --mcp` opens no window and speaks line-delimited JSON-RPC (MCP protocol 2024-11-05, server
name `fo4editor`) on stdin and stdout. Radicle, the plugin library shipped with FO4IDE, reads and writes the
plugins. `tools/list` returns every tool with its description and argument schema, and is the reference.

## Wiring it up

Clients that read `.mcp.json`:

```json
{
  "mcpServers": {
    "fo4editor": {
      "type": "stdio",
      "command": "C:\\Tools\\FO4RecordEditor\\fo4ide-host.exe",
      "args": ["--mcp"]
    }
  }
}
```

OpenCode (`opencode.json`):

```json
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "fo4editor": {
      "type": "local",
      "command": ["C:\\Tools\\FO4RecordEditor\\fo4ide-host.exe", "--mcp"],
      "enabled": true,
      "timeout": 360000
    }
  }
}
```

| Argument | What it does |
|---|---|
| `--mcp` | Serve MCP on stdin and stdout. |
| `--attach` or `--attach=<port>` | Forward every call to a running editor instead of loading a second copy. `--attach=<port>` needs `--token`. |
| `--token <value>` | The running editor's access token, 32 lowercase hex characters. |
| `--config-dir <dir>` | Settings folder to use. |
| `--radicle-dll <path>` | Radicle library to load (also `RADICLE_DLL_PATH`). |
| `--allow-direct-saves` | Allow editing and saving plugins inside the game Data folder. |

`--attach` needs a running `fo4ide-host`, or `fo4ide-desktop --enable-loopback`; the process exits with the
reason when it finds none.

Settings are shared with the editor: `%APPDATA%\FO4RecordEditor\settings.json` (on Linux
`$XDG_CONFIG_HOME/FO4RecordEditor/settings.json`). Set the Data folder or MO2 instance there first.

## Loading plugins

The server starts with no load order. `load_environment` or `reload_mo2_profile` loads the configured one;
`open_plugin` opens one plugin for editing and returns its `sessionId`. A failed call is a tool error
(`isError: true`) whose text is `ErrorType: message`.

## Write safety

- Record and cell edits stay in the open plugin until `save_plugin`; `discard_plugin` drops them. Some tools
  write files themselves, for example `create_plugin` and `set_record_flag_bits`.
- A failed save keeps the unsaved edits, and the next successful save writes them.
- A plugin that changed on disk after it was opened is not overwritten (`PluginChangedOnDisk`).
- Official and Creation Club plugins are read-only. Plugins inside the game Data folder are read-only unless
  the host was started with `--allow-direct-saves` (`PluginReadOnly`).
- A plugin outside the configured folders is refused (`PathNotAllowed`).

### Cell writes need a `sessionId`

Every tool that writes cells through `patch_plugin` also takes `sessionId`.

1. Call `open_plugin` for the patch plugin and keep the `sessionId` in its reply.
2. Pass that number to each cell write. Replies to these writes repeat it.
3. A plugin that was discarded or reopened since, or a restarted host, has a new number, and a write with the
   old one is refused with `SessionChanged`. Read what the edit was built from again, then call `open_plugin`.

A write without `sessionId` is refused with `InvalidArgument`. `import_world_heightmap` needs it only with
`apply: true`, and `import_settlement_blueprint` only with `dry_run: false`.

## Tools

### Host and settings

`get_health`, `list_plugins`, `get_mo2_status`, `get_settings`, `get_opencode_mcp_config`, `write_opencode_mcp_config`, `scan_broken_refs`

### Search, inspect, open and save, scripts, crash logs, Nexus

`run_script`, `search_records`, `get_record_json`, `scan_conflicts`, `list_cells`, `get_cell_info`, `inspect_navmesh`, `list_quests`, `get_quest_structure`, `compile_papyrus`, `list_assets`, `inspect_asset`, `extract_ba2_file`, `get_nif_preview_mesh`, `get_dds_preview_info`, `open_plugin`, `edit_record_json`, `undo_plugin_edit`, `redo_plugin_edit`, `save_plugin`, `analyze_crash_report`, `check_ba2_integrity`, `nexus_search_mods`, `nexus_get_mod_details`, `nexus_get_mod_files`, `nexus_check_updates`

### Load-order queries, record checks and flags

`get_record_type_index`, `get_record_details`, `get_containment_path`, `get_record_plugin_matrix`, `get_conflicts`, `get_active_plugins`, `get_load_order_summary`, `get_editable_plugins`, `resolve_form_key_labels`, `compare_plugin_to`, `find_text`, `describe_element`, `get_terminal_entries`, `set_terminal_entries`, `get_material_swap`, `set_material_swap`, `get_referenced_by`, `resolve_editorid`, `get_record_flags`, `set_record_flag_bits`, `set_vwd_from_meshes`, `get_problems`, `get_dependencies`, `get_history`, `get_use_info`, `check_for_errors`, `find_unreachable`, `check_circular_leveled_lists`, `scan_load_order_health`, `check_esl_eligibility`, `find_identical_to_previous_override`, `analyze_crash_log`

### New records and typed record editors

`create_plugin`, `create_record`, `create_placed_object`, `get_record`, `get_conflict_matrix`, `list_record_types`, `list_records`, `list_records_summary`, `list_plugin_worklist`, `discard_plugin`, `list_masters`, `add_master`, `add_masters`, `set_furniture_markers`, `set_message_buttons`, `get_npc`, `edit_npc_entries`, `get_faction`, `edit_faction_entries`, `get_leveled_list`, `set_leveled_list_settings`, `edit_leveled_list_entry`, `get_weapon_damage_types`, `get_magic_effects`, `add_magic_effect`, `set_magic_effect`, `remove_magic_effect`, `get_perk_effects`

### Elements, overrides, cleaning, patching and merging

`add_list_item`, `delete_record`, `insert_formlink_list_element`, `remove_formlink_list_element`, `add_element`, `remove_element`, `clear_element`, `reset_element`, `move_element`, `change_element_member`, `copy_element_to_selected`, `remove_element_from_selected`, `copy_as_override`, `deep_copy_as_override`, `copy_as_override_many`, `copy_as_new_record`, `copy_as_disabled_override`, `copy_as_wrapper`, `resolve_conflict`, `change_referencing_records`, `batch_change_referencing_records`, `renumber_form_id`, `compact_to_esl`, `clean_unused_masters`, `clean_plugin`, `remove_identical_to_master`, `clean_plugins_batch`, `close_plugin`, `reorder`, `set_light`, `set_master_flag`, `clean_unused`, `set_localized_flag`, `update_onam`, `mark_plugin_modified`, `renumber_plugin_form_ids`, `inject_forms_into_master`, `create_seq_file`, `plugin_export_text`, `plugin_import_text`, `flag_esl_batch`, `create_merged_patch`, `create_list_merge_patch`, `create_full_merged_patch`, `merge_plugins`, `create_delta_patch`, `build_sorter_patch`, `loot_cleaning_report`, `patch_rules_preview`, `patch_rules_apply`, `patcher_ini_validate`, `patcher_ini_preview`, `merge_innr`, `export_innr`, `import_innr`, `get_mod_groups`, `set_mod_groups`, `import_mod_groups`, `update_mod_group_crcs`

### Quests, dialogue, scenes, conditions and script fragments

`get_quest_stages`, `get_quest_objectives`, `get_quest_aliases`, `get_scripts`, `set_quest_stages`, `set_quest_objectives`, `set_quest_aliases`, `create_dialogue_branch`, `create_dialogue_topic`, `set_dialogue_branch_start`, `create_info`, `set_info`, `remove_info`, `create_scene`, `set_scene`, `add_scene_phase`, `set_scene_phase`, `remove_scene_phase`, `move_scene_phase`, `add_scene_actor`, `set_scene_actor`, `remove_scene_actor`, `add_scene_action`, `set_scene_action`, `remove_scene_action`, `move_scene_action`, `get_conditions_at`, `set_conditions_at`, `get_condition_functions`, `get_condition_run_on_types`, `get_condition_function_params`, `check_quest`, `get_quest_script`, `get_quest_fragments`, `get_dialogue`, `get_scene`, `get_package_procedure`, `get_package_fragments`, `set_quest_fragment`, `set_info_fragment_code`, `set_scene_fragment_code`, `set_package_fragment_code`, `set_terminal_fragment_code`, `set_perk_fragment_code`, `get_voice_path`

### Cells, worlds, placed references, terrain and navmeshes

`get_geometry_batch`, `get_geometry_batch_progress`, `get_texture`, `list_base_objects`, `get_placed_references`, `get_placed_references_at_grid`, `get_cell_properties`, `resolve_worldspace`, `resolve_worldspace_id`, `search_cells`, `search_worldspaces`, `get_reference_details`, `get_reference_relations`, `get_navmesh_info`, `get_navmesh_vertices`, `get_navmesh_triangles`, `get_navmesh_links`, `check_navmesh`, `audit_navmesh`, `get_cell_land`, `get_world_properties`, `plan_cell_cleanup`, `cleanup_cell`, `export_world_heightmap`, `import_world_heightmap`, `set_placed_reference_transform`, `edit_placed_reference`, `duplicate_placed_reference`, `delete_placed_reference`, `set_placed_references_persistent`, `set_cell_properties`, `set_cell_land`, `move_cell_to_grid`, `set_world_properties`, `paste_placed_references`, `undo_cell_edit`, `place_reference`, `place_references`, `create_navmesh`, `set_navmesh_geometry`, `generate_navmesh`, `finalize_navmesh`, `find_navmesh_cover`, `set_navmesh_cover`, `drop_navmesh_to_ground`, `sink_navmesh`, `delete_navmesh`, `redo_cell_edit`, `get_cell_edit_history`, `import_settlement_blueprint`, `create_interior_cell`, `duplicate_interior_cell`, `create_worldspace`, `delete_cell`

### Strings, translation, Papyrus, graphs, archives, FOMOD and load order

`strings_list_tables`, `strings_get`, `strings_lookup`, `strings_set`, `strings_add`, `strings_remove`, `strings_import`, `strings_export`, `strings_save`, `strings_discard`, `strings_localize`, `strings_delocalize`, `translation_collect`, `translation_apply`, `translation_dictionary_build`, `script_analyze`, `script_symbol_at`, `script_complete`, `script_signature_help`, `script_check_text`, `script_references`, `script_rename`, `script_workspace_symbols`, `script_read_script`, `script_write_script`, `script_find_text`, `papyrus_check`, `decompile_papyrus`, `papyrus_function_lookup`, `papyrus_script_info`, `load_environment`, `get_tree_children`, `reload_mo2_profile`, `archive_list`, `archive_info`, `archive_compare`, `archive_find_identical`, `scan_textures`, `list_folder_files`, `archive_extract_selected`, `archive_extract_all`, `archive_pack`, `archive_edit`, `analyze_papyrus_log`, `papyrus_script_shadows`, `graph_core_palette`, `graph_search_palette`, `graph_node_signature`, `graph_validate`, `graph_compile_to_source`, `graph_compile_to_pex`, `graph_load`, `load_script`, `graph_save`, `fomod_read`, `fomod_validate`, `fomod_write`

## Plugin check without an editor

```
fo4ide-host.exe --check <plugin.esp> [--contract <json>] [--json] [--strict] [--scripts <dir>] [--data <dir>] [--plugins <plugins.txt>]
```

Exit status is **0** when clean, **1** when there are errors and **2** when the check could not run. `--strict`
also fails on warnings. The masters are read from the Data folder or the plugin's own folder; `--data` or
`--plugins` checks against that load order instead. Compiled scripts are searched in `--scripts`, or else in a
`Scripts` folder beside the plugin; a script packed in a BA2 archive is not searched.

| Code | Severity | Meaning |
|---|---|---|
| `DUPLICATE_FORM_ID` | error | Two records share a FormID; only one can win. |
| `FORM_ID_MASTER_OUT_OF_RANGE` | error | A FormID's index byte names a plugin past the declared masters. |
| `HEDR_RECORD_COUNT_MISMATCH` | warning | HEDR `numRecords`, as a save would store it, differs from the number of records and groups the plugin holds. A save that adds or removes a record rewrites it. |
| `HEDR_NEXT_OBJECT_ID` | error | HEDR `nextObjectId` is not above the highest own local FormID, so a new record would collide. |
| `MASTER_MISSING` | error | A declared master is not in the active profile. |
| `MASTER_ORDER` | error | A declared master loads after the plugin that declares it. |
| `REQUIRED_SUBRECORD_MISSING` | error | A record type lacks a subrecord it requires (for example SPEL without `SPIT`, QUST without `DNAM`). |
| `EFFECT_LIST_EMPTY` | warning | SPEL, ALCH, ENCH or INGR has no magic effects, so using it does nothing. |
| `EFFECT_LIST_UNREADABLE` | warning | The effect list could not be decoded, so the check could not finish. |
| `QUEST_SCRIPT_NOT_START_ENABLED` | info | A QUST carries a VMAD script but Start Game Enabled (`DNAM` bit 0) is clear, so the quest does not start on game load. `SetStage` or `Start()` can still start it. |
| `QUEST_START_GAME_UNKNOWN` | warning | QUST `DNAM` is missing or too short to read the flag. |
| `SCRIPT_MISSING` | warning | A VMAD script has no compiled `.pex` in the scripts folders searched. The script may be packed in a BA2 archive, which is not searched. |
| `SCRIPT_UNREADABLE` | error | The `.pex` exists but could not be decoded. |
| `SCRIPT_OBJECT_MISSING` | error | The `.pex` does not define the script object the VMAD names. |
| `SCRIPT_PROPERTY_MISSING` | error | A VMAD property is not declared by the `.pex` or by any parent script it extends. |
| `SCRIPT_PARENT_MISSING` | warning | A VMAD property is not declared by the script, and a non-native parent script has no readable `.pex`, so the property may be inherited. Native Papyrus parents such as `Quest` end the chain and give `SCRIPT_PROPERTY_MISSING`. |
| `SCRIPT_PROPERTY_TYPE_MISMATCH` | error | The VMAD property and the `.pex` disagree about the type. |
| `SCRIPT_PROPERTY_UNBOUND` | warning | An object property binds neither a form nor an alias, or an object array has an element that is `None`. The script sees `None`, which is valid. |
| `VMAD_UNREADABLE` | warning | The VMAD could not be decoded past some point. |
| `CONTRACT_RECORD_MISSING` | error | A contract names a record the plugin does not define. |
| `CONTRACT_RECORD_TYPE_MISMATCH` | error | A contract names a record of a different type. |
| `CONTRACT_EDITOR_ID_MISMATCH` | error | A contract names a different editor ID. |
| `CONTRACT_GLOB_TYPE_MISMATCH` | error | A GLOB's `FNAM` type differs from the contract. |
| `CONTRACT_VMAD_BINDING_MISSING` | error | A contract's script, property or property binding is absent. |
| `CONTRACT_REQUIRED_FIELD_UNSET` | error | A contract-required subrecord is missing or empty. |
| `CONTRACT_FIELD_UNSUPPORTED` | error | A contract's `requiredFields` entry is not a 4-character subrecord signature, such as a field path. It was not checked. |
| `MASTER_CHECK_SKIPPED` | info | No profile was supplied, so master presence and order were not checked. |
| `SCRIPT_CHECK_SKIPPED` | info | No script directory was resolvable, so scripts were not compared with `.pex`. |
| `MASTER_ORDER_UNCHECKED` | info | The plugin itself is not in the active profile, so its position was not compared. |
| `PLUGIN_INPUT_MISSING` | error | No plugin was supplied to the validator. |


`--contract` names a JSON file that pins a project's own expectations. Every list is optional.

```json
{
  "records": [{"formKey": "00080D:RadSurvival.esp", "type": "SPEL"}],
  "globals": [{"editorId": "RadSurvival_Risk", "type": "Float"}],
  "vmad": [{
    "record": "000800:RadSurvival.esp",
    "script": "RadSurvivalQuest",
    "properties": [{"name": "RadSurvival_Hunger", "formKey": "000801:RadSurvival.esp"}]
  }],
  "requiredFields": [{"editorId": "RadSurvivalQuest", "field": "DNAM"}]
}
```

A record may be named by `formKey`, by `editorId` or by both, which must then agree. A `formKey` is the
record's own FormKey as every other tool writes it: the six-digit local ID, a colon and the owning plugin, with
no load-order byte in front. A `vmad` entry names its record by `record`, a FormKey, and a property's `formKey`
is the form the property must bind. `globals` types are
`short`, `long`, `float` and `boolean`. `requiredFields` takes a 4-character subrecord signature such as `DESC`
and requires it to be present and non-empty. A field path such as `EYES\Full` is refused with
`CONTRACT_FIELD_UNSUPPORTED` rather than checked.
