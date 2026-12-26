use std::collections::HashMap;
use std::hash::{DefaultHasher, Hasher};

use radicle_ffi::cell_read::{
    CellPropertiesData, CellViewData, LandHeightsData, LandPaintData, PlacedRefData,
    PlacedRefRow, WorldspaceInfoData, LAND_GRID_SIZE,
};
use radicle_ffi::cells::{FormKeyData, NavmeshData};
use radicle_ffi::records::RecordSearchQuery;
use radicle_ffi::{EnvHandle, RadicleError, RadicleStatus};
use serde_json::{json, Value};

use crate::cell_edit_args::is_editable_cell_property;
use crate::cell_reply_view::{base_json, flags_json, lock_json, scripts_json, search_hit_json};
use crate::cell_session::{form_key_text, form_key_value, ShownLand};
use crate::cell_target::CellTarget;
use crate::rpc::{string_arg, RpcError};
use crate::runtime::LoadedEnvironmentState;

const NAVMESH_DEFAULT_LIMIT: i64 = 200;
const NAVMESH_MAX_LIMIT: i64 = 2000;
const SEARCH_CELL_LIMIT: i64 = 25;
const SEARCH_WORLD_LIMIT: i64 = 100;
const RECORD_DELETED: u32 = 0x20;

pub(crate) fn needs_env() -> RpcError {
    RpcError::new(
        "EnvironmentNotLoaded",
        "Load a Fallout 4 Data folder or MO2 profile before inspecting cells",
    )
}

fn is_missing(err: &RadicleError) -> bool {
    matches!(err, RadicleError::Api { status: RadicleStatus::NotFound, .. })
}

pub(crate) fn read_error(kind: &str, missing_kind: &str, err: RadicleError) -> RpcError {
    if is_missing(&err) {
        RpcError::new(missing_kind, err.to_string())
    } else {
        crate::cell_session::rpc_error(kind, &err)
    }
}

fn property_descriptors(values: &Value, editable: fn(&str) -> bool) -> Vec<Value> {
    values
        .as_object()
        .into_iter()
        .flat_map(|map| map.keys())
        .map(|name| json!({ "name": name, "readOnly": !editable(name) }))
        .collect()
}

struct RecordKind {
    signature: &'static str,
    missing: &'static str,
    wrong_type: &'static str,
    deleted: &'static str,
}

const CELL_RECORD: RecordKind = RecordKind {
    signature: "CELL",
    missing: "CellNotFound",
    wrong_type: "CellLandNotACell",
    deleted: "CellDeleted",
};

const WORLD_RECORD: RecordKind = RecordKind {
    signature: "WRLD",
    missing: "WorldNotFound",
    wrong_type: "WorldNotAWorld",
    deleted: "WorldDeleted",
};

fn check_record(kind: &RecordKind, signature: &str, record_flags: u32, key: &FormKeyData) -> Result<(), RpcError> {
    let (error, what) = if signature != kind.signature {
        (kind.wrong_type, "is not a")
    } else if record_flags & RECORD_DELETED != 0 {
        (kind.deleted, "is a deleted")
    } else {
        return Ok(());
    };
    Err(RpcError::new(error, format!("{} {what} {}", form_key_text(key), kind.signature)))
}

fn require_record(env: &EnvHandle, key: &FormKeyData, kind: &RecordKind) -> Result<(), RpcError> {
    let summary = env
        .record_summary_of(key)
        .map_err(|e| read_error("CellReadFailed", kind.missing, e))?;
    check_record(kind, &summary.signature, summary.record_flags, key)
}

pub(crate) fn id_arg(args: &[Value], index: usize, missing_kind: &str, label: &str) -> Result<String, RpcError> {
    let text = string_arg(args, index).trim();
    if text.is_empty() {
        return Err(RpcError::new(missing_kind, format!("{label} is empty")));
    }
    Ok(text.to_string())
}

pub(crate) fn key_arg(args: &[Value], index: usize, missing_kind: &str, label: &str) -> Result<FormKeyData, RpcError> {
    form_key_value(&id_arg(args, index, missing_kind, label)?)
}

pub(crate) fn int_arg(args: &[Value], index: usize) -> Result<Option<i64>, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(None),
        Some(value) => value
            .as_i64()
            .or_else(|| value.as_str().and_then(|s| s.trim().parse().ok()))
            .map(Some)
            .ok_or_else(|| RpcError::new("InvalidArgument", format!("argument {index} must be an integer"))),
    }
}

