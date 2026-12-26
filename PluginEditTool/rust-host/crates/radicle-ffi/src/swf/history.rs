use std::ffi::{c_char, CString};
use std::ptr;

use super::types::{SwfEditText, SwfPlacementMatrix, SwfPlanResult, SwfRect};
use super::{plan_result, text_ptr};
use crate::error::Result;
use crate::swf_raw::{
    RadicleSwfEditTextFields, RadicleSwfEditTextInfo, RadicleSwfHistory,
    RadicleSwfPlacementMatrixFields, RadicleSwfPlanResult, RadicleSwfRect, RadicleSwfTraceResult,
    SwfFns,
};
use crate::RadicleLibrary;

pub struct SwfHistory {
    pub(super) lib: RadicleLibrary,
    pub(super) raw: *mut RadicleSwfHistory,
}

unsafe impl Send for SwfHistory {}

impl Drop for SwfHistory {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Ok(fns) = self.lib.swf_fns() {
                unsafe { (fns.history_destroy)(self.raw) };
            }
            self.raw = ptr::null_mut();
        }
    }
}

impl SwfHistory {
    fn fns(&self) -> Result<&SwfFns> {
        self.lib.swf_fns()
    }

    fn check(&self, status: i32) -> Result<()> {
        self.lib.check_status(status)
    }

    fn plan(&self, status: i32, result: RadicleSwfPlanResult) -> Result<SwfPlanResult> {
        self.check(status)?;
        Ok(plan_result(result))
    }

