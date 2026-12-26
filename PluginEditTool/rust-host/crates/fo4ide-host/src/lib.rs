
pub mod app_interop;
mod archive_filter;
mod archive_pack;
mod asset_stack_cache;
pub mod archive_target;
mod asset_pipeline_target;
mod assets_extract;
mod assets_index;
pub mod assets_target;
mod assistant_open_code;
mod assistant_prompt;
mod assistant_target;
mod assistant_transport;
pub mod audio_target;
pub mod voice_target;
pub mod vst3_host;
mod backend_reads;
pub mod backend_target;
mod base64;
mod cell_blueprint_target;
mod cell_edit_args;
mod cell_edit_target;
mod cell_land_target;
mod cell_navmesh_view;
mod cell_ops_target;
mod cell_read_target;
mod cell_region_names;
mod cell_reply_view;
mod cell_session;
pub mod cell_target;
mod cell_tools_args;
mod cell_tools_target;
mod cell_world_target;
mod cell_write_target;
mod classic_plugin_ops;
mod clean_target;
pub mod cli;
mod creations;
pub mod headless;
mod headless_catalog;
mod headless_cdx;
mod headless_env;
mod headless_inspect;
mod headless_psg;
pub mod headless_shape;
#[cfg(test)]
mod headless_tests;
mod debug_checks_run;
mod debug_checks_target;
mod debug_tools_env;
mod debug_tools_host;
mod debug_tools_run;
mod debug_tools_table;
mod debug_tools_target;
mod destructible_actions;
pub mod destructible_target;
pub mod diagnostics;
pub mod diagnostics_target;
pub mod dialogs;
pub mod endpoint;
pub mod events;
mod file_guard;
mod folder_files;
pub mod fomod_target;
pub mod mod_project_target;
pub mod graph_target;
mod hkx_behavior;
mod hkx_graph_edit;
mod hkx_inspect;
mod master_link;
mod output_policy;
mod save_load_order;
mod story_nodes;
mod tool_util;

mod hkx_library;
mod hkx_project;
mod hkx_retarget;
mod hkx_scene;
pub mod hkx_target;
mod image_tools_mcp;
mod image_tools_sources;
mod image_tools_target;
mod image_tools_upscale;
pub mod http;
mod innr_swap_visual;
pub mod lod_target;
pub mod material_target;
pub mod mcp;
mod mcp_catalog;
mod mcp_tools;
mod mod_groups_rpc;
mod mods_target;
mod nif_assets;
mod nif_cloth;
mod nif_collision;
mod nif_io;
mod nif_skin;
mod nif_uv_ops;
mod dialogue_files;
mod dialogue_lip;
mod find_text;
mod fragment_files;
mod nexus_client;
pub mod nexus_target;
#[cfg(test)]
mod nif_hkx_tests;
pub mod nif_target;
mod papyrus_editor;
mod papyrus_find;
pub mod papyrus_lsp;
pub mod papyrus_target;
mod patch_plan;
mod patch_rpc;
pub mod patcherini_target;
mod plugin_reports;
mod plugin_save_guard;
mod plugin_tools;
pub mod preview_target;
pub mod previs_target;
mod quest_conditions;
mod quest_env_reads;
mod quest_list_writes;
mod quest_scene;
mod quest_scripts;
pub mod quest_target;
mod record_details;
pub mod record_index;
mod record_index_warmer;
mod record_matrix;
mod records_filtered;
mod records_flags;
pub mod records_target;
mod reference_tools;
pub mod rpc;
pub mod runtime;
pub mod save_target;
mod script;
mod script_target;
mod session_view;
mod seven_zip;
pub mod settings;
pub mod strings_target;
pub mod swf_target;
mod target_args;
mod targets;
mod tree_rows;
mod typed_records;
mod update_fetch;
mod update_install;
mod update_target;
mod update_zip;
mod workspace_copy;
mod workspace_create;
mod workspace_elements;
mod workspace_elements_bulk;
mod workspace_hook;
mod workspace_plugin_ops;
mod workspace_records;
mod workspace_session;
mod workspace_tables;
pub mod workspace_target;
pub mod write_guard;

use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use dialogs::FileDialogs;
use events::EventBus;
use hkx_target::HkxTarget;
use nif_target::NifTarget;
use rpc::RpcDispatcher;
use runtime::RadicleRuntime;
use settings::{Settings, SettingsStore, SettingsTarget};
use targets::{register_core_targets, register_tool_targets, register_workspace_targets};

#[derive(Clone)]
pub struct HostServices {
    pub config_dir: PathBuf,
    pub host_exe: PathBuf,
    pub runtime: RadicleRuntime,
    pub settings_store: SettingsStore,
    pub settings: Arc<RwLock<Settings>>,
    pub dispatcher: RpcDispatcher,
    pub events: EventBus,
}

fn load_settings_or_defaults(settings_store: &SettingsStore) -> (Settings, Option<String>) {
    match settings_store.load() {
        Ok(settings) => (settings, None),
        Err(err) => {
            tracing::error!(
                path = %settings_store.path().display(),
                error = %err,
                "Failed to parse settings file; running with defaults and blocking saves to avoid data loss"
            );
            let mut fallback = Settings::default();
            fallback.normalize_with_env();
            (fallback, Some(err))
        }
    }
}