fn fk(key: &Option<FormKeyData>) -> Value {
    key.as_ref().map(|k| json!(form_key_text(k))).unwrap_or(Value::Null)
}

fn xyz(value: [f32; 3]) -> Value {
    json!({ "x": value[0], "y": value[1], "z": value[2] })
}

fn rgb_json(value: [u8; 3]) -> Value {
    json!(value)
}

fn opt<T: serde::Serialize>(value: &Option<T>) -> Value {
    value.as_ref().map(|v| json!(v)).unwrap_or(Value::Null)
}

pub(crate) struct NavPaging {
    pub(crate) offset: usize,
    pub(crate) limit: usize,
}

pub(crate) fn navmesh_paging(offset: Option<i64>, limit: Option<i64>) -> Result<NavPaging, RpcError> {
    if offset.is_some_and(|o| o < 0) || limit.is_some_and(|l| l < 1) {
        return Err(RpcError::new(
            "NavmeshPagingInvalid",
            "offset must be >= 0 and limit must be >= 1",
        ));
    }
    Ok(NavPaging {
        offset: offset.unwrap_or(0) as usize,
        limit: limit.unwrap_or(NAVMESH_DEFAULT_LIMIT).min(NAVMESH_MAX_LIMIT) as usize,
    })
}

pub(crate) fn page_json(items: Vec<Value>, total: usize, offset: usize) -> Value {
    json!({ "total": total, "offset": offset, "returned": items.len(), "items": items })
}

fn navmesh_parent_json(nav: &NavmeshData) -> Value {
    json!({
        "crc": nav.parent_crc,
        "world": nav.parent_world.as_ref().map(form_key_text).unwrap_or_default(),
        "cell": nav.parent_cell.as_ref().map(form_key_text).unwrap_or_default(),
        "gridX": nav.grid_x,
        "gridY": nav.grid_y,
    })
}

/// A layer's FormKey text and EditorID.
type LayerName = (String, String);

fn placed_layers(env: &EnvHandle) -> impl FnMut(&FormKeyData) -> Option<LayerName> + '_ {
    let mut names = HashMap::<String, String>::new();
    move |reference: &FormKeyData| {
        let layer = env.placed_reference(reference).ok().flatten()?.layer?;
        let key = form_key_text(&layer);
        let name = names
            .entry(key.clone())
            .or_insert_with(|| env.record_summary_of(&layer).ok().and_then(|s| s.editor_id).unwrap_or_default());
        Some((key, name.clone()))
    }
}

fn reference_row_json(row: &PlacedRefRow, layer: Option<LayerName>) -> Value {
    let base = row.base_info.as_ref();
    let (layer, layer_editor_id) = layer.unzip();
    json!({
        "formKey": fk(&row.key),
        "editorId": row.editor_id.clone().unwrap_or_default(),
        "recordType": row.record_type,
        "baseType": base.and_then(|b| b.type_name.clone()).unwrap_or_default(),
        "baseFormKey": fk(&row.base),
        "baseEditorId": base.and_then(|b| b.editor_id.clone()).unwrap_or_default(),
        "modelPath": base.and_then(|b| b.model_path.clone()).unwrap_or_default(),
        "decalDiffuse": opt(&base.and_then(|b| b.decal_diffuse.clone())),
        "decalWidth": opt(&base.and_then(|b| b.decal_width)),
        "decalHeight": opt(&base.and_then(|b| b.decal_height)),
        "position": xyz(row.position),
        "rotation": xyz(row.rotation),
        "scale": row.scale,
        "persistent": row.persistent,
        "initiallyDisabled": row.initially_disabled,
        "isMarker": base.is_some_and(|b| b.editor_marker),
        "layer": layer,
        "layerEditorId": layer_editor_id.unwrap_or_default(),
    })
}

pub(crate) fn placed_references_json(
    view: &CellViewData,
    mut layer_of: impl FnMut(&FormKeyData) -> Option<LayerName>,
) -> Value {
    let with_model = view
        .references
        .iter()
        .filter(|r| r.base_info.as_ref().is_some_and(|b| b.model_path.is_some()))
        .count();
    json!({
        "cellFormKey": fk(&view.summary.key),
        "cellEditorId": view.summary.editor_id.clone().unwrap_or_default(),
        "cellName": view.summary.name_text.clone().unwrap_or_default(),
        "cellNameStringId": (view.summary.name_kind == 2).then_some(view.summary.name_string_id),
        "interior": view.summary.interior,
        "referenceCount": view.total,
        "withModelCount": with_model,
        "references": view
            .references
            .iter()
            .map(|row| reference_row_json(row, row.key.as_ref().and_then(&mut layer_of)))
            .collect::<Vec<_>>(),
    })
}

