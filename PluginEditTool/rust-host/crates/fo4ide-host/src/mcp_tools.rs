use serde_json::{json, Value};

#[derive(Debug, Clone)]
pub struct ToolDefinition {
    pub name: String,
    pub description: String,
    pub target: String,
    pub method: String,
    pub arg_order: Vec<String>,
    pub input_schema: Value,
}

impl ToolDefinition {
    pub fn to_mcp_json(&self) -> Value {
        json!({
            "name": self.name,
            "description": self.description,
            "inputSchema": self.input_schema,
        })
    }
}

pub(crate) fn all_domain_tools() -> Vec<ToolDefinition> {
    let mut tools = Vec::new();
    tools.extend(records_mcp_tools());
    tools.extend(inspection_tool_definitions());
    tools.extend(cell_tool_definitions());
    tools.extend(papyrus_tool_definitions());
    tools.extend(asset_tool_definitions());
    tools.extend(preview_tool_definitions());
    tools.extend(workspace_tool_definitions());
    tools.extend(diagnostics_tool_definitions());
    tools.extend(nexus_tool_definitions());
    tools.extend(script_tool_definitions());
    tools.extend(mod_project_tool_definitions());
    tools.extend(crate::image_tools_mcp::image_tool_definitions());
    tools.extend(crate::mcp_catalog::catalog_tools());
    tools.extend(weapon_tool_definitions());
    tools
}

