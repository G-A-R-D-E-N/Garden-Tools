use std::path::Path;

use radicle_ffi::cell_edit::{CellEditInput, PlacedEdit, Placement};
use radicle_ffi::plugin_edit::FlagsStatus;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError};
use serde_json::{json, Map, Value};

use crate::cell_edit_args::{
    array_arg, built_from_shown, object_arg, offset, parse_cell_changes, parse_placed_changes, transform,
};
use crate::cell_session::{
    bound_session, expected_instance, float_arg, form_key_arg, form_key_text, form_key_value,
    history_json, session_key,
};
use crate::cell_target::CellTarget;
use crate::plugin_save_guard::{game_data_dirs, refuse_read_only_plugin};
use crate::rpc::{string_arg, RpcError};

const MAX_PLACEMENTS: usize = 200;

type Mutation<T> = Result<(T, bool), RadicleError>;

/// Owner must be NPC_ or FACT, and a rank only makes sense for a FACT owner
/// (matches `require_ownership_owner` in placed_reference_ops.cpp).
fn validate_owner(signature: &str, has_rank: bool) -> Result<(), RadicleError> {
    let refuse = |detail: &str| RadicleError::Refused { code: "CellOwnerInvalid", detail: detail.to_string() };
    match signature {
        "FACT" => Ok(()),
        "NPC_" if has_rank => Err(refuse("ownership rank is only allowed with a FACT owner")),
        "NPC_" => Ok(()),
        other => Err(refuse(&format!("ownership owner must be an NPC_ or FACT record, not {other}"))),
    }
}

fn check_cell_owner(env: &EnvHandle, edit: &CellEditInput) -> Result<(), RadicleError> {
    let has_rank = edit.owner_rank.is_some();
    match &edit.owner {
        Some(Some(owner)) => {
            // Owners that only exist in the patch are not visible here; the native editor checks those.
            if let Ok(info) = env.winner_info(&owner.plugin, owner.local_id) {
                validate_owner(&info.signature, has_rank)?;
            }
            Ok(())
        }
        Some(None) if has_rank => Err(RadicleError::Refused {
            code: "CellOwnerInvalid",
            detail: "ownership rank needs a FACT owner".to_string(),
        }),
        _ => Ok(()),
    }
}

/// Takes `flagsFrom` out of the changes; a flags write is refused without it.
fn take_flags_from(changes: &mut Map<String, Value>) -> Result<Option<u32>, RpcError> {
    let from = changes.remove("flagsFrom").and_then(|v| v.as_u64()).and_then(|n| u32::try_from(n).ok());
    if !changes.contains_key("flags") {
        return Ok(None);
    }
    from.map(Some).ok_or_else(|| {
        RpcError::new("InvalidArgument", "flags needs flagsFrom, the value the edit started from")
    })
}

fn flags_verdict(later: Option<&str>, probe: FlagsStatus, winner: u32, from: u32) -> Result<(), RadicleError> {
    let refuse = |code: &'static str, detail: String| Err(RadicleError::Refused { code, detail });
    if let Some(later) = later {
        return refuse(
            "PlacedFlagsOverridden",
            format!("{later} loads after the patch and also changes this reference, so these flags would have no effect. Move the patch after it and try again."),
        );
    }
    match probe {
        FlagsStatus::Unchanged => Ok(()),
        FlagsStatus::RecordMissing if winner == from => Ok(()),
        FlagsStatus::RecordMissing => refuse(
            "PlacedFlagsStale",
            "The flags of this reference changed after they were shown. Select the reference again.".to_string(),
        ),
        _ => refuse(
            "PlacedFlagsStale",
            "The patch already holds different flags for this reference than the ones shown. Save the patch and reload the data with it loaded, or undo that edit, then try again.".to_string(),
        ),
    }
}

/// The flags write replaces the whole word, so it must start from the record it replaces.
fn check_flags_base(
    plugin: &mut PluginHandle,
    env: &EnvHandle,
    patch: &str,
    key: &radicle_ffi::cells::FormKeyData,
    from: u32,
) -> Result<(), RadicleError> {
    let loaded = env.all_plugins()?;
    let name = patch_file_name(patch);
    let later = match loaded.iter().position(|p| p.filename.eq_ignore_ascii_case(name)) {
        Some(at) => env
            .record_versions(&key.plugin, key.local_id)?
            .iter()
            .find(|v| v.plugin_index > at)
            .and_then(|v| loaded.get(v.plugin_index)),
        None => None,
    };
    // Writing `from` back is Unchanged only if the patch record holds it; a refusal rolls this probe back.
    let probe = plugin.set_record_flags(&key.plugin, key.local_id, from)?;
    // A reference only the patch holds is not in the loaded data, so ask for the winner only when it decides.
    let winner = match probe {
        FlagsStatus::RecordMissing => env.record_summary_of(key)?.record_flags,
        _ => from,
    };
    flags_verdict(later.map(|p| p.filename.as_str()), probe, winner, from)
}

