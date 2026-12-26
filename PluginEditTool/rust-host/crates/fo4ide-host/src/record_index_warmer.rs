use std::path::PathBuf;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;

use crate::record_index::{IndexedRecord, RecordIndex};
use crate::runtime::{FileStamp, RadicleRuntime};

fn extract_plugin_records_if_needed(
    runtime: &RadicleRuntime,
    index: &RecordIndex,
    idx: usize,
) -> Option<(PathBuf, String, FileStamp, Vec<IndexedRecord>)> {
    let guard = runtime.env_state.read().expect("env_state lock poisoned");
    let env = guard.env.as_ref()?;
    let plugin = guard.plugins.get(idx)?;
    let stamp = guard.plugin_stamps.get(idx)?.as_ref()?.clone();
    let path = PathBuf::from(&plugin.path);
    if matches!(index.try_is_plugin_indexed_with_stamp(&path, &stamp), Ok(Some(true))) {
        return None;
    }
    let records = env
        .plugin_records(idx)
        .map_err(|err| {
            tracing::debug!(plugin = %plugin.filename, error = %err, "Skipping background index warm");
        })
        .ok()?;
    let indexed = records.iter().map(IndexedRecord::from_record_info).collect();
    Some((path, plugin.filename.clone(), stamp, indexed))
}

pub(crate) fn spawn_background_index_warm(
    runtime: RadicleRuntime,
    index: Arc<RecordIndex>,
    generation: Arc<AtomicU64>,
) {
    let my_gen = generation.fetch_add(1, Ordering::SeqCst) + 1;
    let _ = std::thread::Builder::new()
        .name("fo4ide-record-index".to_string())
        .spawn(move || {
            let plugin_count = runtime
                .env_state
                .read()
                .expect("env_state lock poisoned")
                .plugins
                .len();
            for idx in 0..plugin_count {
                if generation.load(Ordering::Acquire) != my_gen {
                    break;
                }
                let Some((path, filename, stamp, records)) =
                    extract_plugin_records_if_needed(&runtime, &index, idx)
                else {
                    continue;
                };
                if generation.load(Ordering::Acquire) != my_gen {
                    break;
                }
                if let Err(err) =
                    index.ensure_plugin_indexed_with_stamp(&path, &filename, &stamp, || Ok(records))
                {
                    tracing::warn!(plugin = %filename, error = %err, "Background SQLite record index warm failed");
                }
            }
        });
}