    pub fn undo(&mut self) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe { (fns.history_undo)(self.raw, &mut result) };
        self.plan(status, result)
    }

    pub fn redo(&mut self) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe { (fns.history_redo)(self.raw, &mut result) };
        self.plan(status, result)
    }

    pub fn import_trace(
        &mut self,
        png: &[u8],
        max_colours: u32,
        tolerance: f64,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfTraceResult::default();
        let status = unsafe {
            (fns.history_import_trace)(
                self.raw,
                png.as_ptr(),
                png.len(),
                max_colours,
                tolerance,
                &mut result,
            )
        };
        self.check(status)?;
        Ok(SwfPlanResult {
            changed: result.changed != 0,
            revision: result.revision,
        })
    }

    pub fn revision(&self) -> Result<u64> {
        Ok(unsafe { (self.fns()?.history_revision)(self.raw) })
    }

    pub fn undo_count(&self) -> Result<usize> {
        let mut count = 0usize;
        self.check(unsafe { (self.fns()?.history_undo_count)(self.raw, &mut count) })?;
        Ok(count)
    }

    pub fn redo_count(&self) -> Result<usize> {
        let mut count = 0usize;
        self.check(unsafe { (self.fns()?.history_redo_count)(self.raw, &mut count) })?;
        Ok(count)
    }

    pub fn write_bytes(&self) -> Result<Vec<u8>> {
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (self.fns()?.history_write_bytes)(self.raw, &mut out, &mut size) };
        self.lib.take_out_bytes(status, out, size)
    }

    pub fn frame_label_rows(&self, timeline: u16) -> Result<Vec<String>> {
        let mut rows: *mut *mut c_char = ptr::null_mut();
        let mut count = 0usize;
        let status =
            unsafe { (self.fns()?.frame_label_rows)(self.raw, timeline, &mut rows, &mut count) };
        if let Err(err) = self.check(status) {
            unsafe { self.lib.take_string_array(rows, count) };
            return Err(err);
        }
        Ok(unsafe { self.lib.take_string_array(rows, count) })
    }

    pub fn add_label(&mut self, timeline: u16, frame: u32, name: &str) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let c_name = CString::new(name)?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe {
            (fns.frame_label_add)(self.raw, timeline, frame, c_name.as_ptr(), &mut result)
        };
        self.plan(status, result)
    }

    pub fn rename_label(
        &mut self,
        timeline: u16,
        label_index: usize,
        name: &str,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let c_name = CString::new(name)?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe {
            (fns.frame_label_rename)(
                self.raw,
                timeline,
                label_index,
                c_name.as_ptr(),
                &mut result,
            )
        };
        self.plan(status, result)
    }

    pub fn remove_label(&mut self, timeline: u16, label_index: usize) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status =
            unsafe { (fns.frame_label_remove)(self.raw, timeline, label_index, &mut result) };
        self.plan(status, result)
    }

    pub fn edit_text_read(&self, tag_index: usize) -> Result<SwfEditText> {
        let fns = self.fns()?;
        let mut info = RadicleSwfEditTextInfo::default();
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status =
            unsafe { (fns.edit_text_read)(self.raw, tag_index, &mut info, &mut out, &mut size) };
        let text = self.lib.take_out_text(status, out, size)?;
        Ok(SwfEditText {
            character_id: info.character_id,
            text,
            color: (info.has_color != 0).then_some(info.color),
            bounds: SwfRect {
                x_min: info.bounds.x_min,
                x_max: info.bounds.x_max,
                y_min: info.bounds.y_min,
                y_max: info.bounds.y_max,
            },
        })
    }

    pub fn edit_text_apply(
        &mut self,
        tag_index: usize,
        text: &str,
        color: Option<u32>,
        bounds: SwfRect,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let fields = RadicleSwfEditTextFields {
            has_text: 1,
            text: text_ptr(text),
            text_size: text.len(),
            has_color: u8::from(color.is_some()),
            color: color.unwrap_or(0),
            has_bounds: 1,
            bounds: RadicleSwfRect {
                x_min: bounds.x_min,
                x_max: bounds.x_max,
                y_min: bounds.y_min,
                y_max: bounds.y_max,
            },
        };
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe { (fns.edit_text_apply)(self.raw, tag_index, &fields, &mut result) };
        self.plan(status, result)
    }

    pub fn placements_json(&self) -> Result<String> {
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (self.fns()?.placements_json)(self.raw, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn placement_list_json(&self, timeline: u16) -> Result<String> {
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status =
            unsafe { (self.fns()?.placement_list_json)(self.raw, timeline, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn action_tags_json(&self) -> Result<String> {
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (self.fns()?.action_tags_json)(self.raw, &mut out, &mut size) };
        self.lib.take_out_text(status, out, size)
    }

    pub fn placement_matrix(&self, tag_index: usize) -> Result<SwfPlacementMatrix> {
        let mut raw = RadicleSwfPlacementMatrixFields::default();
        self.check(unsafe { (self.fns()?.placement_matrix_at)(self.raw, tag_index, &mut raw) })?;
        Ok(SwfPlacementMatrix {
            scale: (raw.has_scale != 0).then_some((raw.scale_x, raw.scale_y)),
            rotate: (raw.has_rotate != 0).then_some((raw.rotate0, raw.rotate1)),
            translate_x: raw.translate_x,
            translate_y: raw.translate_y,
        })
    }

    pub fn set_placement_depth(&mut self, tag_index: usize, depth: u16) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe { (fns.set_placement_depth)(self.raw, tag_index, depth, &mut result) };
        self.plan(status, result)
    }

    pub fn set_placement_transform(
        &mut self,
        tag_index: usize,
        fields: [i32; 6],
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let [x, y, scale_x, scale_y, rotate0, rotate1] = fields;
        let status = unsafe {
            (fns.set_placement_transform)(
                self.raw,
                tag_index,
                x,
                y,
                scale_x,
                scale_y,
                rotate0,
                rotate1,
                &mut result,
            )
        };
        self.plan(status, result)
    }

    pub fn insert_placement_keyframe(
        &mut self,
        tag_index: usize,
        frame: u32,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status =
            unsafe { (fns.insert_placement_keyframe)(self.raw, tag_index, frame, &mut result) };
        self.plan(status, result)
    }

    pub fn abc_text_edit(
        &mut self,
        abc: usize,
        body: u32,
        offset: usize,
        text: &str,
        insert: bool,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe {
            (fns.history_abc_text_edit)(
                self.raw,
                abc,
                body,
                offset,
                text_ptr(text),
                text.len(),
                u8::from(insert),
                &mut result,
            )
        };
        self.plan(status, result)
    }

    pub fn abc_apply_text(&mut self, abc: usize, text: &str) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe {
            (fns.history_abc_apply_text)(self.raw, abc, text_ptr(text), text.len(), &mut result)
        };
        self.plan(status, result)
    }

    pub fn abc_compile_as3(
        &mut self,
        abc: usize,
        method: u32,
        source: &str,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe {
            (fns.history_abc_compile_as3)(
                self.raw,
                abc,
                method,
                text_ptr(source),
                source.len(),
                &mut result,
            )
        };
        self.plan(status, result)
    }

    pub fn abc_edit_as3_class(
        &mut self,
        abc: usize,
        operation: u32,
        class_index: u32,
        source: &str,
    ) -> Result<SwfPlanResult> {
        let fns = self.fns()?;
        let mut result = RadicleSwfPlanResult::default();
        let status = unsafe {
            (fns.history_abc_edit_as3_class)(
                self.raw,
                abc,
                operation,
                class_index,
                text_ptr(source),
                source.len(),
                &mut result,
            )
        };
        self.plan(status, result)
    }
}
