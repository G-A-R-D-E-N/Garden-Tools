use std::collections::HashMap;
use std::fs::Permissions;
use std::path::{Path, PathBuf};

use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::RadicleError;
use serde_json::{Map, Value, json};

use crate::assets_extract::RESERVED_WIN_NAMES;
use crate::rpc::RpcError;
use crate::workspace_session::{
    canonicalize_workspace_path, normalize_session_key, parse_form_key, WorkspaceSession,
};
use crate::workspace_tables::{apply_table_deltas_atomic, verify_table_deltas_precondition, TableFileDelta};
use crate::workspace_target::WorkspaceTarget;
use crate::write_guard::is_path_inside_directory;

const MAX_SOURCE_BYTES: u64 = 4 * 1024 * 1024;
const MAX_PEX_BYTES: u64 = 64 * 1024 * 1024;

struct Call {
    error: &'static str,
    plugin: String,
    form_key: String,
    script: String,
    output_dir: String,
    imports_dir: String,
    request: Map<String, Value>,
}

struct Folders {
    output: PathBuf,
    imports: Vec<PathBuf>,
}

type FragmentFile = Option<(Vec<u8>, Permissions)>;

fn parse_call(method: &str, args: &[Value]) -> Result<Call, RpcError> {
    let (kind, error, numbers): (&str, &'static str, &[&str]) = match method {
        "SetQuestFragment" => ("quest", "QuestFragmentFailed", &["stage", "index"]),
        "SetInfoFragmentCode" => ("info", "InfoFragmentFailed", &["slot"]),
        "SetSceneFragmentCode" => ("scene", "SceneFragmentFailed", &["phase", "slot"]),
        "SetPackageFragmentCode" => ("package", "PackageFragmentFailed", &["slot"]),
        "SetTerminalFragmentCode" => ("terminal", "TerminalFragmentFailed", &["slot"]),
        "SetPerkFragmentCode" => ("perk", "PerkFragmentFailed", &["slot"]),
        _ => return Err(RpcError::unknown_method("workspace", method)),
    };
    let invalid = || RpcError::new(error, "invalid fragment arguments");
    let text = |i: usize| args.get(i).and_then(Value::as_str).map(str::to_string).ok_or_else(invalid);
    let base = 2 + numbers.len();
    let mut request = Map::new();
    for (offset, name) in numbers.iter().enumerate() {
        let value = args.get(2 + offset).filter(|v| v.is_i64() || v.is_u64()).ok_or_else(invalid)?;
        request.insert((*name).to_string(), value.clone());
    }
    let payload = args.get(base + 3).ok_or_else(invalid)?;
    if kind == "quest" {
        request.insert("actions".into(), payload.clone());
    } else {
        request.insert("code".into(), payload.clone());
        request.insert("kmyQuest".into(), args.get(base + 4).cloned().unwrap_or(Value::Null));
    }
    let script = text(base)?;
    request.insert("kind".into(), kind.into());
    request.insert("script".into(), script.clone().into());
    Ok(Call {
        error,
        plugin: text(0)?,
        form_key: text(1)?,
        script,
        output_dir: text(base + 1)?,
        imports_dir: text(base + 2)?,
        request,
    })
}

// Constraint: the name becomes a file name, so no namespaces, separators or device names.
fn script_name_problem(name: &str) -> Option<&'static str> {
    if name.contains(':') {
        return Some("namespaced fragment scripts are not supported");
    }
    if name.is_empty() {
        return Some("fragment script name is empty");
    }
    if !name.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_') {
        return Some("fragment script name must use only ASCII letters, digits and underscore");
    }
    RESERVED_WIN_NAMES
        .iter()
        .any(|reserved| reserved.eq_ignore_ascii_case(name))
        .then_some("fragment script name is a reserved device name")
}

fn trusted_folder(raw: &str, roots: &[PathBuf], game_data: &[PathBuf]) -> Option<PathBuf> {
    let folder = canonicalize_workspace_path(&std::fs::canonicalize(raw.trim()).ok()?);
    let trusted = folder.is_dir()
        && roots.iter().any(|root| is_path_inside_directory(&folder, root))
        && !game_data.iter().any(|data| is_path_inside_directory(&folder, data));
    trusted.then_some(folder)
}

// Data/Scripts/Source/Base or User, only when it is a real folder there and not a link elsewhere.
fn vanilla_folder(game_data: Option<&Path>, leaf: &str) -> Option<PathBuf> {
    let data = canonicalize_workspace_path(&std::fs::canonicalize(game_data?).ok()?);
    let expected = data.join("Scripts").join("Source").join(leaf);
    let folder = canonicalize_workspace_path(&std::fs::canonicalize(&expected).ok()?);
    let in_place = folder.to_string_lossy().eq_ignore_ascii_case(&expected.to_string_lossy());
    (in_place && folder.is_dir()).then_some(folder)
}

