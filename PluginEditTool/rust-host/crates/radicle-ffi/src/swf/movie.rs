use std::ffi::{c_char, CString};
use std::ptr;

use super::history::SwfHistory;
use super::types::{
    As3Decompile, As3Issue, As3Language, As3Scope, SwfAbcBlock, SwfAbcMethod, SwfCharacter,
    SwfInfo, SwfInstance, SwfTimeline,
};
use super::{cstr, optional_index};
use crate::error::Result;
use crate::swf_raw::{
    RadicleSwf, RadicleSwfAbcInfo, RadicleSwfAs3, RadicleSwfAs3Info, RadicleSwfAs3Issue,
    RadicleSwfCharacter, RadicleSwfClass, RadicleSwfFrames, RadicleSwfFramesInstance,
    RadicleSwfHistory, RadicleSwfInfo, RadicleSwfMethod, RadicleSwfMethodPool, SwfFns,
};
use crate::RadicleLibrary;

pub struct SwfMovie {
    pub(super) lib: RadicleLibrary,
    pub(super) raw: *mut RadicleSwf,
}

unsafe impl Send for SwfMovie {}

impl Drop for SwfMovie {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Ok(fns) = self.lib.swf_fns() {
                unsafe { (fns.destroy)(self.raw) };
            }
            self.raw = ptr::null_mut();
        }
    }
}

struct FramesGuard<'a> {
    fns: &'a SwfFns,
    raw: *mut RadicleSwfFrames,
}

impl Drop for FramesGuard<'_> {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.fns.frames_destroy)(self.raw) };
        }
    }
}

struct As3Guard<'a> {
    fns: &'a SwfFns,
    raw: *mut RadicleSwfAs3,
}

impl Drop for As3Guard<'_> {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.fns.as3_destroy)(self.raw) };
        }
    }
}

impl SwfMovie {
    fn fns(&self) -> Result<&SwfFns> {
        self.lib.swf_fns()
    }

    fn check(&self, status: i32) -> Result<()> {
        self.lib.check_status(status)
    }

    pub fn info(&self) -> Result<SwfInfo> {
        let fns = self.fns()?;
        let mut raw = RadicleSwfInfo::default();
        self.check(unsafe { (fns.get_info)(self.raw, &mut raw) })?;
        Ok(SwfInfo {
            format: raw.format,
            compression: raw.compression,
            version: raw.version,
            action_script3: raw.action_script3 != 0,
            frame_count: raw.frame_count,
            file_length: raw.file_length,
            frame_rate: raw.frame_rate,
            tag_count: raw.tag_count,
            symbol_count: raw.symbol_count,
            export_count: raw.export_count,
            frame_label_count: raw.frame_label_count,
            abc_count: raw.abc_count,
        })
    }

    pub fn create_history(&self) -> Result<SwfHistory> {
        let fns = self.fns()?;
        let mut raw: *mut RadicleSwfHistory = ptr::null_mut();
        let status = unsafe { (fns.history_create)(self.raw, &mut raw) };
        if let Err(err) = self.check(status) {
            if !raw.is_null() {
                unsafe { (fns.history_destroy)(raw) };
            }
            return Err(err);
        }
        Ok(SwfHistory {
            lib: self.lib.clone(),
            raw,
        })
    }

    pub fn characters(&self) -> Result<Vec<SwfCharacter>> {
        let fns = self.fns()?;
        let mut count = 0usize;
        self.check(unsafe { (fns.character_count)(self.raw, &mut count) })?;
        let mut out = Vec::with_capacity(count);
        for index in 0..count {
            let mut raw = RadicleSwfCharacter::default();
            self.check(unsafe { (fns.character_at)(self.raw, index, &mut raw) })?;
            out.push(SwfCharacter {
                id: raw.character_id,
                kind: raw.kind,
                tag_index: raw.tag_index,
                name: cstr(raw.name),
                imported_name: cstr(raw.imported_name),
            });
        }
        Ok(out)
    }

