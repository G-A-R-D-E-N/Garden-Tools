use std::ffi::{c_char, CString};
use std::ptr;

use crate::{RadicleLibrary, Result};

#[repr(C)]
struct RawWeaponFiles {
    weapon: *const u8,
    weapon_size: usize,
    attachment: *const u8,
    attachment_size: usize,
    skeleton: *const u8,
    skeleton_size: usize,
    clip: *const u8,
    clip_size: usize,
    body: *const u8,
    body_size: usize,
    base_clip: *const u8,
    base_clip_size: usize,
}

#[derive(Debug, Clone, Copy, Default)]
pub struct WeaponFiles<'a> {
    pub weapon: &'a [u8],
    pub attachment: &'a [u8],
    pub skeleton: &'a [u8],
    pub clip: &'a [u8],
    pub body: &'a [u8],
    pub base_clip: &'a [u8],
}

fn part(bytes: &[u8]) -> (*const u8, usize) {
    if bytes.is_empty() {
        (ptr::null(), 0)
    } else {
        (bytes.as_ptr(), bytes.len())
    }
}

impl WeaponFiles<'_> {
    fn raw(&self) -> RawWeaponFiles {
        let (weapon, weapon_size) = part(self.weapon);
        let (attachment, attachment_size) = part(self.attachment);
        let (skeleton, skeleton_size) = part(self.skeleton);
        let (clip, clip_size) = part(self.clip);
        let (body, body_size) = part(self.body);
        let (base_clip, base_clip_size) = part(self.base_clip);
        RawWeaponFiles {
            weapon,
            weapon_size,
            attachment,
            attachment_size,
            skeleton,
            skeleton_size,
            clip,
            clip_size,
            body,
            body_size,
            base_clip,
            base_clip_size,
        }
    }
}

type FnReport = unsafe extern "C" fn(*const RawWeaponFiles, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FnWrite = unsafe extern "C" fn(
    *const RawWeaponFiles,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;

type FnRequest = unsafe extern "C" fn(*const c_char, *mut *mut u8, *mut usize) -> i32;

impl RadicleLibrary {
    pub fn weapon_clips(&self, request: &str) -> Result<String> {
        let call: FnRequest = self.symbol("radicle_nif_weapon_clips_json")?;
        let request = CString::new(request)?;
        self.out_string(|out, size| unsafe { call(request.as_ptr(), out, size) })
    }

    pub fn weapon_clip_read(&self, request: &str) -> Result<Vec<u8>> {
        let call: FnRequest = self.symbol("radicle_nif_weapon_clip_read")?;
        let request = CString::new(request)?;
        self.out_bytes(|out, size| unsafe { call(request.as_ptr(), out, size) })
    }

    pub fn weapon_report(&self, files: WeaponFiles<'_>, request: &str) -> Result<String> {
        let call: FnReport = self.symbol("radicle_nif_weapon_json")?;
        let request = CString::new(request)?;
        let raw = files.raw();
        self.out_string(|out, size| unsafe { call(&raw, request.as_ptr(), out, size) })
    }

    pub fn weapon_write(&self, files: WeaponFiles<'_>, request: &str) -> Result<(Vec<u8>, String)> {
        let call: FnWrite = self.symbol("radicle_nif_weapon_write")?;
        let request = CString::new(request)?;
        let raw = files.raw();
        self.out_pair(|out, size, report, report_size| unsafe {
            call(&raw, request.as_ptr(), out, size, report, report_size)
        })
    }

    pub fn weapon_sheet(&self, files: WeaponFiles<'_>, request: &str) -> Result<(Vec<u8>, String)> {
        let call: FnWrite = self.symbol("radicle_nif_weapon_sheet")?;
        let request = CString::new(request)?;
        let raw = files.raw();
        self.out_pair(|out, size, report, report_size| unsafe {
            call(&raw, request.as_ptr(), out, size, report, report_size)
        })
    }
}