// A fragment file is a regular file or absent; links are never followed.
fn read_fragment_file(path: &Path, limit: u64) -> Result<FragmentFile, String> {
    let meta = match std::fs::symlink_metadata(path) {
        Ok(meta) => meta,
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(format!("cannot read {}: {e}", path.display())),
    };
    if !meta.is_file() {
        return Err(format!("unsafe output path: {}", path.display()));
    }
    if meta.permissions().readonly() {
        return Err(format!("{} is read-only", path.display()));
    }
    if meta.len() > limit {
        return Err(format!("{} is too large", path.display()));
    }
    let bytes = std::fs::read(path).map_err(|e| format!("cannot read {}: {e}", path.display()))?;
    Ok(Some((bytes, meta.permissions())))
}

// Reuses the path the session already tracks, so another spelling of a name is not a second file.
fn tracked_path(session: &WorkspaceSession, candidate: PathBuf) -> PathBuf {
    let key = normalize_session_key(&candidate);
    session
        .saved_table_snapshots
        .keys()
        .find(|path| normalize_session_key(path) == key)
        .cloned()
        .unwrap_or(candidate)
}

fn staged_elsewhere(sessions: &HashMap<String, WorkspaceSession>, own: &str, files: &[&Path]) -> bool {
    let keys: Vec<String> = files.iter().map(|path| normalize_session_key(path)).collect();
    sessions
        .iter()
        .filter(|(key, session)| key.as_str() != own && session.dirty_tracker.is_dirty())
        .any(|(_, session)| {
            session
                .written_tables
                .changed_since_save(&session.saved_table_snapshots)
                .any(|(path, _)| keys.contains(&normalize_session_key(path)))
        })
}

fn delta(path: PathBuf, before: FragmentFile, after: Vec<u8>) -> TableFileDelta {
    let (before, permissions) = match before {
        Some((bytes, permissions)) => (Some(bytes), Some(permissions)),
        None => (None, None),
    };
    TableFileDelta { path, before, after: Some(after), permissions, unrecorded: false }
}

fn write_deltas(deltas: &[TableFileDelta], kind: &str) -> Result<(), RpcError> {
    verify_table_deltas_precondition(deltas, false)?;
    apply_table_deltas_atomic(deltas, false).map_err(|err| match apply_table_deltas_atomic(deltas, true) {
        Ok(()) => RpcError::new(kind, err),
        Err(restore) => RpcError::new(kind, format!("{err} (restore also failed: {restore})")),
    })
}

// A quit without Save leaves the files behind, so these refusals name what to delete.
fn name_leftovers(mut error: RpcError, source: &Path, pex: &Path) -> RpcError {
    if error.message.contains("files are not bound to this") || error.message.contains("source and PEX must both") {
        error.message = format!(
            "{}. If an edit that was never saved left them, delete {} and {}, then write the fragment again",
            error.message,
            source.display(),
            pex.display()
        );
    }
    error
}

fn authoring_error(kind: &str, error: RadicleError) -> RpcError {
    match error {
        RadicleError::Api { detail, .. } => match detail.split_once(": ") {
            Some((name, message)) if name.starts_with("Unmanaged") => RpcError::new(name, message),
            _ => RpcError::new(kind, detail),
        },
        other => RpcError::new(kind, other.to_string()),
    }
}