fn weapon_tool_definitions() -> Vec<ToolDefinition> {
    let names = |list: &[&str]| list.iter().map(|name| name.to_string()).collect::<Vec<_>>();
    let inputs = json!({
        "weapon": {"type": "string", "description": "Reference weapon NIF"},
        "attachment": {"type": "string", "description": "The scope or new weapon NIF being aligned"},
        "skeleton": {"type": "string", "description": "Optional skeleton HKX, needed to pose with an animation"},
        "animation": {"type": "string", "description": "Optional animation HKX such as an aim down sights clip"},
        "body": {"type": "string", "description": "Optional skinned hands or body NIF for the clipping check"},
        "request": {"type": "object", "description": "mode is scope, fit, propose or clipping; offset is {translation:[x,y,z], rotation:[pitch,roll,yaw], scale}; optional time, connect_point, target, parts [{block,node}], match_length, copy_points, frames, tolerance, attach_bone, camera_bone"}
    });
    let mut inputs = inputs;
    inputs["base"] = json!({"type": "string", "description": "Optional full pose HKX that an additive animation is layered on"});
    inputs["sources"] = json!({"type": "object", "description": "data_dir, mo2_instance and profile, needed when animation or base is asset:<data path>"});
    let mut save = inputs.clone();
    save["output"] = json!({"type": "string", "description": "NIF to write, a new file inside a configured output root"});
    save["sourceHash"] = json!({"type": "string", "description": "Optional source value from the report; the save is refused if the attachment changed"});
    let sheet = json!({
        "weapon": inputs["weapon"],
        "attachment": inputs["attachment"],
        "request": {"type": "object", "description": "Optional offset {translation:[x,y,z], rotation:[pitch,roll,yaw], scale}, parts [{block,node}], copy_points, base_name and new_name; without an offset the new weapon is drawn where its file puts it"},
        "output": {"type": "string", "description": "Optional PNG to write, a new file inside a configured output root"}
    });
    vec![
        ToolDefinition {
            name: "find_weapon_animations".to_string(),
            description: "List the animation clips the race animation blocks give a weapon record; a path is used as asset:<path> in the weapon alignment tools".to_string(),
            target: "nif".to_string(),
            method: "WeaponClips".to_string(),
            arg_order: names(&["sources", "plugin", "weapon"]),
            input_schema: json!({
                "type": "object",
                "properties": {
                    "sources": {"type": "object", "description": "data_dir, or mo2_instance with profile"},
                    "plugin": {"type": "string", "description": "Plugin file name holding the weapon record or its master"},
                    "weapon": {"type": "string", "description": "Weapon editor ID"}
                },
                "required": ["sources", "plugin", "weapon"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "check_weapon_clipping".to_string(),
            description: "Run the clipping check of a fitted weapon against every animation clip a weapon record gets, in one call; returns counts and only the clips that overlap or fail. Each clip is posed separately, so narrow it with filter, for example _1stperson".to_string(),
            target: "nif".to_string(),
            method: "WeaponClippingBatch".to_string(),
            arg_order: names(&["weapon", "attachment", "skeleton", "body", "request", "sources", "plugin", "weaponEditorId", "filter", "base"]),
            input_schema: json!({
                "type": "object",
                "properties": {
                    "weapon": inputs["weapon"],
                    "attachment": inputs["attachment"],
                    "skeleton": {"type": "string", "description": "Skeleton HKX the clips are posed on"},
                    "body": inputs["body"],
                    "request": {"type": "object", "description": "offset, parts, match_length, copy_points, frames, tolerance, attach_bone, camera_bone; mode is set to clipping"},
                    "sources": {"type": "object", "description": "data_dir, or mo2_instance with profile"},
                    "plugin": {"type": "string", "description": "Plugin file name holding the weapon record or its master"},
                    "weaponEditorId": {"type": "string", "description": "Weapon editor ID"},
                    "filter": {"type": "string", "description": "Optional text a clip path must contain"},
                    "base": {"type": "string", "description": "Optional base pose used for every clip instead of the one picked from the data"}
                },
                "required": ["weapon", "attachment", "skeleton", "request", "sources", "plugin", "weaponEditorId"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "preview_weapon_alignment".to_string(),
            description: "Pose a scope or a new weapon against a reference weapon and its animation; returns placement matrices, part assignment, an alignment proposal or a clipping check".to_string(),
            target: "nif".to_string(),
            method: "WeaponReport".to_string(),
            arg_order: names(&["weapon", "attachment", "skeleton", "animation", "body", "request", "base", "sources"]),
            input_schema: json!({
                "type": "object",
                "properties": inputs,
                "required": ["weapon", "attachment", "request"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "render_weapon_contact_sheet".to_string(),
            description: "Draw one PNG comparing a fitted new weapon with its reference weapon from the side, top and front, in one frame and scale, with a colour per part and connect point and attach node markers".to_string(),
            target: "nif".to_string(),
            method: "WeaponSheet".to_string(),
            arg_order: names(&["weapon", "attachment", "request", "output"]),
            input_schema: json!({
                "type": "object",
                "properties": sheet,
                "required": ["weapon", "attachment"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "save_weapon_alignment".to_string(),
            description: "Write the aligned scope or fitted weapon NIF to a new file, never over an input; request mode is scope or fit".to_string(),
            target: "nif".to_string(),
            method: "WeaponSave".to_string(),
            arg_order: names(&["weapon", "attachment", "skeleton", "animation", "body", "request", "output", "sourceHash", "base", "sources"]),
            input_schema: json!({
                "type": "object",
                "properties": save,
                "required": ["weapon", "attachment", "request", "output"],
                "additionalProperties": false
            }),
        },
    ]
}

fn inspection_tool_definitions() -> Vec<ToolDefinition> {
    let tool = |name: &str, description: &str, method: &str, keys: &[&str], required: &[&str], properties: Value| {
        ToolDefinition {
            name: name.to_string(),
            description: description.to_string(),
            target: "plugin".to_string(),
            method: method.to_string(),
            arg_order: keys.iter().map(ToString::to_string).collect(),
            input_schema: json!({
                "type": "object",
                "properties": properties,
                "required": required,
                "additionalProperties": false
            }),
        }
    };
    let plugin = json!({"type": "string", "description": "Loaded plugin filename"});
    vec![
        tool(
            "check_runtime_hazards",
            "Scan a loaded plugin for record shapes the game mishandles at runtime: leveled lists over 255 entries or nesting themselves, location parent loops, script fragment blocks older than version 3, records that break a layout every vanilla record keeps, template self references, unknown alias story events, worn face parts without a Tri and looping fire sounds. Each row names what the rule rests on.",
            "RuntimeHazards",
            &["plugin"],
            &["plugin"],
            json!({"plugin": plugin.clone()}),
        ),
        tool(
            "explain_record",
            "Follow a record's references, attached scripts and asset paths, and say which of them exist.",
            "ExplainRecord",
            &["plugin", "record", "depth"],
            &["record"],
            json!({
                "plugin": {"type": "string", "description": "Optional plugin whose version to explain (default: the winner)"},
                "record": {"type": "string", "description": "FormKey (<hex_form_id>:<plugin.esm>) or EditorID"},
                "depth": {"type": "integer", "minimum": 1, "maximum": 4, "description": "Reference levels to follow (default 1)"}
            }),
        ),
        tool(
            "quest_status",
            "Report how each quest of a loaded plugin starts (start-game flag, SEQ entry, story manager) and which of its scripts, fragment functions or function bodies are missing or empty.",
            "QuestStatus",
            &["plugin", "quest"],
            &["plugin"],
            json!({
                "plugin": plugin,
                "quest": {"type": "string", "description": "Optional quest FormKey or EditorID"}
            }),
        ),
    ]
}

fn mod_project_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "export_plugin_yaml".to_string(),
            description: "Write a plugin as YAML source, one file per record, in <outputDir>/<Plugin>.fo4yaml. Point outputDir at a mod folder's source/ to add the plugin to that mod. The plugin is not changed.".to_string(),
            target: "plugin".to_string(),
            method: "ExportPluginYaml".to_string(),
            arg_order: vec!["plugin".to_string(), "outputDir".to_string(), "schemaLabels".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "plugin": {"type": "string", "description": "Plugin file name or path"},
                    "outputDir": {"type": "string", "description": "Folder that receives the source folder"},
                    "schemaLabels": {"type": "boolean", "description": "Add readable field labels to each record"}
                },
                "required": ["plugin", "outputDir"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "mod_project".to_string(),
            description: "Run one step on a mod folder (fo4mod.json, YAML plugin source in source/, loose assets in data/, Papyrus in scripts/). request.action is create, describe, build, compile, pack, deploy, undeploy or override. request.dryRun defaults to true and writes nothing; pass false to apply. create takes plugin and masters; deploy takes target (an absolute Data or mod folder) and does not replace files that another source put there. deploy with enable true also checks the deployed plugins in pluginsList (a plugins.txt; the profile one under MO2), and undeploy reverts that. override copies record (000800:Some.esm) from sourcePlugin into the YAML source of the patch named by plugin.".to_string(),
            target: "modProject".to_string(),
            method: "Run".to_string(),
            arg_order: vec!["request".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "request": {
                        "type": "object",
                        "properties": {
                            "action": {"type": "string", "enum": ["create", "describe", "build", "compile", "pack", "deploy", "undeploy", "override"]},
                            "root": {"type": "string", "description": "Absolute path of the mod folder"},
                            "dryRun": {"type": "boolean"},
                            "plugin": {"type": "string"},
                            "masters": {"type": "array", "items": {"type": "string"}},
                            "loose": {"type": "boolean"},
                            "target": {"type": "string"},
                            "enable": {"type": "boolean"},
                            "pluginsList": {"type": "string", "description": "Full path of plugins.txt"},
                            "sourcePlugin": {"type": "string", "description": "Plugin that holds the record to override"},
                            "record": {"type": "string", "description": "Form key of the record, such as 000800:Some.esm"}
                        },
                        "required": ["action", "root"]
                    }
                },
                "required": ["request"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "validate_plugin_source".to_string(),
            description: "Check the FormIDs and links of a .fo4yaml or .fo4txt plugin source folder against its masters".to_string(),
            target: "modProject".to_string(),
            method: "Validate".to_string(),
            arg_order: vec!["sourceDir".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": { "sourceDir": {"type": "string", "description": "Absolute path of the source folder"} },
                "required": ["sourceDir"],
                "additionalProperties": false
            }),
        },
    ]
}

fn script_tool_definitions() -> Vec<ToolDefinition> {
    vec![ToolDefinition {
        name: "run_script".to_string(),
        description: "Run a Lua script against the loaded plugins and return its summary and log. options keys: source (Lua text, required), name, targetPlugin (the plugin the script writes to), sourcePlugin (iterate its records through Process), formKeys, signatures, dryRun (default true; logs what would change and writes nothing), save (default false), maxWrites (default 10000), timeLimitSeconds (default 600). The API reference is the Lua scripting lesson in the app.".to_string(),
        target: "script".to_string(),
        method: "RunSync".to_string(),
        arg_order: vec!["options".to_string()],
        input_schema: json!({
            "type": "object",
            "properties": { "options": {"type": "object", "description": "Script run options"} },
            "required": ["options"],
            "additionalProperties": false
        }),
    }]
}

fn records_mcp_tools() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "search_records".to_string(),
            description: "Search records in the active Radicle load-order environment by text, signature, or limit".to_string(),
            target: "records".to_string(),
            method: "SearchRecords".to_string(),
            arg_order: vec!["query".to_string(), "signature".to_string(), "limit".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "query": {"type": "string", "description": "Free-text search query (EDID, display name, form ID, or field text)"},
                    "signature": {"type": "string", "description": "Optional comma-separated 4-character record signatures"},
                    "limit": {"type": "integer", "description": "Maximum number of matching records to return"}
                },
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "get_record_json".to_string(),
            description: "Export a decoded record as JSON from a loaded plugin".to_string(),
            target: "records".to_string(),
            method: "GetRecordJson".to_string(),
            arg_order: vec!["plugin".to_string(), "form_key".to_string(), "include_raw".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "plugin": {"type": "string", "description": "Loaded plugin filename holding the record"},
                    "form_key": {"type": "string", "description": "Canonical FormKey (<hex_form_id>:<plugin.esm>)"},
                    "include_raw": {"type": "boolean", "description": "Include raw subrecord payloads"}
                },
                "required": ["plugin", "form_key"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "scan_conflicts".to_string(),
            description: "Classify load-order conflicts across loaded plugins using Radicle".to_string(),
            target: "records".to_string(),
            method: "ScanConflicts".to_string(),
            arg_order: vec!["level".to_string(), "category".to_string(), "limit".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "level": {"type": "string", "description": "Optional conflict level filter: record, subrecord, or field"},
                    "category": {"type": "string", "description": "Optional conflict category filter"},
                    "limit": {"type": "integer", "description": "Optional maximum number of conflict rows to return"}
                },
                "additionalProperties": false
            }),
        },
    ]
}

fn cell_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "list_cells".to_string(),
            description: "List loaded CELL records separated by interior vs exterior flags".to_string(),
            target: "cell".to_string(),
            method: "ListCells".to_string(),
            arg_order: vec!["filter".to_string(), "query".to_string(), "limit".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "filter": {"type": "string", "enum": ["all", "interior", "exterior"]},
                    "query": {"type": "string", "description": "Optional search filter on editor ID, name, plugin, or grid"},
                    "limit": {"type": "integer", "description": "Maximum number of cells to return"}
                },
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "get_cell_info".to_string(),
            description: "Inspect detailed CELL metadata, flags, lighting, water, and exterior layout".to_string(),
            target: "cell".to_string(),
            method: "GetCellInfo".to_string(),
            arg_order: vec!["plugin".to_string(), "localId".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "plugin": {"type": "string", "description": "Owner plugin filename (e.g. <plugin.esm>)"},
                    "localId": {"type": ["integer", "string"], "description": "Local FormID as integer or hex string"}
                },
                "required": ["plugin", "localId"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "inspect_navmesh".to_string(),
            description: "Inspect navmesh geometry, triangle/vertex/edge counts, and door links for a CELL or NAVM".to_string(),
            target: "cell".to_string(),
            method: "InspectNavmesh".to_string(),
            arg_order: vec!["plugin".to_string(), "localId".to_string(), "mode".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "plugin": {"type": "string", "description": "Owner plugin filename"},
                    "localId": {"type": ["integer", "string"], "description": "CELL or NAVM local FormID"},
                    "mode": {"type": "string", "enum": ["cell", "navmesh"], "description": "Inspect all navmeshes for a cell (default) or a single NAVM record"}
                },
                "required": ["plugin", "localId"],
                "additionalProperties": false
            }),
        },
    ]
}

fn papyrus_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "list_quests".to_string(),
            description: "List QUST records from the active Radicle load-order environment".to_string(),
            target: "papyrus".to_string(),
            method: "ListQuests".to_string(),
            arg_order: vec!["filter".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "filter": {"type": "string", "description": "Optional substring filter on form key, editor ID, name, or plugin"}
                },
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "get_quest_structure".to_string(),
            description: "Inspect a quest's stages, objectives, and aliases via Radicle".to_string(),
            target: "papyrus".to_string(),
            method: "GetQuestStructure".to_string(),
            arg_order: vec!["form_key".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "form_key": {"type": "string", "description": "Canonical quest form key in <hex_form_id>:<plugin.esm> format"}
                },
                "required": ["form_key"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "compile_papyrus".to_string(),
            description: "Compile Papyrus (.psc) source via Radicle's native Papyrus compiler".to_string(),
            target: "papyrus".to_string(),
            method: "CompilePapyrusSource".to_string(),
            arg_order: vec![
                "source".to_string(),
                "file_name".to_string(),
                "imports".to_string(),
                "release".to_string(),
                "no_debug_info".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "source": {"type": "string", "description": "Papyrus source code"},
                    "file_name": {"type": "string", "description": "Optional virtual filename (default Scratch.psc)"},
                    "imports": {"type": "string", "description": "Optional ';'-separated import directories"},
                    "release": {"type": "boolean", "description": "Strip debug/beta-only blocks"},
                    "no_debug_info": {"type": "boolean", "description": "Omit debug info from compiled PEX"}
                },
                "required": ["source"],
                "additionalProperties": false
            }),
        },
    ]
}