/// A component within this of the shown value was not changed by the edit.
const POSE_TOLERANCE: f32 = 1e-4;

fn keep_unchanged(requested: [f32; 3], shown: [f32; 3], held: [f32; 3], turn: Option<f32>) -> [f32; 3] {
    std::array::from_fn(|i| {
        let mut gap = requested[i] - shown[i];
        if let Some(turn) = turn {
            gap -= turn * (gap / turn).round();
        }
        if gap.abs() <= POSE_TOLERANCE { held[i] } else { requested[i] }
    })
}

/// A transform replaces all six values, so unchanged ones come from the record the patch already holds.
fn keep_patch_pose(
    plugin: &PluginHandle,
    key: &radicle_ffi::cells::FormKeyData,
    shown: ([f32; 3], [f32; 3]),
    requested: ([f32; 3], [f32; 3]),
) -> Result<([f32; 3], [f32; 3]), RadicleError> {
    let held = plugin.as_env()?.placed_reference(key)?.and_then(|record| record.placement);
    Ok(match held {
        Some(held) => (
            keep_unchanged(requested.0, shown.0, held.0, None),
            keep_unchanged(requested.1, shown.1, held.1, Some(std::f32::consts::TAU)),
        ),
        None => requested,
    })
}

/// Takes `detailsToken` out of the changes; an edit built from shown values is refused without it.
fn take_details_token(changes: &mut Map<String, Value>) -> Result<Option<String>, RpcError> {
    let token = changes.remove("detailsToken");
    if !built_from_shown(changes) {
        return Ok(None);
    }
    match token {
        Some(Value::String(token)) => Ok(Some(token)),
        _ => Err(RpcError::new(
            "InvalidArgument",
            "this edit needs detailsToken from the reference details it was built from",
        )),
    }
}

// Constraint: Radicle's shownBase compares with the environment now, which the patch may have joined since.
fn check_details_token(env: &EnvHandle, key: &radicle_ffi::cells::FormKeyData, token: &str) -> Result<(), RadicleError> {
    if crate::cell_read_target::reference_details(env, key).is_ok_and(|now| now["detailsToken"] == token) {
        return Ok(());
    }
    Err(RadicleError::Refused {
        code: "PlacedDataStale",
        detail: "The data of this reference changed after it was shown. Check the reloaded values and try again.".to_string(),
    })
}

struct PlacedWrite {
    key: radicle_ffi::cells::FormKeyData,
    edit: PlacedEdit,
    flags_from: Option<u32>,
    details_token: Option<String>,
    shown: Option<([f32; 3], [f32; 3])>,
}

fn take_shown_transform(changes: &mut Map<String, Value>) -> Result<Option<([f32; 3], [f32; 3])>, RpcError> {
    match changes.remove("shownTransform") {
        None => Ok(None),
        Some(Value::Object(map)) => transform(&map, "shownTransform").map(Some),
        Some(_) => Err(RpcError::new("InvalidArgument", "shownTransform must be an object")),
    }
}

fn placed_write(key: radicle_ffi::cells::FormKeyData, mut changes: Map<String, Value>) -> Result<PlacedWrite, RpcError> {
    let flags_from = take_flags_from(&mut changes)?;
    let details_token = take_details_token(&mut changes)?;
    let shown = take_shown_transform(&mut changes)?;
    Ok(PlacedWrite { edit: parse_placed_changes(&changes)?, key, flags_from, details_token, shown })
}

fn placed_write_entry(entry: &Value) -> Result<PlacedWrite, RpcError> {
    let key = form_key_value(entry.get("formKey").and_then(Value::as_str).unwrap_or(""))?;
    let changes = entry.get("changes").and_then(Value::as_object).cloned().ok_or_else(|| {
        RpcError::new("InvalidArgument", "edits entries need a formKey and a changes object")
    })?;
    placed_write(key, changes)
}

pub(crate) fn merge(history: Value, extra: Value) -> Value {
    let mut out = history;
    if let (Some(target), Value::Object(fields)) = (out.as_object_mut(), extra) {
        target.extend(fields);
    }
    out
}