impl WorkspaceTarget {
    pub(crate) fn write_fragment(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let mut call = parse_call(method, args)?;
        let kind = call.error;
        let fail = |message: &str| RpcError::new(kind, message);
        if let Some(problem) = script_name_problem(&call.script) {
            return Err(fail(problem));
        }
        let (local_id, owner) = parse_form_key(&call.form_key)?;
        let plugin_path = self.resolve_plugin_path(&call.plugin)?;
        let (lib, _) = self.preflight_plugin_edit(&plugin_path, kind)?;
        let folders = self.fragment_folders(&call)?;

        let session_key = normalize_session_key(&plugin_path);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        self.ensure_session_open(&mut sessions, &plugin_path)?;
        let open = &sessions[&session_key];
        let source_path = tracked_path(open, folders.output.join(format!("{}.psc", call.script)));
        let pex_path = tracked_path(open, folders.output.join(format!("{}.pex", call.script)));
        if staged_elsewhere(&sessions, &session_key, &[&source_path, &pex_path]) {
            return Err(fail("fragment output is already staged by another plugin; save or discard it first"));
        }
        let source = read_fragment_file(&source_path, MAX_SOURCE_BYTES).map_err(|e| fail(&e))?;
        let pex = read_fragment_file(&pex_path, MAX_PEX_BYTES).map_err(|e| fail(&e))?;
        if source.is_some() != pex.is_some() {
            let error = fail("source and PEX must both exist or both be absent");
            return Err(name_leftovers(error, &source_path, &pex_path));
        }
        let imports: Vec<Value> = folders.imports.iter().map(|p| p.to_string_lossy().into_owned().into()).collect();
        call.request.insert("imports".into(), imports.into());
        call.request.insert("sourceName".into(), source_path.to_string_lossy().into_owned().into());
        let request = Value::Object(call.request).to_string();
        let paths = (source_path.to_string_lossy().into_owned(), pex_path.to_string_lossy().into_owned());

        let session = sessions.get_mut(&session_key).expect("session checked above");
        let (function, deltas) = session.run_transactional_rpc_with_rollback(
            lib,
            |plugin| {
                let key = FormKeyRef { plugin: &owner, local_id };
                let current = source.as_ref().map(|(bytes, _)| bytes.as_slice());
                let authored = plugin
                    .author_fragment(key, &request, current)
                    .map_err(|e| name_leftovers(authoring_error(kind, e), &source_path, &pex_path))?;
                if authored.source.len() as u64 > MAX_SOURCE_BYTES || authored.pex.len() as u64 > MAX_PEX_BYTES {
                    return Err(fail("fragment output is too large"));
                }
                let deltas = vec![delta(source_path, source, authored.source), delta(pex_path, pex, authored.pex)];
                write_deltas(&deltas, kind)?;
                Ok(((authored.function, deltas), true))
            },
            |done: &(String, Vec<TableFileDelta>)| apply_table_deltas_atomic(&done.1, true),
        )?;
        session.attach_last_table_deltas(deltas);
        Ok(json!({ "script": call.script, "function": function, "source": paths.0, "pex": paths.1 }))
    }

    // Constraint: reads env_state, so it must run before the sessions lock is taken.
    fn fragment_folders(&self, call: &Call) -> Result<Folders, RpcError> {
        let roots = self.allowed_roots();
        let data = self.active_game_data_dir();
        let data = data.as_deref();
        let refused = self.game_data_dirs();
        let output = trusted_folder(&call.output_dir, &roots, &refused)
            .ok_or_else(|| RpcError::new(call.error, "output directory is outside trusted writable roots"))?;
        let vanilla: Vec<PathBuf> = ["Base", "User"].iter().filter_map(|leaf| vanilla_folder(data, leaf)).collect();
        let imports = trusted_folder(&call.imports_dir, &roots, &refused)
            .or_else(|| {
                let wanted = canonicalize_workspace_path(&std::fs::canonicalize(call.imports_dir.trim()).ok()?);
                let key = normalize_session_key(&wanted);
                vanilla.iter().find(|folder| normalize_session_key(folder) == key).cloned()
            })
            .ok_or_else(|| RpcError::new(call.error, "import directory is outside trusted writable roots"))?;
        let mut all = vec![imports];
        all.extend(vanilla);
        Ok(Folders { output, imports: all })
    }
}

#[cfg(test)]
#[path = "fragment_files_tests.rs"]
mod session_tests;

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_plain_script_names_become_files() {
        assert!(script_name_problem("QF_MyQuest_01").is_none());
        for bad in ["", "Ns:Script", "..\\x", "a/b", "a.psc", "CON", "lpt9"] {
            assert!(script_name_problem(bad).is_some(), "{bad}");
        }
    }

    #[test]
    fn leftover_refusals_name_both_files() {
        let (source, pex) = (Path::new("A.psc"), Path::new("A.pex"));
        let unbound = RpcError::new("QuestFragmentFailed", "existing fragment files are not bound to this quest");
        let named = name_leftovers(unbound, source, pex).message;
        assert!(named.contains("delete A.psc and A.pex"), "{named}");
        let other = name_leftovers(RpcError::new("QuestFragmentFailed", "quest stage not found"), source, pex);
        assert_eq!(other.message, "quest stage not found");
    }

    #[test]
    fn folders_outside_the_roots_or_inside_game_data_are_refused() {
        let root = std::env::temp_dir().join(format!("fo4ide-fragment-{}", std::process::id()));
        let data = root.join("Data");
        std::fs::create_dir_all(data.join("Scripts").join("Source").join("User")).unwrap();
        std::fs::create_dir_all(root.join("mod")).unwrap();
        let roots = [root.clone()];
        let raw = |p: &Path| p.to_string_lossy().into_owned();
        let game_data = [root.join("Other"), data.clone()];
        assert!(trusted_folder(&raw(&root.join("mod")), &roots, &game_data).is_some());
        assert!(trusted_folder(&raw(&data), &roots, &game_data).is_none());
        assert!(trusted_folder(&raw(&root), &[data.clone()], &[]).is_none());
        assert!(vanilla_folder(Some(&data), "User").is_some());
        assert!(vanilla_folder(Some(&data), "Base").is_none());
        std::fs::remove_dir_all(&root).unwrap();
    }
}