fn asset_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "list_assets".to_string(),
            description: "List categorized loose files and BA2 archives across configured asset roots".to_string(),
            target: "assets".to_string(),
            method: "ListAssets".to_string(),
            arg_order: vec!["category".to_string(), "query".to_string(), "limit".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "category": {"type": "string", "description": "Optional category filter: all, nif, swf, textures, materials, audio, hkx, scripts, ba2, fomod, other"},
                    "query": {"type": "string", "description": "Optional substring search over asset name or relative path"},
                    "limit": {"type": "integer", "description": "Maximum number of asset entries to return"}
                },
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "inspect_asset".to_string(),
            description: "Inspect a NIF, HKX, Material (BGSM/BGEM), Audio, BA2, or FOMOD asset via Radicle".to_string(),
            target: "assets".to_string(),
            method: "InspectAsset".to_string(),
            arg_order: vec!["path".to_string(), "archivePath".to_string(), "filter".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "path": {"type": "string", "description": "Path to a loose asset, BA2 archive, FOMOD folder, or inner BA2 path"},
                    "archivePath": {"type": "string", "description": "Optional BA2 archive path when inspecting an inner archive entry"},
                    "filter": {"type": "string", "description": "Optional substring filter applied before capping BA2 archive entry listings"}
                },
                "required": ["path"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "extract_ba2_file".to_string(),
            description: "Safely extract a single file from a BA2 archive into a configured workspace/output root using Radicle path sanitization and write guard. Never replaces an existing file".to_string(),
            target: "assets".to_string(),
            method: "ExtractBa2File".to_string(),
            arg_order: vec![
                "archivePath".to_string(),
                "innerPath".to_string(),
                "outputDir".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "archivePath": {"type": "string", "description": "Path to the source BA2 archive"},
                    "innerPath": {"type": "string", "description": "Relative path inside the archive"},
                    "outputDir": {"type": "string", "description": "Destination directory inside a configured output/workspace root"}
                },
                "required": ["archivePath", "innerPath"],
                "additionalProperties": false
            }),
        },
    ]
}