fn cell_properties_json(
    key: &FormKeyData,
    editor_id: Option<String>,
    record_flags: u32,
    regions: &[FormKeyData],
    data: &CellPropertiesData,
) -> Value {
    let lighting = data.lighting.as_ref();
    let lod = data.exterior_lod.as_ref();
    let values = json!({
        "Flags": opt(&data.flags),
        "LightingAmbient": opt(&lighting.map(|l| rgb_json(l.ambient))),
        "LightingDirectional": opt(&lighting.map(|l| rgb_json(l.directional))),
        "LightingFogNearColor": opt(&lighting.map(|l| rgb_json(l.fog_near_color))),
        "LightingFogNear": opt(&lighting.map(|l| l.fog_near)),
        "LightingFogFar": opt(&lighting.map(|l| l.fog_far)),
        "LightingDirectionalRotationXY": opt(&lighting.map(|l| l.directional_rotation_xy)),
        "LightingDirectionalRotationZ": opt(&lighting.map(|l| l.directional_rotation_z)),
        "LightingDirectionalFade": opt(&lighting.map(|l| l.directional_fade)),
        "LightingFogClipDistance": opt(&lighting.map(|l| l.fog_clip_distance)),
        "LightingFogPower": opt(&lighting.map(|l| l.fog_power)),
        "LightingFogFarColor": opt(&lighting.and_then(|l| l.fog_far_color.map(rgb_json))),
        "LightingFogMax": opt(&lighting.and_then(|l| l.fog_max)),
        "LightingLightFadeBegin": opt(&lighting.and_then(|l| l.light_fade.map(|f| f.0))),
        "LightingLightFadeEnd": opt(&lighting.and_then(|l| l.light_fade.map(|f| f.1))),
        "LightingInherits": opt(&lighting.and_then(|l| l.inherits)),
        "LightingTemplate": fk(&data.lighting_template),
        "WaterHeight": opt(&data.water_height),
        "Water": fk(&data.water),
        "ImageSpace": fk(&data.image_space),
        "EncounterZone": fk(&data.encounter_zone),
        "Location": fk(&data.location),
        "AcousticSpace": fk(&data.acoustic_space),
        "MusicType": fk(&data.music_type),
        "SkyWeatherRegion": fk(&data.sky_weather_region),
        "GodRays": fk(&data.god_rays),
        "LockList": fk(&data.lock_list),
        "Owner": fk(&data.owner),
        "OwnerRank": opt(&data.owner_rank),
        "Regions": regions.iter().map(form_key_text).collect::<Vec<_>>(),
        "RecordFlags": record_flags,
        "ExteriorLodWorldspace": lod.map(|l| fk(&l.0)).unwrap_or(Value::Null),
        "ExteriorLodOffsetX": opt(&lod.map(|l| l.1[0])),
        "ExteriorLodOffsetY": opt(&lod.map(|l| l.1[1])),
        "ExteriorLodOffsetZ": opt(&lod.map(|l| l.1[2])),
    });
    let descriptors = property_descriptors(&values, is_editable_cell_property);
    json!({
        "cellFormKey": form_key_text(key),
        "cellEditorId": editor_id.unwrap_or_default(),
        "descriptors": descriptors,
        "values": values,
        "gridX": opt(&data.grid.map(|g| g.0)),
        "gridY": opt(&data.grid.map(|g| g.1)),
    })
}

fn world_properties_json(key: &FormKeyData, info: &WorldspaceInfoData) -> Value {
    let values = json!({
        "Parent": fk(&info.parent),
        "ParentFlags": opt(&info.parent_flags),
        "Climate": fk(&info.climate),
        "Water": fk(&info.water),
        "LightingTemplate": fk(&info.lighting_template),
        "DefaultLandHeight": opt(&info.land_defaults.map(|d| d.0)),
        "DefaultWaterHeight": opt(&info.land_defaults.map(|d| d.1)),
        "BoundsMin": opt(&info.bounds_min),
        "BoundsMax": opt(&info.bounds_max),
        "Flags": opt(&info.flags),
        "LodWater": fk(&info.lod_water),
        "LodWaterHeight": opt(&info.lod_water_height),
    });
    let descriptors = property_descriptors(&values, |_| false);
    json!({ "formKey": form_key_text(key), "descriptors": descriptors, "values": values })
}