fn placed_reply(cell: &radicle_ffi::cells::FormKeyData, keys: &[radicle_ffi::cells::FormKeyData]) -> Value {
    let texts: Vec<String> = keys.iter().map(form_key_text).collect();
    let cell = form_key_text(cell);
    json!({
        "cell": cell,
        "cellFormKey": cell,
        "formKey": texts.first(),
        "formKeys": texts,
        "created": texts,
        "count": texts.len(),
    })
}

/// Declares the placed bases' owners, places, then keeps a grown master list in load order.
pub(crate) fn place_with_owner_masters<'a, T>(
    plugin: &mut PluginHandle,
    env: &EnvHandle,
    patch_name: &str,
    owners: impl IntoIterator<Item = &'a str>,
    place: impl FnOnce(&mut PluginHandle) -> Result<T, RadicleError>,
) -> Result<T, RadicleError> {
    let loaded = env.all_plugins()?;
    let declared = plugin.masters()?;
    let load_index = |name: &str| loaded.iter().position(|p| p.filename.eq_ignore_ascii_case(name));
    for owner in owners {
        if owner.eq_ignore_ascii_case(patch_name) || declared.iter().any(|m| m.eq_ignore_ascii_case(owner)) {
            continue;
        }
        if let Some(index) = load_index(owner) {
            crate::workspace_records::add_master(plugin, env, &loaded[index].filename)?;
        }
    }
    let placed = place(plugin)?;
    // Placing appends masters too, so load order can only be checked afterwards.
    let masters = plugin.masters()?;
    if masters.len() != declared.len() {
        let patch = load_index(patch_name);
        let late = masters.iter().filter(|m| !declared.contains(m)).find(|m| {
            patch.zip(load_index(m)).is_some_and(|(patch, index)| index >= patch)
        });
        if let Some(master) = late {
            return Err(RadicleError::Refused {
                code: "MasterOrder",
                detail: format!(
                    "Master {master} does not load before {patch_name}; a master must precede the plugin that declares it"
                ),
            });
        }
        // Constraint: sort_masters rejects a declared master that is not loaded, so such a list keeps its order.
        if masters.iter().all(|m| load_index(m).is_some()) {
            plugin.sort_masters(env)?;
        }
    }
    Ok(placed)
}

pub(crate) fn patch_file_name(patch: &str) -> &str {
    Path::new(patch.trim()).file_name().and_then(|n| n.to_str()).unwrap_or(patch)
}

fn needs_env() -> RpcError {
    RpcError::new(
        "EnvironmentNotLoaded",
        "Load a Fallout 4 Data folder or MO2 profile before editing cells",
    )
}