fn preview_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "get_nif_preview_mesh".to_string(),
            description: "Extract decimated 3D NIF preview mesh vertices, normals, triangles, shapes, and bounds via Radicle".to_string(),
            target: "preview".to_string(),
            method: "GetNifPreviewMesh".to_string(),
            arg_order: vec!["path".to_string(), "archivePath".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "path": {"type": "string", "description": "Loose NIF path inside configured roots or inner BA2 path"},
                    "archivePath": {"type": "string", "description": "Optional BA2 archive path when previewing an archived NIF"}
                },
                "required": ["path"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "get_dds_preview_info".to_string(),
            description: "Decode a DDS texture via Radicle and return dimensions, DXGI format, mip count, and PNG preview size".to_string(),
            target: "preview".to_string(),
            method: "GetDdsPreviewInfo".to_string(),
            arg_order: vec!["path".to_string(), "archivePath".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "path": {"type": "string", "description": "Loose DDS path inside configured roots or inner BA2 path"},
                    "archivePath": {"type": "string", "description": "Optional BA2 archive path when previewing an archived DDS"}
                },
                "required": ["path"],
                "additionalProperties": false
            }),
        },
    ]
}

fn workspace_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "open_plugin".to_string(),
            description: "Open a mutable plugin in the live editing workspace with undo/redo history. Returns sessionId, which the cell write tools take".to_string(),
            target: "workspace".to_string(),
            method: "OpenPlugin".to_string(),
            arg_order: vec!["path".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": { "path": {"type": "string", "description": "Plugin path inside configured workspace roots"} },
                "required": ["path"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "edit_record_json".to_string(),
            description: "Apply a Radicle record JSON patch to an open mutable plugin in the live editing workspace (records undo snapshot first)".to_string(),
            target: "workspace".to_string(),
            method: "ApplyRecordJson".to_string(),
            arg_order: vec![
                "pluginPath".to_string(),
                "recordJson".to_string(),
                "formKey".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "pluginPath": {"type": "string", "description": "Path to an open plugin in the workspace"},
                    "recordJson": {"type": "string", "description": "UTF-8 JSON payload describing record fields to apply"},
                    "formKey": {"type": "string", "description": "Optional FormKey (<HEX>:<Plugin>) if not included inside recordJson"}
                },
                "required": ["pluginPath", "recordJson"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "undo_plugin_edit".to_string(),
            description: "Undo the most recent edit on an open workspace plugin".to_string(),
            target: "workspace".to_string(),
            method: "Undo".to_string(),
            arg_order: vec!["pluginPath".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "pluginPath": {"type": "string", "description": "Path to an open plugin in the workspace"}
                },
                "required": ["pluginPath"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "redo_plugin_edit".to_string(),
            description: "Redo the most recently undone edit on an open workspace plugin".to_string(),
            target: "workspace".to_string(),
            method: "Redo".to_string(),
            arg_order: vec!["pluginPath".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "pluginPath": {"type": "string", "description": "Path to an open plugin in the workspace"}
                },
                "required": ["pluginPath"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "save_plugin".to_string(),
            description: "Save an open workspace plugin to disk. Refused while the game/CK is running, inside the game Data folder, when the file changed on disk since it was opened, or when a localize left string tables that SaveStringTables has not written; MCP cannot skip these checks".to_string(),
            target: "workspace".to_string(),
            method: "SavePlugin".to_string(),
            arg_order: vec!["pluginPath".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "pluginPath": {"type": "string", "description": "Path to an open plugin in the workspace"}
                },
                "required": ["pluginPath"],
                "additionalProperties": false
            }),
        },
    ]
}