fn land_json(cell: &FormKeyData, land: &LandHeightsData) -> Value {
    json!({
        "cellFormKey": form_key_text(cell),
        "landFormKey": fk(&land.land),
        "width": LAND_GRID_SIZE,
        "height": LAND_GRID_SIZE,
        "offset": land.base,
        "heights": land.heights,
    })
}

fn land_paint_json(
    cell: &FormKeyData,
    paint: &LandPaintData,
    name_of: impl Fn(&Option<FormKeyData>) -> String,
) -> Value {
    let layers: Vec<Value> = paint
        .layers
        .iter()
        .map(|l| {
            json!({
                "base": l.is_base,
                "quadrant": l.quadrant,
                "layer": l.layer,
                "texture": fk(&l.texture),
                "textureName": name_of(&l.texture),
                "alpha": l.alpha,
            })
        })
        .collect();
    let blend: Vec<Value> = paint
        .blend
        .iter()
        .map(|b| json!({ "texture": fk(&b.texture), "textureName": name_of(&b.texture), "weights": b.weights }))
        .collect();
    json!({
        "cellFormKey": form_key_text(cell),
        "landFormKey": fk(&paint.land),
        "flags": opt(&paint.flags),
        "hasColors": !paint.colors.is_empty(),
        "colors": paint.colors,
        "layers": layers,
        "baseTextures": paint.base_textures.iter().map(fk).collect::<Vec<_>>(),
        "blend": blend,
    })
}

fn reference_details_json(
    key: &FormKeyData,
    editor_id: Option<String>,
    record_flags: u32,
    cell: Option<FormKeyData>,
    base_editor_id: Option<String>,
    owner: Value,
    data: &PlacedRefData,
) -> Value {
    let placement = data.placement;
    json!({
        "formKey": form_key_text(key),
        "editorId": editor_id.unwrap_or_default(),
        "recordType": data.signature,
        "recordFlags": record_flags,
        "cell": fk(&cell),
        "baseFormKey": fk(&data.base),
        "baseEditorId": base_editor_id.unwrap_or_default(),
        "position": opt(&placement.map(|p| xyz(p.0))),
        "rotation": opt(&placement.map(|p| xyz(p.1))),
        "scale": opt(&data.scale),
        "layer": fk(&data.layer),
        "encounterZone": fk(&data.encounter_zone),
        "locationReference": fk(&data.location_reference),
        "attachRef": fk(&data.attach_ref),
        "enableParent": data.enable_parent.as_ref().map(|p| json!({
            "parent": form_key_text(p),
            "flags": data.enable_parent_flags,
        })),
        "ownership": (data.owner.is_some() || data.no_crime.is_some())
            .then(|| json!({ "owner": owner, "noCrime": data.no_crime })),
        "factionRank": opt(&data.faction_rank),
        "linkedRefs": data.linked_refs.iter().map(|(k, r)| json!({"keyword": fk(k), "reference": fk(r)})).collect::<Vec<_>>(),
        "activateParents": data.activate_parents.iter().map(|(r, d)| json!({"reference": fk(r), "delay": d})).collect::<Vec<_>>(),
        "activateParentFlags": opt(&data.activate_parent_flags),
        "comments": opt(&data.comments),
        "teleport": data.teleport.as_ref().map(|t| json!({
            "door": fk(&t.door),
            "position": xyz(t.position),
            "rotation": xyz(t.rotation),
            "flags": t.flags,
            "transitionInterior": fk(&t.transition_interior),
        })),
        "mapMarker": data.map_marker.as_ref().map(|m| json!({
            "name": m.name_text,
            "nameStringId": m.name_string_id,
            "type": m.marker_type,
            "flags": m.flags,
        })),
        "primitive": data.primitive.map(|p| json!({"bounds": xyz(p.0), "color": p.1, "type": p.2})),
        "count": opt(&data.count),
        "levelModifier": opt(&data.level_modifier),
        "emittance": fk(&data.emittance),
        "radius": opt(&data.radius),
        "scriptCount": opt(&data.script_count),
        "ignoredBySandbox": data.ignored_by_sandbox,
        "openByDefault": data.open_by_default,
    })
}

