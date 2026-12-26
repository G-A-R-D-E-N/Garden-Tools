
use std::path::PathBuf;

use thiserror::Error;

use crate::raw::RadicleStatus;

#[derive(Debug, Error)]
pub enum RadicleError {
    #[error("failed to load Radicle library at {path}: {source}")]
    LibraryLoad {
        path: PathBuf,
        #[source]
        source: libloading::Error,
    },

    #[error("missing required symbol '{symbol}' in Radicle library: {source}")]
    MissingSymbol {
        symbol: &'static str,
        #[source]
        source: libloading::Error,
    },

    #[error("Radicle ABI major mismatch: expected {expected_major}.x, found {actual_major}.{actual_minor}")]
    AbiMismatch {
        expected_major: u32,
        actual_major: u32,
        actual_minor: u32,
    },

    #[error("Radicle optional capability '{capability}' is not exported by the loaded library")]
    UnsupportedCapability { capability: &'static str },

    #[error("string contains an interior NUL byte: {0}")]
    InteriorNul(#[from] std::ffi::NulError),

    #[error("path cannot be represented losslessly for Radicle C API: {path}")]
    InvalidPath { path: PathBuf },

    #[error("{code}: {detail}")]
    Refused { code: &'static str, detail: String },

    #[error("Radicle C API error ({status:?}): {detail}")]
    Api {
        status: RadicleStatus,
        detail: String,
    },
}

pub type Result<T> = std::result::Result<T, RadicleError>;