fn diagnostics_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "analyze_crash_report".to_string(),
            description: "Parse a Dump Diver JSON or Buffout 4 / Crash Logger text crash or freeze report, cross-reference loaded plugins and optional BA2 integrity checks, and return plain-English verdicts with confidence and evidence".to_string(),
            target: "diagnostics".to_string(),
            method: "AnalyzeCrashReport".to_string(),
            arg_order: vec!["report".to_string(), "checkBa2".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "report": {"type": "string", "description": "Raw crash/freeze report content (Dump Diver JSON or Buffout 4 / Crash Logger text) or a file path to a report"},
                    "checkBa2": {"type": "boolean", "description": "Also scan discovered BA2 archives in configured asset roots for truncation/EOF errors"}
                },
                "required": ["report"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "check_ba2_integrity".to_string(),
            description: "Scan BA2 archives for header/entry truncation past EOF (which causes Fallout 4 to hang or crash on load) via Radicle".to_string(),
            target: "diagnostics".to_string(),
            method: "CheckBa2Integrity".to_string(),
            arg_order: vec!["paths".to_string()],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "paths": {
                        "type": "array",
                        "items": {"type": "string"},
                        "description": "Optional list of BA2 archive paths to check (defaults to all .ba2 files in configured Data/MO2 roots)"
                    }
                },
                "additionalProperties": false
            }),
        },
    ]
}