impl CellTarget {
    pub(crate) fn invoke_extended(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "SetPlacedReferenceTransform" => self.set_placed_transform(args),
            "EditPlacedReference" => self.edit_placed_reference(args),
            "EditPlacedReferences" => self.edit_placed_references(args),
            "DuplicatePlacedReference" => self.duplicate_placed_reference(args),
            "DuplicatePlacedReferences" => self.duplicate_placed_references(args),
            "DeletePlacedReference" => self.delete_placed_reference(args),
            "DeletePlacedReferences" => self.delete_placed_references(args),
            "SetPlacedReferencesPersistent" => self.set_placed_persistent(args),
            "SetCellProperties" => self.set_cell_properties(args),
            "SetCellLand" => self.set_cell_land(args),
            "SetCellLandPaint" => self.set_cell_land_paint(args),
            "MoveCellToGrid" => self.move_cell_to_grid(args),
            "CreateInteriorCell" => self.create_interior_cell(args),
            "DuplicateInteriorCell" => self.duplicate_interior_cell(args),
            "DeleteCell" => self.delete_cell(args),
            "CreateWorldspace" => self.create_worldspace(args),
            "PastePlacedReferences" => self.paste_placed_references(args),
            "CreatePlacedObject" | "PlaceReference" => self.place_references(args, false),
            "PlaceReferences" => self.place_references(args, true),
            "UndoCellEdit" => self.step_history(args, true),
            "RedoCellEdit" => self.step_history(args, false),
            "GetCellEditHistory" => self.cell_edit_history(args),
            _ => self.edit_world_or_navmesh(method, args),
        }
    }

    pub(crate) fn mutate<T>(
        &self,
        patch: &str,
        expected: Option<u64>,
        kind: &str,
        edit: impl FnOnce(&mut PluginHandle, &EnvHandle) -> Mutation<T>,
    ) -> Result<(T, Value), RpcError> {
        let lib = self.runtime.library.as_ref().ok_or_else(needs_env)?;
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let data_dirs = game_data_dirs(&self.runtime, &cfg);
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(needs_env)?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = bound_session(&mut sessions, patch, expected)?;
        refuse_read_only_plugin(lib, &session.canonical_path, &data_dirs)?;
        let value = crate::cell_session::transact(session, lib, kind, |plugin| {
            place_with_owner_masters(plugin, env, patch_file_name(patch), [], |plugin| edit(plugin, env))
        })?;
        Ok((value, history_json(session, patch)?))
    }

    fn set_placed_transform(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = form_key_arg(args, 0, "formKey")?;
        let patch = string_arg(args, 1);
        let position = [float_arg(args, 2, "x")?, float_arg(args, 3, "y")?, float_arg(args, 4, "z")?];
        let rotation = [float_arg(args, 5, "rx")?, float_arg(args, 6, "ry")?, float_arg(args, 7, "rz")?];
        let edit = PlacedEdit {
            transform: Some((position, rotation)),
            ..Default::default()
        };
        let write = PlacedWrite { key, edit, flags_from: None, details_token: None, shown: None };
        self.apply_placed_edit(patch, expected_instance(args, 8), write)
    }

    fn edit_placed_reference(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = form_key_arg(args, 0, "formKey")?;
        let patch = string_arg(args, 1);
        let write = placed_write(key, object_arg(args, 2, "changes")?)?;
        self.apply_placed_edit(patch, expected_instance(args, 3), write)
    }

    fn edit_placed_references(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let writes = array_arg(args, 1, "edits")?
            .iter()
            .map(placed_write_entry)
            .collect::<Result<Vec<_>, _>>()?;
        let (results, history) = self.apply_placed_edits(patch, expected_instance(args, 2), &writes)?;
        let relocated: Vec<&Value> = results.iter().filter(|r| r["relocated"] == true).map(|r| &r["formKey"]).collect();
        Ok(merge(history, json!({"relocated": relocated})))
    }

    fn apply_placed_edit(&self, patch: &str, expected: Option<u64>, write: PlacedWrite) -> Result<Value, RpcError> {
        let (mut results, history) = self.apply_placed_edits(patch, expected, &[write])?;
        Ok(merge(history, results.remove(0)))
    }

    /// Applies every write in one transaction, so they make one history entry or none.
    fn apply_placed_edits(
        &self,
        patch: &str,
        expected: Option<u64>,
        writes: &[PlacedWrite],
    ) -> Result<(Vec<Value>, Value), RpcError> {
        let (results, history) = self.mutate(patch, expected, "EditPlacedReferenceFailed", |plugin, env| {
            let mut results = Vec::with_capacity(writes.len());
            for write in writes {
                let key = &write.key;
                if let Some(token) = &write.details_token {
                    check_details_token(env, key, token)?;
                }
                if let Some(from) = write.flags_from {
                    check_flags_base(plugin, env, patch, key, from)?;
                }
                let mut edit = write.edit.clone();
                // Constraint: without the caller's shownTransform the six values are written as given.
                if let (Some(requested), Some(shown)) = (edit.transform, write.shown) {
                    edit.transform = Some(keep_patch_pose(plugin, key, shown, requested)?);
                }
                let outcome = plugin.edit_placed_reference(env, key, &edit)?;
                results.push(json!({
                    "formKey": form_key_text(key),
                    "copiedFrom": outcome.copied_from,
                    "relocated": outcome.relocated,
                }));
            }
            let changed = !results.is_empty();
            Ok((results, changed))
        })?;
        Ok((results, history))
    }

    fn duplicate_placed_reference(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = form_key_arg(args, 0, "formKey")?;
        let patch = string_arg(args, 1);
        let offset = match args.get(2) {
            None | Some(Value::Null) => None,
            Some(_) => Some(offset(&object_arg(args, 2, "offset")?, "offset")?),
        };
        let (new_key, history) = self.mutate(patch, expected_instance(args, 3), "DuplicatePlacedReferenceFailed", |plugin, env| {
            let new_key = plugin.duplicate_placed_reference(env, &key, offset, false)?;
            Ok((new_key, true))
        })?;
        Ok(merge(
            history,
            json!({"formKey": form_key_text(&key), "newFormKey": form_key_text(&new_key)}),
        ))
    }

    fn delete_placed_reference(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = form_key_arg(args, 0, "formKey")?;
        let patch = string_arg(args, 1);
        let (marked, history) = self.mutate(patch, expected_instance(args, 2), "DeletePlacedReferenceFailed", |plugin, env| {
            Ok((plugin.delete_placed_reference(env, &key)?, true))
        })?;
        Ok(merge(
            history,
            json!({
                "formKey": form_key_text(&key),
                "result": if marked { "markedDeleted" } else { "deleted" },
            }),
        ))
    }

    fn duplicate_placed_references(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let keys = form_keys_arg(args, 1)?;
        let (copies, history) = self.mutate(patch, expected_instance(args, 2), "DuplicatePlacedReferenceFailed", |plugin, env| {
            let copies = keys
                .iter()
                .map(|key| plugin.duplicate_placed_reference(env, key, None, false))
                .collect::<Result<Vec<_>, _>>()?;
            let changed = !copies.is_empty();
            Ok((copies, changed))
        })?;
        let copies: Vec<String> = copies.iter().map(form_key_text).collect();
        Ok(merge(history, json!({"newFormKeys": copies})))
    }

    fn delete_placed_references(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let keys = form_keys_arg(args, 1)?;
        let (_, history) = self.mutate(patch, expected_instance(args, 2), "DeletePlacedReferenceFailed", |plugin, env| {
            for key in &keys {
                plugin.delete_placed_reference(env, key)?;
            }
            Ok(((), !keys.is_empty()))
        })?;
        Ok(merge(history, json!({"count": keys.len()})))
    }

    fn set_placed_persistent(&self, args: &[Value]) -> Result<Value, RpcError> {
        let keys = form_keys_arg(args, 0)?;
        let patch = string_arg(args, 1);
        let persistent = args
            .get(2)
            .and_then(Value::as_bool)
            .ok_or_else(|| RpcError::new("InvalidArgument", "persistent must be a boolean"))?;
        let (changed, history) = self.mutate(patch, expected_instance(args, 3), "SetPlacedPersistentFailed", |plugin, env| {
            let mut changed = 0usize;
            for key in &keys {
                if plugin.set_placed_persistent(env, key, persistent)? {
                    changed += 1;
                }
            }
            Ok((changed, changed > 0))
        })?;
        Ok(merge(
            history,
            json!({"persistent": persistent, "requested": keys.len(), "changed": changed}),
        ))
    }

    fn set_cell_properties(&self, args: &[Value]) -> Result<Value, RpcError> {
        let cell = form_key_arg(args, 0, "cellFormKey")?;
        let patch = string_arg(args, 1);
        let edit = parse_cell_changes(&object_arg(args, 2, "changes")?)?;
        let (_, history) = self.mutate(patch, expected_instance(args, 3), "SetCellPropertiesFailed", |plugin, env| {
            check_cell_owner(env, &edit)?;
            plugin.edit_cell(env, &cell, &edit)?;
            Ok(((), true))
        })?;
        Ok(merge(history, json!({"cell": form_key_text(&cell)})))
    }

    fn move_cell_to_grid(&self, args: &[Value]) -> Result<Value, RpcError> {
        let cell = form_key_arg(args, 0, "cell")?;
        let patch = string_arg(args, 1);
        let x = int_arg(args, 2, "gridX")?;
        let y = int_arg(args, 3, "gridY")?;
        let newer = self.newer_load_order(patch, false)?;
        let (moved, history) = self.mutate(patch, expected_instance(args, 4), "MoveCellToGridFailed", |plugin, env| {
            let moved = plugin.move_cell_to_grid(newer.as_ref().unwrap_or(env), &cell, x, y)?;
            Ok((moved, moved.relocated))
        })?;
        Ok(merge(
            history,
            json!({
                "cell": form_key_text(&cell),
                "gridX": x,
                "gridY": y,
                "relocated": moved.relocated,
                "incomingTeleportsUpdated": moved.incoming_teleports_updated,
                "navmeshLinksUpdated": false,
            }),
        ))
    }

    fn create_interior_cell(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let editor_id = string_arg(args, 1).trim();
        if editor_id.is_empty() {
            return Err(RpcError::new("InvalidArgument", "editorId is required"));
        }
        let (key, history) = self.mutate(patch, expected_instance(args, 2), "CreateInteriorCellFailed", |plugin, _| {
            Ok((plugin.create_interior_cell(editor_id)?, true))
        })?;
        Ok(merge(history, json!({"cell": form_key_text(&key), "formKey": form_key_text(&key), "editorId": editor_id})))
    }

    fn place_references(&self, args: &[Value], batch: bool) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let cell = form_key_arg(args, 1, "cellId")?;
        let options_index = if batch { 3 } else { 4 };
        let options = match args.get(options_index) {
            Some(Value::Null) | None => Map::new(),
            Some(_) => object_arg(args, options_index, "options")?,
        };
        let placements: Vec<Map<String, Value>> = if batch {
            let items = array_arg(args, 2, "placements")?;
            if items.len() > MAX_PLACEMENTS {
                return Err(RpcError::new(
                    "InvalidArgument",
                    format!("placements accepts at most {MAX_PLACEMENTS} entries"),
                ));
            }
            items
                .into_iter()
                .map(|v| {
                    v.as_object().cloned().ok_or_else(|| {
                        RpcError::new("InvalidArgument", "placements entries must be objects")
                    })
                })
                .collect::<Result<_, _>>()?
        } else {
            let mut one = Map::new();
            one.insert("baseFormKey".to_string(), json!(string_arg(args, 2)));
            one.insert("transform".to_string(), args.get(3).cloned().unwrap_or(Value::Null));
            vec![one]
        };
        let expected = expected_instance(args, if batch { 4 } else { 5 });
        self.place_many(patch, expected, &cell, &placements, &options)
    }

    fn place_many(
        &self,
        patch: &str,
        expected: Option<u64>,
        cell: &radicle_ffi::cells::FormKeyData,
        placements: &[Map<String, Value>],
        options: &Map<String, Value>,
    ) -> Result<Value, RpcError> {
        let prepared = placements
            .iter()
            .map(|item| prepare_placement(cell, item, options))
            .collect::<Result<Vec<_>, _>>()?;
        let patch_name = patch_file_name(patch);
        let (keys, history) = self.mutate(patch, expected, "PlaceReferenceFailed", |plugin, env| {
            let owners = prepared.iter().map(|p| p.base.plugin.as_str());
            let created = place_with_owner_masters(plugin, env, patch_name, owners, |plugin| {
                prepared.iter().map(|p| plugin.place_reference(env, p)).collect::<Result<Vec<_>, _>>()
            })?;
            let changed = !created.is_empty();
            Ok((created, changed))
        })?;
        Ok(merge(history, placed_reply(cell, &keys)))
    }

    fn step_history(&self, args: &[Value], undo: bool) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = bound_session(&mut sessions, patch, expected_instance(args, 1))?;
        // Constraint: a caller undoing its own write must not undo one made after it.
        if args.get(2).and_then(Value::as_str).is_some_and(|stamp| stamp != session.edit_stamp()) {
            return Err(RpcError::new(
                "PluginChanged",
                format!("{patch} changed after that edit; nothing was undone"),
            ));
        }
        if undo {
            session.undo_edit()?;
        } else {
            session.redo_edit()?;
        }
        history_json(session, patch)
    }

    fn cell_edit_history(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let key = session_key(&sessions, patch)?;
        history_json(&sessions[&key], patch)
    }
}