pub(crate) fn reference_details(env: &EnvHandle, key: &FormKeyData) -> Result<Value, RpcError> {
    let data = env
        .placed_reference(key)
        .map_err(|e| read_error("ReferenceReadFailed", "PlacedReferenceNotFound", e))?
        .ok_or_else(|| {
            RpcError::new(
                "PlacedReferenceNotFound",
                format!("{} is not a placed reference in the load order", form_key_text(key)),
            )
        })?;
    let summary = env.record_summary_of(key).ok();
    let cell = env
        .record_container(&key.plugin, key.local_id)
        .ok()
        .and_then(|c| c.cell)
        .map(|(plugin, local_id)| FormKeyData { plugin, local_id });
    let base_summary = data.base.as_ref().and_then(|b| env.record_summary_of(b).ok());
    let flag_table = env
        .placed_ref_flag_rows(&data.signature, base_summary.as_ref().map(|s| s.signature.as_str()))
        .unwrap_or_default();
    let link = |key: &FormKeyData| {
        let info = env.record_summary_of(key).ok();
        json!({
            "formKey": form_key_text(key),
            "editorId": info.as_ref().and_then(|s| s.editor_id.clone()),
            "signature": info.map(|s| s.signature),
        })
    };
    let owner = data.owner.as_ref().map_or(Value::Null, &link);
    let mut reply = reference_details_json(
        key,
        summary.as_ref().and_then(|s| s.editor_id.clone()),
        summary.as_ref().map(|s| s.record_flags).unwrap_or(0),
        cell,
        base_summary.as_ref().and_then(|s| s.editor_id.clone()),
        owner,
        &data,
    );
    reply["lock"] = data.lock.as_ref().map_or(Value::Null, |lock| lock_json(lock, &link));
    reply["scripts"] = data.scripts.as_ref().map_or(Value::Null, |set| scripts_json(set, &link));
    if let Some(base) = &data.base {
        reply["base"] = base_json(base, base_summary.as_ref());
    }
    if let Some(summary) = &summary {
        reply["flags"] = flags_json(summary.record_flags, &flag_table);
    }
    reply["detailsToken"] = json!(details_token(&reply));
    Ok(reply)
}

/// Hashes the details without the pose, which a move changes and no shown-value edit writes.
fn details_token(details: &Value) -> String {
    let mut rest = details.clone();
    if let Some(fields) = rest.as_object_mut() {
        for key in ["position", "rotation", "scale"] {
            fields.remove(key);
        }
    }
    let mut hasher = DefaultHasher::new();
    hasher.write(rest.to_string().as_bytes());
    format!("{:016x}", hasher.finish())
}

