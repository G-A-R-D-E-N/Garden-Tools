//! Debug tools: the tool list the panel shows.

use serde_json::{json, Value};

pub(crate) const WRITES: u8 = 1;
pub(crate) const EXPENSIVE: u8 = 2;
pub(crate) const CANCELLABLE: u8 = 4;
pub(crate) const IN_GAME: u8 = 8;

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum How {
    Context,
    /// A host RPC call judged by Radicle.
    Host,
    /// An asset check inside Radicle.
    Asset,
    /// A plugin round trip or the previs baseline inside Radicle.
    Plugin,
    /// A check inside Radicle on the loaded environment.
    Environment,
}

pub(crate) struct Param {
    pub name: &'static str,
    label: &'static str,
    kind: &'static str,
    pub required: bool,
}

pub(crate) struct Tool {
    pub id: &'static str,
    group: &'static str,
    pub title: &'static str,
    description: &'static str,
    pub evidence: &'static [&'static str],
    pub params: &'static [Param],
    pub flags: u8,
    pub how: How,
}

impl Tool {
    pub fn has(&self, flag: u8) -> bool {
        self.flags & flag != 0
    }
}

const fn param(name: &'static str, label: &'static str, kind: &'static str) -> Param {
    Param { name, label, kind, required: true }
}

const fn optional(name: &'static str, label: &'static str) -> Param {
    Param { name, label, kind: "text", required: false }
}

const PLUGIN: Param = param("plugin", "Plugin file name", "plugin");
const CELL: Param = param("cell", "Cell form key", "text");
const WORLD: Param = param("world", "Worldspace name", "text");
const LEDGER: Param = optional("ledger", "Ledger text (optional)");

const STRUCTURAL: &[&str] = &["structural"];
const REAL: &[&str] = &["real-game-data"];
const BOTH: &[&str] = &["structural", "real-game-data"];

const GROUPS: [(&str, &str); 5] = [
    ("environment", "Environment"),
    ("plugins", "Plugins"),
    ("assets", "Assets"),
    ("previs", "Previs"),
    ("lod", "LOD"),
];

macro_rules! tool {
    ($id:literal, $group:literal, $title:literal, $evidence:expr, $params:expr, $flags:expr, $how:expr, $description:literal) => {
        Tool {
            id: $id,
            group: $group,
            title: $title,
            description: $description,
            evidence: $evidence,
            params: $params,
            flags: $flags,
            how: $how,
        }
    };
}

