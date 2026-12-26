//! RPC target registration for the host. Keeps `lib.rs` to service wiring only.

use std::sync::{Arc, RwLock};

use serde_json::Value;

use crate::{
    app_interop::{AppInteropTarget, AppTarget},
    archive_target::ArchiveTarget,
    asset_pipeline_target::AssetPipelineTarget,
    assets_target::AssetsTarget,
    assistant_target::AssistantTarget,
    audio_target::AudioTarget,
    backend_target::BackendTarget,
    cell_target::CellTarget,
    diagnostics_target::DiagnosticsTarget,
    dialogs::FileDialogs,
    fomod_target::FomodTarget,
    image_tools_target::ImageToolsTarget,
    material_target::MaterialTarget,
    mod_groups_rpc::ModGroups,
    mod_project_target::ModProjectTarget,
    mods_target::ModsTarget,
    nexus_target::NexusTarget,
    papyrus_target::PapyrusTarget,
    preview_target::PreviewTarget,
    quest_target::QuestTarget,
    record_index::RecordIndex,
    records_target::RecordsTarget,
    rpc::{RpcDispatcher, RpcError, RpcTarget},
    runtime::RadicleRuntime,
    save_target::SaveTarget,
    settings::Settings,
    strings_target::StringsTarget,
    swf_target::SwfTarget,
    workspace_session::SessionStore,
    workspace_target::WorkspaceTarget,
};

pub(crate) fn register_core_targets(
    dispatcher: &RpcDispatcher,
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
    sessions: &Arc<SessionStore>,
    dialogs: &Arc<dyn FileDialogs>,
    record_index: &Option<Arc<RecordIndex>>,
) -> Result<(), String> {
    dispatcher
        .register_target("app", Arc::new(AppTarget::new(runtime.clone()).with_dialogs(dialogs.clone())))
        .map_err(|e| e.message)?;
    dispatcher
        .register_target(
            "appInterop",
            Arc::new(
                AppInteropTarget::new(runtime.clone(), settings.clone())
                    .with_sessions(sessions.clone())
                    .with_dialogs(dialogs.clone())
                    .with_record_index(record_index.clone()),
            ),
        )
        .map_err(|e| e.message)?;
    dispatcher
        .register_target(
            "cell",
            Arc::new(CellTarget::with_sessions(runtime.clone(), sessions.clone()).with_settings(settings.clone())),
        )
        .map_err(|e| e.message)?;
    dispatcher
        .register_target(
            "records",
            Arc::new(
                RecordsTarget::new(runtime.clone())
                    .with_record_index(record_index.clone())
                    .with_sessions(sessions.clone())
                    .with_settings(settings.clone()),
            ),
        )
        .map_err(|e| e.message)
}

pub(crate) fn register_tool_targets(
    dispatcher: &RpcDispatcher,
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
    dialogs: &Arc<dyn FileDialogs>,
) -> Result<(), String> {
    let targets: Vec<(&str, Arc<dyn RpcTarget>)> = vec![
        (
            "papyrus",
            Arc::new(PapyrusTarget::new(runtime.clone(), settings.clone()).with_dialogs(dialogs.clone())),
        ),
        ("assets", Arc::new(AssetsTarget::new(runtime.clone(), settings.clone()))),
        ("archive", Arc::new(ArchiveTarget::new(runtime.clone(), settings.clone()))),
        ("audio", Arc::new(AudioTarget::new(runtime.clone(), settings.clone()).with_dialogs(dialogs.clone()))),
        ("voice", Arc::new(crate::voice_target::VoiceTarget::new(runtime.clone(), settings.clone()))),
        (
            "material",
            Arc::new(MaterialTarget::new(runtime.clone(), settings.clone()).with_dialogs(dialogs.clone())),
        ),
        ("fomod", Arc::new(FomodTarget::new(runtime.clone(), settings.clone()))),
        ("save", Arc::new(SaveTarget::new(runtime.clone(), settings.clone()))),
        ("preview", Arc::new(PreviewTarget::new(runtime.clone(), settings.clone()))),
        (
            "swf",
            Arc::new(SwfTarget::new(runtime.clone(), settings.clone()).with_dialogs(dialogs.clone())),
        ),
        ("diagnostics", Arc::new(DiagnosticsTarget::new(runtime.clone(), settings.clone()))),
        ("nexus", Arc::new(NexusTarget::new(settings.clone()))),
        ("mods", Arc::new(ModsTarget::new(runtime.clone(), settings.clone()))),
        ("assistant", Arc::new(AssistantTarget::new(settings.clone()))),
        ("imageTools", Arc::new(ImageToolsTarget::new(runtime.clone(), settings.clone()))),
    ];
    for (name, target) in targets {
        dispatcher.register_target(name, target).map_err(|e| e.message)?;
    }
    Ok(())
}

