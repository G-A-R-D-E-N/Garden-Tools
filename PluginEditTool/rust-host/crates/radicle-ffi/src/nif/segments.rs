use super::NifDoc;
use crate::error::{RadicleError, Result};
use crate::ffi_util::{not_found_as_default, within_item_limit};
use crate::nif_raw::*;

#[derive(Debug, Clone)]
pub struct NifSegmentData {
    pub segment: RadicleNifSegment,
    pub sub_segments: Vec<RadicleNifSubSegment>,
}

#[derive(Debug, Clone)]
pub struct NifUserData {
    pub data: RadicleNifSegmentUserData,
    pub cut_offsets: Vec<f32>,
}

#[derive(Debug, Clone)]
pub struct NifSegments {
    pub table: RadicleNifSegmentTable,
    pub segments: Vec<NifSegmentData>,
    pub starts: Vec<u32>,
    pub user_data: Vec<NifUserData>,
}

impl NifDoc {
    fn segment_fns(&self) -> Result<&NifSegmentFns> {
        self.lib
            .nif_api()?
            .segments
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_nif_segments",
            })
    }

    pub fn segments(&self, block: u32) -> Result<NifSegments> {
        let fns = self.segment_fns()?;
        let free_floats = self.core().free_floats;
        let mut table = RadicleNifSegmentTable::default();
        self.st(unsafe { (fns.read_segments)(self.raw, block, &mut table) })?;
        let mut segments = Vec::new();
        for s in 0..within_item_limit(table.segment_count)? {
            let mut segment = RadicleNifSegment::default();
            self.st(unsafe { (fns.read_segment)(self.raw, block, s, &mut segment) })?;
            let mut sub_segments = Vec::new();
            for sub in 0..within_item_limit(segment.sub_segment_count)? {
                let mut item = RadicleNifSubSegment::default();
                self.st(unsafe { (fns.read_sub_segment)(self.raw, block, s, sub, &mut item) })?;
                sub_segments.push(item);
            }
            segments.push(NifSegmentData { segment, sub_segments });
        }
        let mut starts = Vec::new();
        for i in 0..within_item_limit(table.segment_start_count)? {
            let mut v = 0u32;
            self.st(unsafe { (fns.segment_start)(self.raw, block, i, &mut v) })?;
            starts.push(v);
        }
        let mut user_data = Vec::new();
        for i in 0..within_item_limit(table.user_data_count)? {
            let mut data = RadicleNifSegmentUserData::default();
            self.st(unsafe { (fns.read_segment_user_data)(self.raw, block, i, &mut data) })?;
            let cut_offsets = not_found_as_default(
                self.lib
                    .out_vec(free_floats, |p, n| unsafe { (fns.cut_offsets)(self.raw, block, i, p, n) }),
            )?;
            user_data.push(NifUserData { data, cut_offsets });
        }
        Ok(NifSegments {
            table,
            segments,
            starts,
            user_data,
        })
    }

    pub fn segment_ssf_file(&self, block: u32) -> Result<Vec<u8>> {
        let fns = self.segment_fns()?;
        self.lib
            .out_bytes(|b, n| unsafe { (fns.ssf_file)(self.raw, block, b, n) })
    }
}