pub(crate) const TOOLS: &[Tool] = &[
    tool!("env.context", "environment", "Environment, versions and load order", BOTH, &[], 0, How::Context,
        "Shows the versions, Data folder, MO2 profile and load order the tools will use. No scan."),
    tool!("env.assetPrecedence", "environment", "Which provider wins an asset path", REAL,
        &[param("asset", "Asset path (Data relative)", "asset")], 0, How::Host,
        "Lists every loose root and archive that supplies a path and which one FO4IDE puts first."),
    tool!("plugin.validate", "plugins", "Plugin structural validation", BOTH, &[PLUGIN], 0,
        How::Environment, "Runs the structural validator on a loaded plugin."),
    tool!("plugin.checkErrors", "plugins", "Plugin cross-record error check", STRUCTURAL, &[PLUGIN], 0,
        How::Host, "Runs the link and record error check on a loaded plugin."),
    tool!("plugin.roundtrip", "plugins", "Plugin write round trip", BOTH, &[PLUGIN], WRITES | EXPENSIVE,
        How::Plugin,
        "Rebuilds a plugin from its parsed structure and compares the bytes. Writes only a fresh folder inside the output folder you choose."),
    tool!("assets.audit", "assets", "Asset references of a plugin", REAL, &[PLUGIN], EXPENSIVE,
        How::Environment,
        "Counts the assets a plugin references and lists the first missing ones."),
    tool!("nif.verify", "assets", "NIF verify checks", BOTH, &[param("asset", "NIF path (Data relative)", "asset")], 0,
        How::Host, "Runs the NIF verify checks on the winning loose copy of an asset."),
    tool!("nif.roundtrip", "assets", "NIF parse and write round trip", BOTH,
        &[param("asset", "NIF path (Data relative)", "asset")], 0, How::Asset,
        "Reads a shipped NIF, rewrites it in memory and compares the bytes. Writes nothing."),
    tool!("previs.scan", "previs", "Previs scan of the load order", BOTH, &[], EXPENSIVE | IN_GAME,
        How::Host, "Finds broken and outdated previs cells in the saved load order."),
    tool!("previs.plan", "previs", "Previs precombine plan", BOTH, &[PLUGIN, CELL], IN_GAME,
        How::Environment, "Computes the precombine plan for one cell without writing."),
    tool!("previs.dryRunGenerate", "previs", "Previs generate dry run", BOTH, &[PLUGIN, CELL], EXPENSIVE | IN_GAME,
        How::Environment, "Runs the previs generator with apply off and reports what it would write."),
    tool!("lod.worlds", "lod", "LOD worldspaces", BOTH, &[], IN_GAME, How::Host,
        "Lists the worldspaces the LOD generator can use."),
    tool!("lod.plan", "lod", "LOD rebake plan", BOTH, &[LEDGER], IN_GAME, How::Host,
        "Plans which LOD tiles need a rebake. Read only."),
    tool!("lod.dryRunGenerate", "lod", "LOD generate dry run for one world", BOTH, &[WORLD, LEDGER],
        EXPENSIVE | CANCELLABLE | IN_GAME, How::Host,
        "Plans one world's LOD tiles with apply off. Can be cancelled."),
    tool!("lod.verifyWorld", "lod", "LOD tile verification for one world", BOTH, &[WORLD, LEDGER],
        EXPENSIVE | IN_GAME, How::Host,
        "Checks one world's LOD tiles against a ledger."),
    tool!("nif.corpusRoundtrip", "assets", "NIF round trip over a folder", BOTH,
        &[optional("prefix", "Folder prefix (default meshes/)"), optional("limit", "How many NIFs (default 200, or all)")],
        EXPENSIVE | CANCELLABLE, How::Asset,
        "Reads the winning NIFs under a folder, rewrites each in memory and compares the bytes. Checks an even sample of 200 unless limit is a number or all. Writes nothing. Can be cancelled."),
    tool!("dds.inspect", "assets", "DDS header and format check", BOTH,
        &[param("asset", "DDS path (Data relative)", "asset")], 0, How::Asset,
        "Reads a texture, checks the header, the byte size and the mip count and decodes the first mip when the format is supported. Writes nothing."),
    tool!("pex.inspect", "assets", "Compiled script (PEX) check", BOTH,
        &[param("asset", "PEX path (Data relative)", "asset")], 0, How::Asset,
        "Parses a compiled script, lists its objects and rewrites it in memory to compare the bytes. Writes nothing."),
    tool!("strings.inspect", "assets", "String table file check", BOTH,
        &[param("asset", "String table path (Data relative)", "asset")], 0, How::Asset,
        "Parses a .strings, .dlstrings or .ilstrings file strictly and checks that a rewrite reads back the same. Writes nothing."),
    tool!("audio.inspect", "assets", "Sound file decode check", BOTH,
        &[param("asset", "Sound path (Data relative)", "asset")], 0, How::Asset,
        "Decodes a WAV, XWM or FUZ sound in memory and checks the PCM it yields. Writes nothing."),
    tool!("strings.pluginTables", "plugins", "Plugin string tables", BOTH, &[PLUGIN], 0,
        How::Host,
        "Lists the string tables the IDE finds for a loaded plugin (language en) and flags missing, pending or unreadable ones."),
    tool!("plugin.textRoundtrip", "plugins", "Plugin text export and re-import", BOTH, &[PLUGIN], WRITES | EXPENSIVE,
        How::Plugin,
        "Exports a plugin to text, imports it back and compares the rebuilt bytes. Writes only folders inside a fresh folder in the output folder you choose. Very large plugins may exceed Radicle limits (reported as an error), and it cannot be cancelled."),
    tool!("previs.vanillaBaseline", "previs", "Comparison with the pinned vanilla broken-cell list", REAL,
        &[optional("baseline", "Pinned list file (optional, default the one shipped with the editor)")],
        EXPENSIVE | IN_GAME, How::Plugin,
        "Diagnoses the six official masters in the Data folder the way the Radicle vanilla gate does and compares the broken cells with the pinned list. Never above unverified unless the game build matches the build the list was measured on. Writes nothing."),
    tool!("plugin.rowRoundtrip", "plugins", "Row edit and write round trip", BOTH,
        &[PLUGIN, param("family", "Record type (four letters, for example KEYM)", "text")], WRITES | EXPENSIVE,
        How::Plugin,
        "Edits one record per scalar row of one record type in memory, writes the plugin to a fresh folder in the output folder you choose, re-reads that file and compares every edited record. Reports unsupported with the reason where the Radicle harness's preconditions do not hold. Scalar rows only. Cannot be cancelled."),
];

pub(crate) fn find(id: &str) -> Option<&'static Tool> {
    TOOLS.iter().find(|tool| tool.id == id)
}

pub(crate) fn unavailable_reason(tool: &Tool, radicle_loaded: bool) -> String {
    match tool.how {
        How::Context => String::new(),
        _ if !radicle_loaded => "Radicle is not loaded".to_string(),
        _ => String::new(),
    }
}

fn tool_json(tool: &Tool, radicle_loaded: bool) -> Value {
    let reason = unavailable_reason(tool, radicle_loaded);
    let params: Vec<Value> = tool
        .params
        .iter()
        .map(|p| json!({ "name": p.name, "label": p.label, "kind": p.kind, "required": p.required }))
        .collect();
    json!({
        "id": tool.id,
        "title": tool.title,
        "description": tool.description,
        "readOnly": !tool.has(WRITES),
        "writes": tool.has(WRITES),
        "needsOutputDir": tool.has(WRITES),
        "expensive": tool.has(EXPENSIVE),
        "cancellable": tool.has(CANCELLABLE),
        "available": reason.is_empty(),
        "unavailableReason": reason,
        "evidence": tool.evidence,
        "params": params,
    })
}

pub(crate) fn list_json(radicle_loaded: bool) -> Value {
    let groups: Vec<Value> = GROUPS
        .iter()
        .map(|(id, title)| {
            let tools: Vec<Value> = TOOLS
                .iter()
                .filter(|tool| tool.group == *id)
                .map(|tool| tool_json(tool, radicle_loaded))
                .collect();
            json!({ "id": id, "title": title, "tools": tools })
        })
        .collect();
    let inventory: Vec<Value> = TOOLS
        .iter()
        .map(|tool| {
            let note = unavailable_reason(tool, radicle_loaded);
            json!({
                "area": tool.group,
                "capability": tool.title,
                "status": if note.is_empty() { "integrated" } else { "gap" },
                "toolId": tool.id,
                "note": note,
            })
        })
        .collect();
    json!({ "groups": groups, "inventory": inventory })
}