fn prepare_placement(
    cell: &radicle_ffi::cells::FormKeyData,
    item: &Map<String, Value>,
    options: &Map<String, Value>,
) -> Result<Placement, RpcError> {
    let base = form_key_value(item.get("baseFormKey").and_then(Value::as_str).unwrap_or(""))?;
    let map = item.get("transform").and_then(Value::as_object).ok_or_else(|| {
        RpcError::new("InvalidArgument", "transform is required")
    })?;
    let (position, rotation) = transform(map, "transform")?;
    Ok(Placement {
        cell: cell.clone(),
        base,
        position,
        rotation,
        persistent: placement_option(item, options, "persistent", "a boolean", Value::as_bool)?.unwrap_or(false),
        initially_disabled: placement_option(item, options, "initiallyDisabled", "a boolean", Value::as_bool)?.unwrap_or(false),
        scale: placement_option(item, options, "scale", "a number", Value::as_f64)?.map(|n| n as f32),
        editor_id: placement_option(item, options, "editorId", "a string", Value::as_str)?.map(str::to_owned),
    })
}

fn placement_option<'a, T>(
    item: &'a Map<String, Value>,
    options: &'a Map<String, Value>,
    key: &str,
    expected: &str,
    read: fn(&'a Value) -> Option<T>,
) -> Result<Option<T>, RpcError> {
    match item.get(key).or_else(|| options.get(key)) {
        None | Some(Value::Null) => Ok(None),
        Some(value) => read(value)
            .map(Some)
            .ok_or_else(|| RpcError::new("InvalidArgument", format!("placement option {key} must be {expected}"))),
    }
}