fn nexus_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        ToolDefinition {
            name: "nexus_search_mods".to_string(),
            description: "Search mods for a Nexus game domain on the Nexus Mods public catalogue".to_string(),
            target: "nexus".to_string(),
            method: "SearchMods".to_string(),
            arg_order: vec![
                "query".to_string(),
                "gameDomain".to_string(),
                "limit".to_string(),
                "apiKey".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "query": {"type": "string", "description": "Mod name search query"},
                    "gameDomain": {"type": "string", "description": "Nexus game domain slug (required unless NEXUS_GAME_DOMAIN env var is set)"},
                    "limit": {"type": "integer", "description": "Maximum results to return (1-50, default 20)"},
                    "apiKey": {"type": "string", "description": "Optional Nexus API key"}
                },
                "required": ["query"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "nexus_get_mod_details".to_string(),
            description: "Fetch metadata and version details for a Nexus Mods mod ID".to_string(),
            target: "nexus".to_string(),
            method: "GetModDetails".to_string(),
            arg_order: vec![
                "modId".to_string(),
                "gameDomain".to_string(),
                "apiKey".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "modId": {"type": "integer", "description": "Numeric Nexus mod ID"},
                    "gameDomain": {"type": "string", "description": "Nexus game domain slug (required unless NEXUS_GAME_DOMAIN env var is set)"},
                    "apiKey": {"type": "string", "description": "Optional Nexus API key"}
                },
                "required": ["modId"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "nexus_get_mod_files".to_string(),
            description: "List downloadable files for a Nexus Mods mod ID (requires optional API key or NEXUS_API_KEY)".to_string(),
            target: "nexus".to_string(),
            method: "GetModFiles".to_string(),
            arg_order: vec![
                "modId".to_string(),
                "gameDomain".to_string(),
                "category".to_string(),
                "apiKey".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "modId": {"type": "integer", "description": "Numeric Nexus mod ID"},
                    "gameDomain": {"type": "string", "description": "Nexus game domain slug (required unless NEXUS_GAME_DOMAIN env var is set)"},
                    "category": {"type": "string", "description": "Optional category filter (e.g. MAIN, OPTIONAL, UPDATE)"},
                    "apiKey": {"type": "string", "description": "Optional Nexus API key"}
                },
                "required": ["modId"],
                "additionalProperties": false
            }),
        },
        ToolDefinition {
            name: "nexus_check_updates".to_string(),
            description: "Check a list of installed Nexus mod IDs and versions for available updates".to_string(),
            target: "nexus".to_string(),
            method: "CheckModUpdates".to_string(),
            arg_order: vec![
                "mods".to_string(),
                "gameDomain".to_string(),
                "apiKey".to_string(),
            ],
            input_schema: json!({
                "type": "object",
                "properties": {
                    "mods": {
                        "type": "array",
                        "description": "List of {modId, installedVersion, name?} entries (max 50)",
                        "items": {
                            "type": "object",
                            "properties": {
                                "modId": {"type": "integer"},
                                "installedVersion": {"type": "string"},
                                "name": {"type": "string"}
                            },
                            "required": ["modId"]
                        }
                    },
                    "gameDomain": {"type": "string", "description": "Nexus game domain slug (required unless NEXUS_GAME_DOMAIN env var is set)"},
                    "apiKey": {"type": "string", "description": "Optional Nexus API key"}
                },
                "required": ["mods"],
                "additionalProperties": false
            }),
        },
    ]
}