pub(crate) fn register_workspace_targets(
    dispatcher: &RpcDispatcher,
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
    sessions: &Arc<SessionStore>,
    record_index: &Option<Arc<RecordIndex>>,
    mod_groups: ModGroups,
) -> Result<Arc<WorkspaceTarget>, String> {
    let workspace = Arc::new(WorkspaceTarget::with_sessions(
        runtime.clone(),
        settings.clone(),
        sessions.clone(),
    ));
    dispatcher
        .register_target(
            "strings",
            Arc::new(StringsTarget::new(runtime.clone(), settings.clone(), &workspace)),
        )
        .map_err(|e| e.message)?;
    dispatcher
        .register_target("workspace", workspace.clone())
        .map_err(|e| e.message)?;
    dispatcher
        .register_target("assetPipeline", Arc::new(AssetPipelineTarget::new(workspace.clone())))
        .map_err(|e| e.message)?;
    dispatcher
        .register_target(
            "destructible",
            Arc::new(crate::destructible_target::DestructibleTarget::new(workspace.clone())),
        )
        .map_err(|e| e.message)?;
    dispatcher
        .register_target("quest", Arc::new(QuestTarget::new(runtime.clone(), workspace.clone())))
        .map_err(|e| e.message)?;
    let mod_project = ModProjectTarget::new(runtime.clone(), settings.clone()).with_workspace(workspace.clone());
    dispatcher
        .register_target("modProject", Arc::new(mod_project))
        .map_err(|e| e.message)?;
    let backend = BackendTarget::new(runtime.clone(), workspace.clone()).with_record_index(record_index.clone());
    let debug_tools = crate::debug_tools_target::DebugToolsTarget::new(runtime.clone(), settings.clone(), dispatcher.clone());
    dispatcher.register_target("debugTools", Arc::new(debug_tools)).map_err(|e| e.message)?;
    // Constraint: debugChecks runs PowerShell, so it exists only when the developer opts in.
    if std::env::var_os("FO4IDE_DEBUG_CHECKS").is_some_and(|value| value == "1") {
        dispatcher
            .register_target("debugChecks", Arc::new(crate::debug_checks_target::DebugChecksTarget::from_environment()))
            .map_err(|e| e.message)?;
    }
    dispatcher
        .register_target("updater", Arc::new(crate::update_target::UpdateTarget::new(runtime, settings.clone(), sessions.clone())))
        .map_err(|e| e.message)?;
    dispatcher
        .register_target("papyrusLog", Arc::new(crate::plugin_reports::PapyrusLogTarget(workspace.clone())))
        .map_err(|e| e.message)?;
    let plugin = Arc::new(PluginTarget { backend, workspace: workspace.clone(), mod_groups });
    for name in ["backend", "masters", "plugin"] {
        dispatcher
            .register_target(name, plugin.clone())
            .map_err(|e| e.message)?;
    }
    Ok(workspace)
}

struct PluginTarget {
    backend: BackendTarget,
    workspace: Arc<WorkspaceTarget>,
    mod_groups: ModGroups,
}

impl RpcTarget for PluginTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "CreateMergedPatch" => self.workspace.create_merged_patch(args),
            "CreateListMergePatch" => self.workspace.create_list_merge_patch(args),
            "CreateFullMergedPatch" => self.workspace.create_full_merged_patch(args),
            _ => self
                .mod_groups
                .invoke(&self.workspace, method, args)
                .or_else(|| crate::typed_records::invoke(&self.backend.runtime, &self.workspace, method, args))
                .or_else(|| crate::plugin_tools::invoke(&self.workspace, method, args))
                .or_else(|| crate::innr_swap_visual::invoke(&self.backend.runtime, &self.workspace, method, args))
                .or_else(|| crate::plugin_reports::invoke(&self.workspace, method, args))
                .or_else(|| crate::classic_plugin_ops::invoke(&self.workspace, method, args))
                .or_else(|| crate::reference_tools::invoke(&self.workspace, method, args))
                .unwrap_or_else(|| self.backend.invoke(method, args)),
        }
    }
}
