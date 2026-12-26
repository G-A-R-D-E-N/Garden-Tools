use std::path::Path;
use std::sync::{Mutex, PoisonError};

use radicle_ffi::cell_tools::{TerrainCell, TerrainLayer};
use serde_json::{json, Value};

use crate::base64;
use crate::cell_read_target::{id_arg, int_arg, read_error};
use crate::cell_session::{form_key_text, rpc_error};
use crate::cell_target::CellTarget;
use crate::cell_tools_args::heightmap_options;
use crate::file_guard::FileGuard;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::tool_util::names_stream;

const TERRAIN_MAX_RADIUS: i64 = 4;
const TERRAIN_DEFAULT_LAYERS: i64 = 4;
const TERRAIN_MAX_LAYERS: i64 = 8;
const HEIGHTMAP_EXTENSIONS: [&str; 3] = ["png", "raw", "r16"];
// Constraint: must match the sidecar Radicle writes beside the image (c_api_heightmap.cpp).
const HEIGHTMAP_SIDECAR_SUFFIX: &str = ".heightmap.json";
// Constraint: held from the existence check until Radicle has written; its writes replace.
static NEW_HEIGHTMAP_EXPORT: Mutex<()> = Mutex::new(());

fn float_base64(values: &[f32]) -> String {
    let bytes: Vec<u8> = values.iter().flat_map(|v| v.to_le_bytes()).collect();
    base64::encode(&bytes)
}

fn weight_base64(values: &[f32]) -> String {
    let bytes: Vec<u8> = values.iter().map(|w| (w.clamp(0.0, 1.0) * 255.0).round() as u8).collect();
    base64::encode(&bytes)
}

fn layer_json(layer: &TerrainLayer) -> Value {
    json!({ "diffuse": layer.diffuse, "weights": weight_base64(&layer.weights) })
}

fn terrain_cell_json(cell: &TerrainCell) -> Value {
    let colors = (!cell.colors.is_empty()).then(|| base64::encode(&cell.colors));
    json!({
        "gridX": cell.grid_x,
        "gridY": cell.grid_y,
        "cellFormKey": form_key_text(&cell.cell),
        "heights": float_base64(&cell.heights),
        "colors": colors,
        "layers": cell.layers.iter().map(layer_json).collect::<Vec<_>>(),
    })
}

fn grid_arg(args: &[Value], index: usize, code: &str) -> Result<i32, RpcError> {
    int_arg(args, index)?
        .and_then(|n| i32::try_from(n).ok())
        .ok_or_else(|| RpcError::new(code, format!("argument {index} must be a cell coordinate")))
}

