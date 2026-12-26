use std::ffi::{c_char, CStr, CString};

use crate::cells_raw::RadicleFormKey;
use crate::destructible_raw::{DestructibleFns, RadicleDestructibleGroup};
use crate::error::{RadicleError, Result};
use crate::raw::RadiclePlugin;
use crate::{EnvHandle, PluginHandle};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DestructibleMember {
    pub signature: String,
    pub data: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DestructibleResistance {
    pub damage_type: String,
    pub value: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DestructibleGroup {
    pub health: i32,
    pub stage_count: u8,
    pub flags: u8,
    pub resistances: Vec<DestructibleResistance>,
    pub stages: Vec<Vec<DestructibleMember>>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DestructibleRead {
    pub status: &'static str,
    pub group: Option<DestructibleGroup>,
}

pub fn header_status_name(code: i32) -> &'static str {
    match code {
        0 => "Updated",
        1 => "Present",
        2 => "Missing",
        3 => "UnknownOrder",
        4 => "TooManyStages",
        _ => "Unknown",
    }
}

pub fn stage_status_name(code: i32) -> &'static str {
    match code {
        0 => "Updated",
        1 => "HeaderMissing",
        2 => "IndexOutOfRange",
        3 => "TooManyStages",
        4 => "Interleaved",
        5 => "Malformed",
        6 => "Present",
        _ => "Unknown",
    }
}

pub fn member_status_name(code: i32) -> &'static str {
    match code {
        0 => "Updated",
        1 => "HeaderMissing",
        2 => "StageIndexOutOfRange",
        3 => "NotOptional",
        4 => "NoDefault",
        5 => "Present",
        6 => "Absent",
        7 => "ModelRequired",
        8 => "Interleaved",
        9 => "Malformed",
        _ => "Unknown",
    }
}

pub fn edit_status_name(code: i32) -> &'static str {
    match code {
        0 => "Updated",
        1 => "HeaderMissing",
        2 => "IndexOutOfRange",
        3 => "ValueOutOfRange",
        4 => "InvalidLink",
        5 => "Interleaved",
        6 => "Malformed",
        _ => "Unknown",
    }
}

fn text(ptr: *const c_char) -> String {
    if ptr.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned()
    }
}