fn form_keys_arg(args: &[Value], index: usize) -> Result<Vec<radicle_ffi::cells::FormKeyData>, RpcError> {
    array_arg(args, index, "formKeys")?
        .iter()
        .map(|v| form_key_value(v.as_str().unwrap_or("")))
        .collect()
}

fn int_arg(args: &[Value], index: usize, label: &str) -> Result<i32, RpcError> {
    args.get(index)
        .and_then(|v| v.as_i64().or_else(|| v.as_str().and_then(|s| s.trim().parse().ok())))
        .and_then(|n| i32::try_from(n).ok())
        .ok_or_else(|| RpcError::new("InvalidArgument", format!("{label} must be an i32")))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;

    fn fk(local_id: u32, plugin: &str) -> String {
        format!("{local_id:06X}:{plugin}")
    }

    #[test]
    fn only_changed_components_replace_the_patch_values() {
        let kept = keep_unchanged([5.0, 0.00001, 0.0], [0.0, 0.0, 2.0], [7.0, 8.0, 9.0], None);
        assert_eq!(kept, [5.0, 8.0, 0.0]);
        let turn = std::f32::consts::TAU;
        let turned = keep_unchanged([4.0 - turn, turn, 1.0], [4.0, 0.0, 0.0], [1.0, 2.0, 3.0], Some(turn));
        assert_eq!(turned, [1.0, 2.0, 1.0]);
    }

    #[test]
    fn owner_must_be_npc_or_fact_and_rank_needs_fact() {
        assert!(validate_owner("FACT", true).is_ok());
        assert!(validate_owner("NPC_", false).is_ok());
        assert!(validate_owner("NPC_", true).is_err());
        assert!(validate_owner("WEAP", false).is_err());
    }

    fn refusal(later: Option<&str>, probe: FlagsStatus, winner: u32, from: u32) -> String {
        match flags_verdict(later, probe, winner, from) {
            Err(RadicleError::Refused { code, detail }) => format!("{code}: {detail}"),
            other => panic!("expected a refusal, got {other:?}"),
        }
    }

    #[test]
    fn a_flags_write_is_allowed_when_it_starts_from_the_record_it_replaces() {
        assert!(flags_verdict(None, FlagsStatus::Unchanged, 0x800, 0x800).is_ok());
        assert!(flags_verdict(None, FlagsStatus::RecordMissing, 0x800, 0x800).is_ok());
    }

    #[test]
    fn a_flags_write_over_different_patch_flags_is_refused() {
        let text = refusal(None, FlagsStatus::Changed, 0, 0);
        assert!(text.starts_with("PlacedFlagsStale: The patch already holds"), "{text}");
    }

    #[test]
    fn a_flags_write_from_an_outdated_winner_is_refused() {
        let text = refusal(None, FlagsStatus::RecordMissing, 0x800, 0);
        assert!(text.starts_with("PlacedFlagsStale: The flags of this reference changed"), "{text}");
    }

    #[test]
    fn a_flags_write_under_a_later_override_is_refused() {
        let text = refusal(Some("Later.esp"), FlagsStatus::Unchanged, 0, 0);
        assert!(text.starts_with("PlacedFlagsOverridden: Later.esp"), "{text}");
    }

    #[test]
    fn a_flags_write_without_its_base_value_is_refused() {
        let args = [json!(fk(1, "A.esp")), json!("Patch.esp"), json!({"flags": 2048})];
        assert_eq!(target().invoke_extended("EditPlacedReference", &args).unwrap_err().kind, "InvalidArgument");
        let args = [json!(fk(1, "A.esp")), json!("Patch.esp"), json!({"flags": 2048, "flagsFrom": 0})];
        assert_eq!(target().invoke_extended("EditPlacedReference", &args).unwrap_err().kind, "EnvironmentNotLoaded");
    }

    #[test]
    fn a_shown_value_edit_without_its_details_token_is_refused() {
        let send = |changes: Value| {
            let args = [json!(fk(1, "A.esp")), json!("Patch.esp"), changes];
            target().invoke_extended("EditPlacedReference", &args).unwrap_err().kind
        };
        assert_eq!(send(json!({"ownership": null})), "InvalidArgument");
        assert_eq!(send(json!({"ownership": null, "detailsToken": "0"})), "EnvironmentNotLoaded");
    }

    #[test]
    fn a_placement_reply_carries_the_keys_the_classic_ui_reads() {
        let key = |local_id| radicle_ffi::cells::FormKeyData { plugin: "Patch.esp".to_string(), local_id };
        let reply = placed_reply(&key(3), &[key(4), key(5)]);
        assert_eq!(reply["created"], json!([fk(4, "Patch.esp"), fk(5, "Patch.esp")]));
        assert_eq!(reply["cellFormKey"], fk(3, "Patch.esp"));
    }

    fn target() -> CellTarget {
        CellTarget::new(RadicleRuntime::without_library())
    }

    #[test]
    fn writes_without_environment_report_not_loaded() {
        let args = [json!(fk(1, "A.esp")), json!("Patch.esp"), json!({"scale": 2})];
        assert_eq!(target().invoke_extended("EditPlacedReference", &args).unwrap_err().kind, "EnvironmentNotLoaded");
    }

    #[test]
    fn bad_changes_fail_before_touching_a_session() {
        let args = [json!(fk(1, "A.esp")), json!("Patch.esp"), json!({"refractionPower": 1})];
        assert_eq!(target().invoke_extended("EditPlacedReference", &args).unwrap_err().kind, "PlacedEditUnsupported");
    }

    #[test]
    fn malformed_duplicate_offsets_are_rejected() {
        let key = json!(fk(1, "A.esp"));
        for bad in [json!({"x": "far"}), json!({"rz": null}), json!({}), json!({"q": 1})] {
            let args = [key.clone(), json!("Patch.esp"), bad];
            assert_eq!(target().invoke_extended("DuplicatePlacedReference", &args).unwrap_err().kind, "InvalidArgument");
        }
        let args = [key, json!("Patch.esp"), json!({"x": 5})];
        assert_eq!(target().invoke_extended("DuplicatePlacedReference", &args).unwrap_err().kind, "EnvironmentNotLoaded");
    }

    #[test]
    fn a_batch_delete_or_duplicate_checks_its_form_keys_before_the_environment() {
        for method in ["DeletePlacedReferences", "DuplicatePlacedReferences"] {
            let kind = |keys: Value| target().invoke_extended(method, &[json!("Patch.esp"), keys]).unwrap_err().kind;
            assert_eq!(kind(json!("nope")), "InvalidArgument", "{method}");
            assert_eq!(kind(json!([fk(1, "A.esp")])), "EnvironmentNotLoaded", "{method}");
        }
    }

    #[test]
    fn wrong_typed_placement_options_are_rejected() {
        let item = json!({"baseFormKey": fk(2, "A.esp"), "transform": {"x": 0, "y": 0, "z": 0, "rx": 0, "ry": 0, "rz": 0}});
        let args = [json!("Patch.esp"), json!(fk(3, "A.esp")), json!([item]), json!({"persistent": "yes"})];
        assert_eq!(target().invoke_extended("PlaceReferences", &args).unwrap_err().kind, "InvalidArgument");
        let args = [json!("Patch.esp"), json!(fk(3, "A.esp")), json!([item]), json!({"scale": "big"})];
        assert_eq!(target().invoke_extended("PlaceReferences", &args).unwrap_err().kind, "InvalidArgument");
    }

    #[test]
    fn oversized_placement_batches_are_rejected_before_any_session() {
        let args = [json!("Patch.esp"), json!(fk(3, "A.esp")), Value::Array(vec![json!({}); MAX_PLACEMENTS + 1])];
        let err = target().invoke_extended("PlaceReferences", &args).unwrap_err();
        assert_eq!(err.kind, "InvalidArgument");
        assert!(err.message.contains("at most 200"), "{}", err.message);
    }

    #[test]
    fn history_of_an_unopened_patch_points_at_open_plugin() {
        let err = target().invoke_extended("GetCellEditHistory", &[json!("Patch.esp")]).unwrap_err();
        assert_eq!(err.kind, "PluginNotOpen");
    }

    #[test]
    fn create_worldspace_refuses_a_blank_editor_id_and_a_missing_environment() {
        let kind = |args: &[Value]| target().invoke_extended("CreateWorldspace", args).unwrap_err().kind;
        assert_eq!(kind(&[json!("Patch.esp"), json!("  ")]), "InvalidArgument");
        assert_eq!(kind(&[json!("Patch.esp"), json!("NewWorld")]), "EnvironmentNotLoaded");
    }

    #[test]
    fn duplicate_interior_cell_refuses_a_blank_editor_id_and_a_missing_environment() {
        let kind = |args: &[Value]| target().invoke_extended("DuplicateInteriorCell", args).unwrap_err().kind;
        let cell = json!(fk(1, "A.esp"));
        assert_eq!(kind(&[json!("Patch.esp"), cell.clone(), json!("")]), "InvalidArgument");
        assert_eq!(kind(&[json!("Patch.esp"), cell, json!("Copy")]), "EnvironmentNotLoaded");
    }

    #[test]
    fn unknown_methods_fall_through() {
        assert_eq!(target().invoke_extended("Nope", &[]).unwrap_err().kind, "UnknownMethod");
    }
}