impl CellTarget {
    pub(crate) fn with_state<T>(
        &self,
        f: impl FnOnce(&EnvHandle, &LoadedEnvironmentState) -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(needs_env());
        };
        f(env, &guard)
    }

    pub(crate) fn cell_from_id(env: &EnvHandle, id: &str) -> Result<FormKeyData, RpcError> {
        env.resolve_cell_id(id)
            .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?
            .ok_or_else(|| RpcError::new("CellNotFound", format!("Cell not found: {id}")))
    }

    pub(crate) fn world_from_id(env: &EnvHandle, id: &str) -> Result<FormKeyData, RpcError> {
        env.resolve_worldspace_id(id)
            .map_err(|e| read_error("CellReadFailed", "WorldNotFound", e))?
            .ok_or_else(|| RpcError::new("WorldNotFound", format!("Worldspace not found: {id}")))
    }

    fn read_placed_references(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "CellMissing", "Cell FormKey or EditorID")?;
        self.with_state(|env, _| {
            let cell = Self::cell_from_id(env, &id)?;
            let view = env
                .cell_view(&cell, usize::MAX)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?;
            Ok(placed_references_json(&view, placed_layers(env)))
        })
    }

    fn read_placed_references_at_grid(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "CellGridArgumentsMissing", "Worldspace")?;
        let (Some(x), Some(y)) = (int_arg(args, 1)?, int_arg(args, 2)?) else {
            return Err(RpcError::new(
                "CellGridArgumentsMissing",
                "GetPlacedReferencesAtGrid requires a worldspace and integer grid X and Y",
            ));
        };
        let (x, y) = match (i32::try_from(x), i32::try_from(y)) {
            (Ok(x), Ok(y)) => (x, y),
            _ => return Err(RpcError::new("CellGridArgumentsMissing", "grid X and Y must fit 32 bits")),
        };
        self.with_state(|env, _| {
            let world = Self::world_from_id(env, &id)?;
            let cell = env
                .find_cell_key_at_grid(&world, x, y)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?
                .ok_or_else(|| RpcError::new("CellNotFound", format!("Cell not found at grid {x},{y}")))?;
            let view = env
                .cell_view(&cell, usize::MAX)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?;
            Ok(placed_references_json(&view, placed_layers(env)))
        })
    }

    fn read_resolve_worldspace(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "CellMissing", "Cell FormKey or EditorID")?;
        self.with_state(|env, _| {
            let cell = Self::cell_from_id(env, &id)?;
            let props = env
                .cell_properties(&cell)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?;
            Ok(json!({
                "cellFormKey": form_key_text(&cell),
                "worldspaceFormKey": fk(&props.worldspace),
            }))
        })
    }

    fn read_resolve_worldspace_id(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "WorldspaceMissing", "Worldspace FormKey or EditorID")?;
        self.with_state(|env, _| {
            let world = Self::world_from_id(env, &id)?;
            Ok(json!({ "worldspaceFormKey": form_key_text(&world) }))
        })
    }

    fn read_cell_properties(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "CellMissing", "Cell FormKey or EditorID")?;
        let loaded = self.with_state(|env, _| {
            let cell = Self::cell_from_id(env, &id)?;
            let data = env
                .cell_properties(&cell)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?;
            let summary = env
                .record_summary_of(&cell)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?;
            let regions = env
                .cell_get_regions(&cell.plugin, cell.local_id)
                .map_err(|e| read_error("CellReadFailed", "CellNotFound", e))?;
            Ok(cell_properties_json(&cell, summary.editor_id, summary.record_flags, &regions, &data))
        });
        loaded.or_else(|err| match self.unsaved_cell_properties(&id) {
            Some(unsaved) if err.kind == "CellNotFound" => Ok(unsaved),
            _ => Err(err),
        })
    }

    fn read_search(&self, args: &[Value], signature: &str, default_limit: i64) -> Result<Value, RpcError> {
        let text = string_arg(args, 0).trim().to_string();
        let limit = int_arg(args, 1)?.filter(|l| *l > 0).unwrap_or(default_limit);
        self.with_state(|env, state| {
            let query = RecordSearchQuery {
                text: (!text.is_empty()).then_some(text),
                signatures: vec![signature.to_string()],
                limit: limit as usize,
                ..Default::default()
            };
            let result = env
                .search_records(&query)
                .map_err(|e| crate::cell_session::rpc_error("SearchRecordsFailed", &e))?;
            let hits: Vec<Value> = result
                .hits
                .into_iter()
                .take(limit as usize)
                .map(|hit| {
                    let plugin = state.plugins.get(hit.plugin_index).map(|p| p.filename.as_str()).unwrap_or("");
                    let name = form_key_value(&hit.form_key)
                        .ok()
                        .and_then(|key| env.record_summary_of(&key).ok())
                        .and_then(|summary| summary.name_text);
                    search_hit_json(&hit.form_key, &hit.editor_id, &hit.signature, plugin, name)
                })
                .collect();
            Ok(Value::Array(hits))
        })
    }

    fn read_navmesh_info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "NavmeshArgumentsMissing", "Cell FormKey or EditorID")?;
        self.with_state(|env, _| {
            let cell = Self::cell_from_id(env, &id)?;
            let meshes = self
                .read_current_cell_navmeshes(env, &cell)
                .map_err(|e| read_error("NavmeshReadFailed", "CellNotFound", e))?;
            let editor_id = env.record_summary_of(&cell).ok().and_then(|s| s.editor_id);
            let items: Vec<Value> = meshes
                .iter()
                .map(|(summary, nav)| {
                    let key = format!("{:06X}:{}", summary.local_id, summary.owner_plugin);
                    let persistent = env
                        .navmesh_persistent((&cell.plugin, cell.local_id), (&summary.owner_plugin, summary.local_id))
                        .map_err(|e| read_error("NavmeshReadFailed", "CellNotFound", e))?;
                    if !nav.has_geometry {
                        return Ok(json!({ "formKey": key, "persistent": persistent, "error": "Navmesh has no geometry" }));
                    }
                    Ok(json!({
                        "formKey": key,
                        "persistent": persistent,
                        "version": nav.version,
                        "parent": navmesh_parent_json(nav),
                        "vertexCount": nav.vertices.len(),
                        "triangleCount": nav.triangles.len(),
                        "edgeLinkCount": nav.edges.len(),
                        "doorCount": nav.doors.len(),
                    }))
                })
                .collect::<Result<_, RpcError>>()?;
            Ok(json!({
                "cellFormKey": form_key_text(&cell),
                "cellEditorId": editor_id.unwrap_or_default(),
                "navmeshCount": items.len(),
                "navmeshes": items,
            }))
        })
    }

    fn read_navmesh_section(&self, args: &[Value], section: &str) -> Result<Value, RpcError> {
        let mesh = key_arg(args, 0, "NavmeshArgumentsMissing", "Navmesh FormKey")?;
        let paging = navmesh_paging(int_arg(args, 1)?, int_arg(args, 2)?)?;
        self.with_state(|env, _| {
            let nav = self
                .read_current_navmesh(env, &mesh)
                .map_err(|e| read_error("NavmeshReadFailed", "NavmeshNotFound", e))?;
            if !nav.has_geometry {
                return Err(RpcError::new(
                    "NavmeshNotFound",
                    format!("Navmesh has no geometry: {}", form_key_text(&mesh)),
                ));
            }
            let mut out = json!({ "navmesh": form_key_text(&mesh), "parent": navmesh_parent_json(&nav) });
            let range = |len: usize| paging.offset.min(len)..len.min(paging.offset.saturating_add(paging.limit));
            let page = match section {
                "vertices" => {
                    let items = nav.vertices[range(nav.vertices.len())]
                        .iter()
                        .enumerate()
                        .map(|(i, v)| json!({ "index": paging.offset + i, "x": v.x, "y": v.y, "z": v.z }))
                        .collect();
                    page_json(items, nav.vertices.len(), paging.offset)
                }
                "triangles" => {
                    let lib = self.runtime.library.as_ref().ok_or_else(needs_env)?;
                    let items = nav.triangles[range(nav.triangles.len())]
                        .iter()
                        .enumerate()
                        .map(|(i, t)| {
                            let extra = (0..3)
                                .map(|edge| lib.navmesh_edge_is_extra(t.flags, edge))
                                .collect::<Result<Vec<bool>, _>>()
                                .map_err(|e| crate::cell_session::rpc_error("NavmeshReadFailed", &e))?;
                            Ok(json!({
                                "index": paging.offset + i,
                                "vertices": t.vertices,
                                "edges": t.edges,
                                "extraEdge": extra,
                                "clearance": t.clearance,
                                "traversal": t.traversal,
                                "flags": t.flags,
                            }))
                        })
                        .collect::<Result<_, RpcError>>()?;
                    page_json(items, nav.triangles.len(), paging.offset)
                }
                _ => {
                    let edges: Vec<Value> = nav
                        .edges
                        .iter()
                        .enumerate()
                        .map(|(i, e)| {
                            json!({
                                "index": i,
                                "type": e.link_type,
                                "navmesh": e.navmesh.as_ref().map(form_key_text).unwrap_or_default(),
                                "triangle": e.triangle,
                                "edge": e.edge,
                            })
                        })
                        .collect();
                    let doors: Vec<Value> = nav
                        .doors
                        .iter()
                        .map(|d| {
                            json!({
                                "triangle": d.triangle,
                                "crc": d.crc,
                                "door": d.door.as_ref().map(form_key_text).unwrap_or_default(),
                            })
                        })
                        .collect();
                    out["edgeLinks"] = Value::Array(edges);
                    out["doors"] = Value::Array(doors);
                    return Ok(out);
                }
            };
            if let (Some(target), Value::Object(fields)) = (out.as_object_mut(), page) {
                target.extend(fields);
            }
            Ok(out)
        })
    }

    fn read_cell_land(&self, args: &[Value]) -> Result<Value, RpcError> {
        let cell = key_arg(args, 0, "CellMissing", "Cell FormKey")?;
        self.with_state(|env, _| {
            require_record(env, &cell, &CELL_RECORD)?;
            let (source, land) = match self.patch_land(env, &cell)? {
                Some((source, heights, _)) => (Some(source), Some(heights)),
                None => {
                    let read = env.cell_land_heights(&cell);
                    (None, read.map_err(|e| read_error("CellLandReadFailed", "CellNotFound", e))?)
                }
            };
            let land = land.ok_or_else(|| {
                RpcError::new(
                    "CellLandMissing",
                    format!("{} has no LAND landscape record", form_key_text(&cell)),
                )
            })?;
            if !land.has_heights {
                return Err(RpcError::new(
                    "CellLandMalformed",
                    format!("The LAND of {} has no readable height data", form_key_text(&cell)),
                ));
            }
            self.show_land(&cell, ShownLand::heights(&land));
            let mut reply = land_json(&cell, &land);
            reply["source"] = json!(source);
            Ok(reply)
        })
    }

    fn read_cell_land_paint(&self, args: &[Value]) -> Result<Value, RpcError> {
        let cell = key_arg(args, 0, "CellMissing", "Cell FormKey")?;
        self.with_state(|env, _| {
            require_record(env, &cell, &CELL_RECORD)?;
            let paint = match self.patch_land(env, &cell)? {
                Some((_, _, paint)) => Some(paint),
                None => env.cell_land_paint(&cell).map_err(|e| read_error("CellLandReadFailed", "CellNotFound", e))?,
            }
            .ok_or_else(|| {
                RpcError::new(
                    "CellLandMissing",
                    format!("{} has no LAND landscape record", form_key_text(&cell)),
                )
            })?;
            self.show_land(&cell, ShownLand::paint(&paint));
            Ok(land_paint_json(&cell, &paint, |key| {
                key.as_ref()
                    .and_then(|k| env.record_summary_of(k).ok())
                    .and_then(|s| s.editor_id)
                    .unwrap_or_default()
            }))
        })
    }

    fn read_land_texture_diffuse(&self, args: &[Value]) -> Result<Value, RpcError> {
        let texture = key_arg(args, 0, "InvalidArgument", "Texture FormKey")?;
        self.with_state(|env, _| {
            let diffuse = env
                .land_texture_diffuse(&texture)
                .map_err(|e| read_error("CellLandReadFailed", "TextureNotFound", e))?;
            Ok(json!({ "texture": form_key_text(&texture), "diffuse": diffuse.unwrap_or_default() }))
        })
    }

    fn read_world_properties(&self, args: &[Value]) -> Result<Value, RpcError> {
        let world = key_arg(args, 0, "WorldMissing", "Worldspace FormKey")?;
        self.with_state(|env, _| {
            require_record(env, &world, &WORLD_RECORD)?;
            let info = env
                .worldspace_info(&world)
                .map_err(|e| read_error("WorldPropertiesReadFailed", "WorldNotFound", e))?;
            Ok(world_properties_json(&world, &info))
        })
    }

    fn read_reference_details(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = key_arg(args, 0, "ReferenceFormKeyMissing", "Reference FormKey")?;
        self.with_state(|env, _| reference_details(env, &key))
    }

    pub(crate) fn invoke_reads(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetPlacedReferences" => self.read_placed_references(args),
            "GetPlacedReferencesAtGrid" => self.read_placed_references_at_grid(args),
            "GetCellProperties" => self.read_cell_properties(args),
            "ResolveWorldspace" => self.read_resolve_worldspace(args),
            "ResolveWorldspaceId" => self.read_resolve_worldspace_id(args),
            "SearchCells" => self.read_search(args, "CELL", SEARCH_CELL_LIMIT),
            "SearchWorldspaces" => self.read_search(args, "WRLD", SEARCH_WORLD_LIMIT),
            "GetReferenceDetails" => self.read_reference_details(args),
            "GetNavmeshInfo" => self.read_navmesh_info(args),
            "GetNavmeshVertices" => self.read_navmesh_section(args, "vertices"),
            "GetNavmeshTriangles" => self.read_navmesh_section(args, "triangles"),
            "GetNavmeshLinks" => self.read_navmesh_section(args, "links"),
            "GetCellLand" => self.read_cell_land(args),
            "GetCellLandPaint" => self.read_cell_land_paint(args),
            "GetLandTextureDiffuse" => self.read_land_texture_diffuse(args),
            "GetWorldProperties" => self.read_world_properties(args),
            _ => self.invoke_tools(method, args),
        }
    }
}

#[cfg(test)]
#[path = "cell_read_target_tests.rs"]
pub(crate) mod tests;