impl HostServices {
    pub fn build(
        config_dir: PathBuf,
        explicit_radicle_dll: Option<&Path>,
        host_exe: PathBuf,
    ) -> Result<Self, String> {
        Self::build_with_dialogs(config_dir, explicit_radicle_dll, host_exe, dialogs::no_dialogs())
    }

    pub fn build_with_dialogs(
        config_dir: PathBuf,
        explicit_radicle_dll: Option<&Path>,
        host_exe: PathBuf,
        dialogs: Arc<dyn FileDialogs>,
    ) -> Result<Self, String> {
        let exe_dir = host_exe.parent();
        let runtime = RadicleRuntime::from_discovery(explicit_radicle_dll, exe_dir);
        let settings_store = SettingsStore::new(config_dir.join("settings.json"));
        let (loaded_settings, settings_load_error) = load_settings_or_defaults(&settings_store);
        let settings = Arc::new(RwLock::new(loaded_settings));

        let sessions = Arc::new(workspace_session::SessionStore::default());
        let record_index = match record_index::RecordIndex::open(
            config_dir.join("cache").join("record_index.sqlite"),
        ) {
            Ok(idx) => Some(Arc::new(idx)),
            Err(err) => {
                tracing::warn!(
                    error = %err,
                    "Failed to open SQLite record index; falling back to direct Radicle queries"
                );
                None
            }
        };
        let dispatcher = RpcDispatcher::new();
        register_core_targets(&dispatcher, &runtime, &settings, &sessions, &dialogs, &record_index)?;
        register_tool_targets(&dispatcher, &runtime, &settings, &dialogs)?;
        dispatcher
            .register_target(
                "settings",
                Arc::new(
                    SettingsTarget::new(
                        settings_store.clone(),
                        settings.clone(),
                        runtime.clone(),
                        config_dir.clone(),
                        host_exe.clone(),
                        settings_load_error.clone(),
                    )
                    .with_dialogs(dialogs.clone()),
                ),
            )
            .map_err(|e| e.message)?;
        dispatcher
            .register_target(
                "nif",
                Arc::new(
                    NifTarget::new(runtime.clone(), settings.clone())
                        .with_dialogs(dialogs.clone())
                        .with_workspace(workspace_target::WorkspaceTarget::with_sessions(
                            runtime.clone(),
                            settings.clone(),
                            sessions.clone(),
                        )),
                ),
            )
            .map_err(|e| e.message)?;
        dispatcher
            .register_target(
                "hkx",
                Arc::new(HkxTarget::new(runtime.clone(), settings.clone()).with_dialogs(dialogs.clone())),
            )
            .map_err(|e| e.message)?;
        let mod_groups = mod_groups_rpc::ModGroups::new(settings_store.clone(), settings_load_error);
        let workspace =
            register_workspace_targets(&dispatcher, &runtime, &settings, &sessions, &record_index, mod_groups)?;
        register_analysis_targets(&dispatcher, &runtime, &settings, workspace, &dialogs)?;
        let creations = creations::CreationsTarget::new(config_dir.join("creations")).with_dialogs(dialogs.clone());
        dispatcher
            .register_target("creations", Arc::new(creations))
            .map_err(|e| e.message)?;
        let events = EventBus::default();
        // Constraint: registered last, because the runner captures the backend and records targets.
        let runs = script::ScriptRuns::new(script::dispatcher_host(&dispatcher), events.clone());
        let script = script_target::ScriptTarget::new(config_dir.join("scripts")).with_runner(runs);
        dispatcher
            .register_target("script", Arc::new(script))
            .map_err(|e| e.message)?;

        Ok(Self {
            config_dir,
            host_exe,
            runtime,
            settings_store,
            settings,
            dispatcher,
            events,
        })
    }
}

fn register_analysis_targets(
    dispatcher: &RpcDispatcher,
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
    workspace: Arc<workspace_target::WorkspaceTarget>,
    dialogs: &Arc<dyn FileDialogs>,
) -> Result<(), String> {
    let graph = Arc::new(
        graph_target::GraphTarget::new(runtime.clone(), settings.clone())
            .with_dialogs(dialogs.clone()),
    );
    let patcherini = Arc::new(
        patcherini_target::PatcherIniTarget::with_context(runtime.clone(), settings.clone())
            .with_dialogs(dialogs.clone()),
    );
    let targets: Vec<(&str, Arc<dyn rpc::RpcTarget>)> = vec![
        (
            "previs",
            Arc::new(previs_target::PrevisTarget::new(workspace)),
        ),
        ("lod", Arc::new(lod_target::LodTarget::new(runtime.clone(), settings.clone()))),
        ("graph", graph.clone()),
        ("blueprint", graph),
        ("patcherini", patcherini),
    ];
    for (name, target) in targets {
        dispatcher.register_target(name, target).map_err(|e| e.message)?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn registers_every_target_without_name_collisions() {
        let dir = tempfile::tempdir().unwrap();
        let services =
            HostServices::build(dir.path().to_path_buf(), None, PathBuf::from("fo4ide-host")).unwrap();
        let names = services.dispatcher.target_names();
        for expected in ["diagnostics", "patcherini", "graph", "blueprint", "previs", "lod", "destructible", "creations"] {
            assert!(names.iter().any(|n| n == expected), "missing target {expected}");
        }
    }
}