impl CellTarget {
    pub(crate) fn invoke_world_tools(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetWorldTerrain" => self.world_terrain(args),
            "GetDistantLand" => self.distant_land(args),
            "ExportWorldHeightmap" => self.export_heightmap(args),
            _ => self.invoke_writes(method, args),
        }
    }

    fn world_terrain(&self, args: &[Value]) -> Result<Value, RpcError> {
        const MISSING: &str = "WorldTerrainArgumentsMissing";
        let id = id_arg(args, 0, MISSING, "Worldspace")?;
        let center = (grid_arg(args, 1, MISSING)?, grid_arg(args, 2, MISSING)?);
        let radius = grid_arg(args, 3, MISSING)?;
        if !(0..=TERRAIN_MAX_RADIUS).contains(&i64::from(radius)) {
            return Err(RpcError::new("WorldTerrainRadiusInvalid", "radius must be 0-4 cells"));
        }
        let max_layers = int_arg(args, 4)?
            .unwrap_or(TERRAIN_DEFAULT_LAYERS)
            .clamp(1, TERRAIN_MAX_LAYERS) as i32;
        self.with_state(|env, _| {
            let world = Self::world_from_id(env, &id)?;
            let terrain = env
                .world_terrain(&world, center, radius, max_layers)
                .map_err(|e| read_error("WorldTerrainReadFailed", "WorldNotFound", e))?;
            Ok(json!({
                "worldspace": form_key_text(&world),
                "centerX": center.0,
                "centerY": center.1,
                "radius": radius,
                "malformedCells": terrain.malformed_cells,
                "cells": terrain.cells.iter().map(terrain_cell_json).collect::<Vec<_>>(),
            }))
        })
    }

    fn distant_land(&self, args: &[Value]) -> Result<Value, RpcError> {
        const MISSING: &str = "DistantLandArgumentsMissing";
        let id = id_arg(args, 0, MISSING, "Worldspace")?;
        let level = grid_arg(args, 1, MISSING)?;
        let origin = (grid_arg(args, 2, MISSING)?, grid_arg(args, 3, MISSING)?);
        if level != 4 && level != 8 {
            return Err(RpcError::new("DistantLandLevelInvalid", "level must be 4 or 8"));
        }
        self.with_state(|env, _| {
            let world = Self::world_from_id(env, &id)?;
            let tile = env
                .distant_land(&world, level, origin)
                .map_err(|e| read_error("DistantLandReadFailed", "WorldNotFound", e))?;
            let mut out = json!({
                "worldspace": form_key_text(&world),
                "level": level,
                "originX": origin.0,
                "originY": origin.1,
                "landCells": tile.land_cells,
                "malformedCells": tile.malformed_cells,
            });
            if tile.land_cells > 0 {
                out["side"] = json!(tile.side);
                out["heights"] = json!(float_base64(&tile.heights));
                out["colors"] = json!(base64::encode(&tile.colors));
                out["texture"] = json!(tile.texture);
            }
            Ok(out)
        })
    }

    /// `options.format` picks the encoding, not the name, so the name alone decides what may be overwritten.
    fn check_export_target(&self, path: &Path, new_files_only: bool) -> Result<(), RpcError> {
        let extension = path.extension().and_then(|e| e.to_str()).unwrap_or_default();
        if !HEIGHTMAP_EXTENSIONS.iter().any(|known| extension.eq_ignore_ascii_case(known)) {
            return Err(RpcError::new("HeightmapFormatUnknown", "Use a .png, .raw or .r16 file name"));
        }
        if names_stream(path) {
            return Err(RpcError::new("InvalidArguments", "A file name cannot contain ':'"));
        }
        let guard = FileGuard::new(self.runtime.clone(), self.settings.clone());
        if guard.check_write_guard(path, false)?.targets_game_data {
            return Err(RpcError::new("GameDataWriteBlocked", "Export heightmaps outside the game Data folder"));
        }
        if new_files_only {
            OutputPolicy::new(self.runtime.clone(), self.settings.clone()).ensure_inside_roots(path)?;
            let mut sidecar = path.as_os_str().to_os_string();
            sidecar.push(HEIGHTMAP_SIDECAR_SUFFIX);
            if [path, Path::new(&sidecar)].iter().any(|file| file.symlink_metadata().is_ok()) {
                return Err(RpcError::new(
                    "OutputExists",
                    "Export to a new file name; the image or its .heightmap.json already exists",
                ));
            }
        }
        Ok(())
    }

    fn export_heightmap(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = string_arg(args, 0).trim().to_string();
        let path = string_arg(args, 1).trim().to_string();
        if id.is_empty() || path.is_empty() {
            return Err(RpcError::new(
                "HeightmapArgumentsMissing",
                "ExportWorldHeightmap requires a worldspace and an output file path",
            ));
        }
        let options = heightmap_options(args.get(2))?;
        let new_files_only = bool_arg(args, 3);
        let _new_file = new_files_only.then(|| NEW_HEIGHTMAP_EXPORT.lock().unwrap_or_else(PoisonError::into_inner));
        self.check_export_target(Path::new(&path), new_files_only)?;
        self.with_state(|env, _| {
            let world = Self::world_from_id(env, &id)?;
            let text = env
                .export_world_heightmap_json(&world, Path::new(&path), &options)
                .map_err(|e| rpc_error("HeightmapExportFailed", &e))?;
            serde_json::from_str(&text)
                .map_err(|e| RpcError::new("HeightmapExportFailed", e.to_string()))
        })
    }
}