impl PluginHandle {
    fn destructible_fns(&self) -> Result<DestructibleFns> {
        self.lib
            .inner
            .destructible
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_destructible",
            })
    }

    pub fn destructible_group_read(&self, owner_plugin: &str, local_id: u32) -> Result<DestructibleRead> {
        let fns = self.destructible_fns()?;
        let owner = CString::new(owner_plugin)?;
        let key = RadicleFormKey {
            plugin: owner.as_ptr(),
            local_id,
        };
        let mut group = RadicleDestructibleGroup::default();
        let mut status = 0i32;
        let rc = unsafe { (fns.group_read)(self.raw, key, &mut group, &mut status) };
        self.lib.check_status(rc)?;
        let name = stage_status_name(status);
        if status != 6 {
            return Ok(DestructibleRead { status: name, group: None });
        }
        let resistances = unsafe { slice(group.resistances, group.resistance_count) }
            .iter()
            .map(|r| DestructibleResistance {
                damage_type: format!("{:06X}:{}", r.damage_type.local_id, text(r.damage_type.plugin)),
                value: r.value,
            })
            .collect();
        let stages = unsafe { slice(group.stages, group.stage_count) }
            .iter()
            .map(|stage| {
                unsafe { slice(stage.members, stage.member_count) }
                    .iter()
                    .map(|m| DestructibleMember {
                        signature: text(m.signature.as_ptr()),
                        data: unsafe { slice(m.data, m.size) }.to_vec(),
                    })
                    .collect()
            })
            .collect();
        let out = DestructibleGroup {
            health: group.header.health,
            stage_count: group.header.stage_count,
            flags: group.header.flags,
            resistances,
            stages,
        };
        unsafe { (fns.group_free)(&mut group) };
        Ok(DestructibleRead {
            status: name,
            group: Some(out),
        })
    }

    pub fn destructible_stage_value(
        &self,
        owner_plugin: &str,
        local_id: u32,
        stage_index: usize,
        field: i32,
    ) -> Result<Option<String>> {
        let fns = self.destructible_fns()?;
        let owner = CString::new(owner_plugin)?;
        let key = RadicleFormKey {
            plugin: owner.as_ptr(),
            local_id,
        };
        let mut out = std::ptr::null_mut();
        let rc = unsafe { (fns.stage_value_text)(self.raw, key, stage_index, field, &mut out) };
        if crate::RadicleStatus::from_raw(rc) == crate::RadicleStatus::NotFound {
            return Ok(None);
        }
        self.lib.check_status(rc)?;
        let value = text(out);
        unsafe { (fns.free_text)(out) };
        Ok(Some(value))
    }

    fn destructible_record_op(
        &mut self,
        pick: impl FnOnce(&DestructibleFns) -> crate::destructible_raw::FnDestructibleRecordOp,
        owner_plugin: &str,
        local_id: u32,
    ) -> Result<&'static str> {
        let fns = self.destructible_fns()?;
        let owner = CString::new(owner_plugin)?;
        let key = RadicleFormKey {
            plugin: owner.as_ptr(),
            local_id,
        };
        let mut status = 0i32;
        let rc = unsafe { pick(&fns)(self.raw, key, &mut status) };
        self.lib.check_status(rc)?;
        Ok(header_status_name(status))
    }

    pub fn insert_destructible_header(&mut self, owner_plugin: &str, local_id: u32) -> Result<&'static str> {
        self.destructible_record_op(|f| f.insert_header, owner_plugin, local_id)
    }

    pub fn remove_destructible_header(&mut self, owner_plugin: &str, local_id: u32) -> Result<&'static str> {
        self.destructible_record_op(|f| f.remove_header, owner_plugin, local_id)
    }

    fn destructible_stage_op(
        &mut self,
        pick: impl FnOnce(&DestructibleFns) -> crate::destructible_raw::FnDestructibleStageOp,
        owner_plugin: &str,
        local_id: u32,
        index: usize,
    ) -> Result<&'static str> {
        let fns = self.destructible_fns()?;
        let owner = CString::new(owner_plugin)?;
        let key = RadicleFormKey {
            plugin: owner.as_ptr(),
            local_id,
        };
        let mut status = 0i32;
        let rc = unsafe { pick(&fns)(self.raw, key, index, &mut status) };
        self.lib.check_status(rc)?;
        Ok(stage_status_name(status))
    }

    pub fn insert_destructible_stage(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        index: usize,
    ) -> Result<&'static str> {
        self.destructible_stage_op(|f| f.insert_stage, owner_plugin, local_id, index)
    }

    pub fn remove_destructible_stage(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        index: usize,
    ) -> Result<&'static str> {
        self.destructible_stage_op(|f| f.remove_stage, owner_plugin, local_id, index)
    }

    fn destructible_member_op(
        &mut self,
        pick: impl FnOnce(&DestructibleFns) -> crate::destructible_raw::FnDestructibleMemberOp,
        owner_plugin: &str,
        local_id: u32,
        stage_index: usize,
        member: &str,
    ) -> Result<&'static str> {
        let fns = self.destructible_fns()?;
        let owner = CString::new(owner_plugin)?;
        let member = CString::new(member)?;
        let key = RadicleFormKey {
            plugin: owner.as_ptr(),
            local_id,
        };
        let mut status = 0i32;
        let rc = unsafe { pick(&fns)(self.raw, key, stage_index, member.as_ptr(), &mut status) };
        self.lib.check_status(rc)?;
        Ok(member_status_name(status))
    }

    pub fn insert_destructible_stage_member(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        stage_index: usize,
        member: &str,
    ) -> Result<&'static str> {
        self.destructible_member_op(|f| f.insert_member, owner_plugin, local_id, stage_index, member)
    }

    pub fn remove_destructible_stage_member(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        stage_index: usize,
        member: &str,
    ) -> Result<&'static str> {
        self.destructible_member_op(|f| f.remove_member, owner_plugin, local_id, stage_index, member)
    }

    fn destructible_edit(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        call: impl FnOnce(&DestructibleFns, *mut RadiclePlugin, RadicleFormKey, &mut i32) -> i32,
    ) -> Result<&'static str> {
        let fns = self.destructible_fns()?;
        let owner = CString::new(owner_plugin)?;
        let key = RadicleFormKey {
            plugin: owner.as_ptr(),
            local_id,
        };
        let mut status = 0i32;
        let rc = call(&fns, self.raw, key, &mut status);
        self.lib.check_status(rc)?;
        Ok(edit_status_name(status))
    }

    pub fn set_destructible_header(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        health: i64,
        flags: i64,
    ) -> Result<&'static str> {
        self.destructible_edit(owner_plugin, local_id, |f, plugin, key, status| unsafe {
            (f.set_header)(plugin, key, health, flags, status)
        })
    }

    pub fn set_destructible_stage_value(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        index: usize,
        field: i32,
        value: i64,
    ) -> Result<&'static str> {
        self.destructible_edit(owner_plugin, local_id, |f, plugin, key, status| unsafe {
            (f.set_stage_value)(plugin, key, index, field, value, status)
        })
    }

    pub fn set_destructible_resistance_value(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        index: usize,
        value: i64,
    ) -> Result<&'static str> {
        self.destructible_edit(owner_plugin, local_id, |f, plugin, key, status| unsafe {
            (f.set_resistance_value)(plugin, key, index, value, status)
        })
    }

    pub fn set_destructible_resistance_damage_type(
        &mut self,
        env: Option<&EnvHandle>,
        owner_plugin: &str,
        local_id: u32,
        index: usize,
        damage_type: &str,
    ) -> Result<&'static str> {
        let damage_type = CString::new(damage_type)?;
        let env = env.map_or(std::ptr::null(), |e| e.raw.cast_const());
        self.destructible_edit(owner_plugin, local_id, |f, plugin, key, status| unsafe {
            (f.set_damage_type)(plugin, env, key, index, damage_type.as_ptr(), status)
        })
    }
}

unsafe fn slice<'a, T>(data: *const T, len: usize) -> &'a [T] {
    if data.is_null() || len == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(data, len)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn status_names_cover_every_header_enum_value() {
        assert_eq!(header_status_name(0), "Updated");
        assert_eq!(header_status_name(4), "TooManyStages");
        assert_eq!(stage_status_name(6), "Present");
        assert_eq!(member_status_name(9), "Malformed");
        assert_eq!(member_status_name(10), "Unknown");
        assert_eq!(edit_status_name(6), "Malformed");
        assert_eq!(edit_status_name(7), "Unknown");
    }
}