    fn open_frames(&self) -> Result<FramesGuard<'_>> {
        let fns = self.fns()?;
        let mut raw: *mut RadicleSwfFrames = ptr::null_mut();
        let status = unsafe { (fns.frames_open)(self.raw, &mut raw) };
        let guard = FramesGuard { fns, raw };
        self.check(status)?;
        Ok(guard)
    }

    pub fn timeline(&self, index: usize) -> Result<SwfTimeline> {
        let frames = self.open_frames()?;
        let mut character_id = 0u16;
        let mut frame_count = 0usize;
        self.check(unsafe {
            (frames.fns.frames_timeline_at)(frames.raw, index, &mut character_id, &mut frame_count)
        })?;
        Ok(SwfTimeline {
            count: unsafe { (frames.fns.frames_timeline_count)(frames.raw) },
            character_id,
            frame_count,
        })
    }

    pub fn frame_instances(&self, timeline: usize, frame: usize) -> Result<Vec<SwfInstance>> {
        let frames = self.open_frames()?;
        let fns = frames.fns;
        let mut count = 0usize;
        self.check(unsafe {
            (fns.frames_instance_count)(frames.raw, timeline, frame, &mut count)
        })?;
        let mut out = Vec::with_capacity(count);
        for index in 0..count {
            let mut raw = RadicleSwfFramesInstance::default();
            self.check(unsafe {
                (fns.frames_instance_at)(frames.raw, timeline, frame, index, &mut raw)
            })?;
            out.push(SwfInstance {
                instance_id: raw.instance_id,
                depth: raw.depth,
                character_id: raw.character_id,
                clip_depth: raw.clip_depth,
                has_bounds: raw.has_bounds != 0,
                name: cstr(raw.name),
                x: raw.transform.translate_x,
                y: raw.transform.translate_y,
                scale_x: raw.transform.scale_x,
                scale_y: raw.transform.scale_y,
                rotation: raw.transform.rotate_skew0,
                bounds: [
                    raw.bounds.x,
                    raw.bounds.y,
                    raw.bounds.width,
                    raw.bounds.height,
                ],
            });
        }
        Ok(out)
    }

    pub fn abc_blocks(&self) -> Result<Vec<SwfAbcBlock>> {
        let fns = self.fns()?;
        let blocks = unsafe { (fns.abc_count)(self.raw) };
        let mut out = Vec::with_capacity(blocks);
        for abc in 0..blocks {
            let mut info = RadicleSwfAbcInfo::default();
            self.check(unsafe { (fns.abc_info_at)(self.raw, abc, &mut info) })?;
            let mut classes = Vec::new();
            for index in 0..unsafe { (fns.abc_class_count)(self.raw, abc) } {
                let mut raw = RadicleSwfClass::default();
                self.check(unsafe { (fns.abc_class_at)(self.raw, abc, index, &mut raw) })?;
                classes.push(cstr(raw.name));
            }
            let mut scripts = Vec::new();
            for index in 0..unsafe { (fns.abc_script_count)(self.raw, abc) } {
                let mut raw = RadicleSwfMethod::default();
                self.check(unsafe { (fns.abc_script_at)(self.raw, abc, index, &mut raw) })?;
                scripts.push(cstr(raw.name));
            }
            let mut methods = Vec::new();
            for index in 0..unsafe { (fns.abc_method_count)(self.raw, abc) } {
                let mut raw = RadicleSwfMethodPool::default();
                self.check(unsafe { (fns.abc_method_at)(self.raw, abc, index, &mut raw) })?;
                methods.push(SwfAbcMethod {
                    index,
                    name: cstr(raw.name),
                    return_type: cstr(raw.return_type),
                    has_body: raw.has_body != 0,
                });
            }
            out.push(SwfAbcBlock {
                index: abc,
                name: cstr(info.name),
                classes,
                scripts,
                methods,
            });
        }
        Ok(out)
    }

    pub fn abc_method_disassemble(&self, abc: usize, method: usize) -> Result<String> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status =
            unsafe { (fns.abc_method_disassemble)(self.raw, abc, method, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn abc_text(&self, abc: usize) -> Result<String> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.abc_text)(self.raw, abc, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn abc_decompile(
        &self,
        abc: usize,
        language: As3Language,
        scope: As3Scope,
        index: u32,
    ) -> Result<As3Decompile> {
        let fns = self.fns()?;
        let mut raw: *mut RadicleSwfAs3 = ptr::null_mut();
        let status = unsafe {
            (fns.abc_decompile_ex)(
                self.raw,
                abc,
                language as i32,
                scope as i32,
                index,
                &mut raw,
            )
        };
        let guard = As3Guard { fns, raw };
        self.check(status)?;
        let mut info = RadicleSwfAs3Info::default();
        self.check(unsafe { (fns.as3_get_info)(guard.raw, &mut info) })?;
        let mut text: *const c_char = ptr::null();
        let mut size = 0usize;
        self.check(unsafe { (fns.as3_text)(guard.raw, &mut text, &mut size) })?;
        let text = if text.is_null() || size == 0 {
            String::new()
        } else {
            String::from_utf8_lossy(unsafe { std::slice::from_raw_parts(text.cast::<u8>(), size) })
                .into_owned()
        };
        let mut issues = Vec::with_capacity(info.refused_count);
        for issue_index in 0..info.refused_count {
            let mut issue = RadicleSwfAs3Issue::default();
            self.check(unsafe { (fns.as3_issue_at)(guard.raw, issue_index, &mut issue) })?;
            issues.push(As3Issue {
                status_name: cstr(issue.status_name),
                message: cstr(issue.message),
                method: optional_index(issue.method),
                body: optional_index(issue.body),
                offset: optional_index(issue.offset),
            });
        }
        Ok(As3Decompile {
            text,
            class_count: info.class_count,
            function_count: info.function_count,
            issues,
        })
    }

    pub fn inspect_text(&self, label: &str) -> Result<String> {
        let fns = self.fns()?;
        let c_label = CString::new(label)?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.inspect_text)(self.raw, c_label.as_ptr(), &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn avm1_disassemble(&self, tag_index: usize) -> Result<String> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.avm1_disassemble)(self.raw, tag_index, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn shape_svg(&self, character_id: u16) -> Result<String> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.shape_svg)(self.raw, character_id, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn morph_shape_svg(&self, character_id: u16, ratio: u16) -> Result<String> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status =
            unsafe { (fns.morph_shape_svg)(self.raw, character_id, ratio, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn frame_svg(&self, frame: u32) -> Result<String> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.frame_svg)(self.raw, frame, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn bitmap_png(&self, tag_index: usize) -> Result<Vec<u8>> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.bitmap_png)(self.raw, tag_index, &mut out, &mut size) };
        self.lib.take_out_bytes(status, out, size)
    }

    pub fn bitmap_jpeg(&self, tag_index: usize) -> Result<Vec<u8>> {
        let fns = self.fns()?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.bitmap_jpeg)(self.raw, tag_index, &mut out, &mut size) };
        self.lib.take_out_bytes(status, out, size)
    }
}
