use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::ffi_util::text;
use crate::records::{RadicleFormKey, RadicleRecord};
use crate::EnvHandle;

#[derive(Debug, Clone, PartialEq)]
pub struct RaceSubgraph {
    pub actor_keywords: Vec<Option<(String, u32)>>,
    pub target_keywords: Vec<Option<(String, u32)>>,
    pub behavior_graph: Option<String>,
    pub path_prefixes: Vec<String>,
    pub role: u16,
    pub perspective: u16,
}

#[repr(C)]
pub(crate) struct RawRaceSubgraph {
    actor_keywords: *const RadicleFormKey,
    actor_keyword_count: usize,
    target_keywords: *const RadicleFormKey,
    target_keyword_count: usize,
    behavior_graph: *const c_char,
    path_prefixes: *const *const c_char,
    path_prefix_count: usize,
    role: u16,
    perspective: u16,
}

#[repr(C)]
pub(crate) struct RawRaceSubgraphs {
    rows: *const RawRaceSubgraph,
    count: usize,
    internal: *mut std::ffi::c_void,
}

type FnRaceDecode = unsafe extern "C" fn(
    *const crate::raw::RadicleEnv,
    *const RadicleRecord,
    *mut *const RawRaceSubgraphs,
) -> i32;
type FnRaceFree = unsafe extern "C" fn(*const RawRaceSubgraphs);

impl EnvHandle {
    pub fn race_subgraphs(&self, plugin: &str, local_id: u32) -> Result<Vec<RaceSubgraph>> {
        let race = self.lib.inner.hkx_race.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_race_subgraphs_decode",
        })?;
        let winner = self
            .lib
            .inner
            .records
            .env_winner
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_winner",
            })?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut record: *const RadicleRecord = ptr::null();
        self.lib.check_status(unsafe { winner(self.raw, key, &mut record) })?;
        let mut rows: *const RawRaceSubgraphs = ptr::null();
        self.lib
            .check_status(unsafe { (race.decode)(self.raw, record, &mut rows) })?;
        if rows.is_null() {
            return Ok(Vec::new());
        }
        let keys = |ptr: *const RadicleFormKey, count: usize| -> Vec<Option<(String, u32)>> {
            if ptr.is_null() {
                return Vec::new();
            }
            unsafe { std::slice::from_raw_parts(ptr, count) }
                .iter()
                .map(|k| (!k.plugin.is_null()).then(|| (unsafe { text(k.plugin) }, k.local_id)))
                .collect()
        };
        let out = unsafe {
            let list = &*rows;
            let items = if list.rows.is_null() {
                &[][..]
            } else {
                std::slice::from_raw_parts(list.rows, list.count)
            };
            items
                .iter()
                .map(|row| RaceSubgraph {
                    actor_keywords: keys(row.actor_keywords, row.actor_keyword_count),
                    target_keywords: keys(row.target_keywords, row.target_keyword_count),
                    behavior_graph: (!row.behavior_graph.is_null()).then(|| text(row.behavior_graph)),
                    path_prefixes: if row.path_prefixes.is_null() {
                        Vec::new()
                    } else {
                        std::slice::from_raw_parts(row.path_prefixes, row.path_prefix_count)
                            .iter()
                            .map(|&p| text(p))
                            .collect()
                    },
                    role: row.role,
                    perspective: row.perspective,
                })
                .collect()
        };
        unsafe { (race.free)(rows) };
        Ok(out)
    }
}

pub(crate) struct RaceFns {
    pub(crate) decode: FnRaceDecode,
    pub(crate) free: FnRaceFree,
}

impl RaceFns {
    pub(crate) fn load(library: &libloading::Library) -> Option<Self> {
        unsafe {
            Some(Self {
                decode: crate::try_load_sym(library, "radicle_race_subgraphs_decode")?,
                free: crate::try_load_sym(library, "radicle_race_subgraphs_free")?,
            })
        }
    }
}
