use std::ffi::c_void;
use std::sync::{Mutex, PoisonError};

use vst3::Steinberg::Vst::*;
use vst3::Steinberg::*;
use vst3::{Class, ComWrapper};

const HOST_NAME: &str = "FO4IDE";

pub(super) struct HostApp;

impl Class for HostApp {
    type Interfaces = (IHostApplication,);
}

impl IHostApplicationTrait for HostApp {
    unsafe fn getName(&self, name: *mut String128) -> tresult {
        if name.is_null() {
            return kInvalidArgument;
        }
        let mut text: String128 = [0; 128];
        for (slot, unit) in text.iter_mut().zip(HOST_NAME.encode_utf16()) {
            *slot = unit;
        }
        name.write(text);
        kResultOk
    }

    unsafe fn createInstance(&self, _cid: *mut TUID, _iid: *mut TUID, obj: *mut *mut c_void) -> tresult {
        if !obj.is_null() {
            obj.write(std::ptr::null_mut());
        }
        kNotImplemented
    }
}

pub(super) struct Handler;

impl Class for Handler {
    type Interfaces = (IComponentHandler,);
}

impl IComponentHandlerTrait for Handler {
    unsafe fn beginEdit(&self, _id: ParamID) -> tresult {
        kResultOk
    }

    unsafe fn performEdit(&self, _id: ParamID, _value: ParamValue) -> tresult {
        kResultOk
    }

    unsafe fn endEdit(&self, _id: ParamID) -> tresult {
        kResultOk
    }

    unsafe fn restartComponent(&self, _flags: int32) -> tresult {
        kResultOk
    }
}

#[derive(Default)]
pub(super) struct MemoryStream(Mutex<(Vec<u8>, usize)>);

const MAX_STATE_BYTES: usize = 64 * 1024 * 1024;

impl MemoryStream {
    pub(super) fn rewind(&self) {
        self.0.lock().unwrap_or_else(PoisonError::into_inner).1 = 0;
    }
}

impl Class for MemoryStream {
    type Interfaces = (IBStream,);
}

impl IBStreamTrait for MemoryStream {
    unsafe fn read(&self, buffer: *mut c_void, num_bytes: int32, num_read: *mut int32) -> tresult {
        if buffer.is_null() || num_bytes < 0 {
            return kInvalidArgument;
        }
        let mut state = self.0.lock().unwrap_or_else(PoisonError::into_inner);
        let at = state.1.min(state.0.len());
        let count = (state.0.len() - at).min(num_bytes as usize);
        std::ptr::copy_nonoverlapping(state.0.as_ptr().add(at), buffer.cast::<u8>(), count);
        state.1 = at + count;
        if !num_read.is_null() {
            num_read.write(count as int32);
        }
        kResultOk
    }

    unsafe fn write(&self, buffer: *mut c_void, num_bytes: int32, num_written: *mut int32) -> tresult {
        if buffer.is_null() || num_bytes < 0 {
            return kInvalidArgument;
        }
        let mut state = self.0.lock().unwrap_or_else(PoisonError::into_inner);
        let (at, count) = (state.1, num_bytes as usize);
        let Some(end) = at.checked_add(count).filter(|end| *end <= MAX_STATE_BYTES) else {
            return kResultFalse;
        };
        if state.0.len() < end {
            state.0.resize(end, 0);
        }
        std::ptr::copy_nonoverlapping(buffer.cast::<u8>(), state.0.as_mut_ptr().add(at), count);
        state.1 = end;
        if !num_written.is_null() {
            num_written.write(num_bytes);
        }
        kResultOk
    }

    unsafe fn seek(&self, pos: int64, mode: int32, result: *mut int64) -> tresult {
        let mut state = self.0.lock().unwrap_or_else(PoisonError::into_inner);
        let base = match mode {
            0 => 0,
            1 => state.1 as i64,
            2 => state.0.len() as i64,
            _ => return kInvalidArgument,
        };
        let Some(target) = base.checked_add(pos).filter(|t| (0..=MAX_STATE_BYTES as i64).contains(t)) else {
            return kInvalidArgument;
        };
        state.1 = target as usize;
        if !result.is_null() {
            result.write(target);
        }
        kResultOk
    }

    unsafe fn tell(&self, pos: *mut int64) -> tresult {
        if pos.is_null() {
            return kInvalidArgument;
        }
        pos.write(self.0.lock().unwrap_or_else(PoisonError::into_inner).1 as int64);
        kResultOk
    }
}

pub(super) struct ParamQueue {
    id: ParamID,
    value: ParamValue,
}

impl Class for ParamQueue {
    type Interfaces = (IParamValueQueue,);
}

impl IParamValueQueueTrait for ParamQueue {
    unsafe fn getParameterId(&self) -> ParamID {
        self.id
    }

    unsafe fn getPointCount(&self) -> int32 {
        1
    }

    unsafe fn getPoint(&self, index: int32, offset: *mut int32, value: *mut ParamValue) -> tresult {
        if index != 0 || offset.is_null() || value.is_null() {
            return kInvalidArgument;
        }
        offset.write(0);
        value.write(self.value);
        kResultOk
    }

    unsafe fn addPoint(&self, _offset: int32, _value: ParamValue, _index: *mut int32) -> tresult {
        kResultFalse
    }
}

pub(super) struct ParamChanges(Vec<ComWrapper<ParamQueue>>);

impl ParamChanges {
    pub(super) fn new(values: &[(ParamID, ParamValue)]) -> Self {
        Self(values.iter().map(|&(id, value)| ComWrapper::new(ParamQueue { id, value })).collect())
    }
}

impl Class for ParamChanges {
    type Interfaces = (IParameterChanges,);
}

impl IParameterChangesTrait for ParamChanges {
    unsafe fn getParameterCount(&self) -> int32 {
        self.0.len() as int32
    }

    unsafe fn getParameterData(&self, index: int32) -> *mut IParamValueQueue {
        usize::try_from(index)
            .ok()
            .and_then(|i| self.0.get(i))
            .and_then(|queue| queue.as_com_ref::<IParamValueQueue>())
            .map_or(std::ptr::null_mut(), |queue| queue.as_ptr())
    }

    unsafe fn addParameterData(&self, _id: *const ParamID, _index: *mut int32) -> *mut IParamValueQueue {
        std::ptr::null_mut()
    }
}
