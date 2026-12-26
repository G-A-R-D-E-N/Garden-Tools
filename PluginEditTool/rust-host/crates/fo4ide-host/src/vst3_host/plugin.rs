// Invariant: everything here runs only inside the worker process, which exits without releasing or unloading.
use std::ffi::{c_char, c_void};
use std::path::Path;

use libloading::Library;
use serde_json::{json, Value};
use vst3::Steinberg::Vst::*;
use vst3::Steinberg::*;
use vst3::{ComPtr, ComWrapper, Interface};

use super::com::{Handler, HostApp, MemoryStream, ParamChanges};

const AUDIO_EFFECT_CATEGORY: &str = "Audio Module Class";
const BLOCK: usize = 512;
const MAX_PARAMS: usize = 2000;
const MAX_LISTED_STEPS: i32 = 64;
const MAX_BUSES: i32 = 64;
const MAX_CHANNELS: i32 = 64;
const MAX_LATENCY_SECONDS: usize = 10;
const MAX_TAIL_SECONDS: usize = 10;
const ENDLESS_TAIL_SECONDS: usize = 2;

type GetFactory = unsafe extern "system" fn() -> *mut IPluginFactory;

pub(super) struct Module {
    factory: ComPtr<IPluginFactory>,
    _library: Library,
}

struct ClassEntry {
    cid: TUID,
    id: String,
    name: String,
}

pub(super) struct Effect {
    component: ComPtr<IComponent>,
    controller: Option<ComPtr<IEditController>>,
    _host: ComWrapper<HostApp>,
    _handler: ComWrapper<Handler>,
}

#[derive(Default)]
pub(super) struct Loaded {
    module: Option<Module>,
    effect: Option<Effect>,
}

fn narrow(chars: &[c_char]) -> String {
    let bytes: Vec<u8> = chars.iter().map(|&c| c as u8).take_while(|&b| b != 0).collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

fn wide(chars: &[TChar]) -> String {
    let length = chars.iter().position(|&c| c == 0).unwrap_or(chars.len());
    String::from_utf16_lossy(&chars[..length])
}

fn class_id(cid: &TUID) -> String {
    cid.iter().map(|&c| format!("{:02x}", c as u8)).collect()
}

#[cfg(windows)]
unsafe fn open_library(binary: &Path) -> Result<Library, libloading::Error> {
    use libloading::os::windows::{Library as Native, LOAD_WITH_ALTERED_SEARCH_PATH};
    let library = Native::load_with_flags(binary, LOAD_WITH_ALTERED_SEARCH_PATH)?;
    if let Ok(init) = library.get::<unsafe extern "system" fn() -> bool>(b"InitDll\0") {
        init();
    }
    Ok(library.into())
}

#[cfg(unix)]
unsafe fn open_library(binary: &Path) -> Result<Library, libloading::Error> {
    use libloading::os::unix::Library as Native;
    let handle = Native::new(binary)?.into_raw();
    let library = Native::from_raw(handle);
    if let Ok(entry) = library.get::<unsafe extern "system" fn(*mut c_void) -> bool>(b"ModuleEntry\0") {
        entry(handle);
    }
    Ok(library.into())
}

impl Module {
    unsafe fn open(binary: &Path) -> Result<Self, String> {
        let library = open_library(binary).map_err(|e| format!("Could not load the plugin library: {e}"))?;
        let raw = {
            let get = library
                .get::<GetFactory>(b"GetPluginFactory\0")
                .map_err(|e| format!("Not a VST3 plugin (no GetPluginFactory): {e}"))?;
            get()
        };
        let factory = ComPtr::from_raw(raw).ok_or("The plugin returned no factory")?;
        Ok(Self { factory, _library: library })
    }

    unsafe fn effects(&self) -> Vec<ClassEntry> {
        (0..self.factory.countClasses())
            .filter_map(|index| {
                let mut info: PClassInfo = std::mem::zeroed();
                if self.factory.getClassInfo(index, &mut info) != kResultOk
                    || narrow(&info.category) != AUDIO_EFFECT_CATEGORY
                {
                    return None;
                }
                Some(ClassEntry { cid: info.cid, id: class_id(&info.cid), name: narrow(&info.name) })
            })
            .collect()
    }

    unsafe fn vendor(&self) -> String {
        let mut info: PFactoryInfo = std::mem::zeroed();
        if self.factory.getFactoryInfo(&mut info) != kResultOk {
            return String::new();
        }
        narrow(&info.vendor)
    }

    unsafe fn create<I: Interface>(&self, cid: &TUID) -> Option<ComPtr<I>> {
        let mut object: *mut c_void = std::ptr::null_mut();
        let result = self.factory.createInstance(cid.as_ptr(), I::IID.as_ptr().cast(), &mut object);
        if result != kResultOk {
            return None;
        }
        ComPtr::from_raw(object.cast::<I>())
    }

    unsafe fn instantiate(&self, cid: &TUID) -> Result<Effect, String> {
        let host = ComWrapper::new(HostApp);
        let handler = ComWrapper::new(Handler);
        let context = host.to_com_ptr::<FUnknown>().ok_or("No host context")?;
        let component: ComPtr<IComponent> = self.create(cid).ok_or("The plugin could not create the effect")?;
        if component.initialize(context.as_ptr()) != kResultOk {
            return Err("The effect refused to initialise".to_string());
        }
        let mut separate = false;
        let controller = component.cast::<IEditController>().or_else(|| {
            let mut controller_cid: TUID = [0; 16];
            if component.getControllerClassId(&mut controller_cid) != kResultOk {
                return None;
            }
            let controller: ComPtr<IEditController> = self.create(&controller_cid)?;
            separate = controller.initialize(context.as_ptr()) == kResultOk;
            separate.then_some(controller)
        });
        if let Some(controller) = controller.as_ref() {
            if let Some(handler) = handler.to_com_ptr::<IComponentHandler>() {
                controller.setComponentHandler(handler.as_ptr());
            }
            if separate {
                if let (Some(a), Some(b)) =
                    (component.cast::<IConnectionPoint>(), controller.cast::<IConnectionPoint>())
                {
                    a.connect(b.as_ptr());
                    b.connect(a.as_ptr());
                }
                let stream = ComWrapper::new(MemoryStream::default());
                if let Some(pointer) = stream.to_com_ptr::<IBStream>() {
                    if component.getState(pointer.as_ptr()) == kResultOk {
                        stream.rewind();
                        controller.setComponentState(pointer.as_ptr());
                    }
                }
            }
        }
        Ok(Effect { component, controller, _host: host, _handler: handler })
    }
}

impl Effect {
    unsafe fn bus_count(&self, direction: BusDirections) -> i32 {
        self.component.getBusCount(MediaTypes_::kAudio as MediaType, direction as BusDirection)
    }

    unsafe fn require_audio_in_and_out(&self) -> Result<(), String> {
        let inputs = self.bus_count(BusDirections_::kInput);
        let outputs = self.bus_count(BusDirections_::kOutput);
        if (1..=MAX_BUSES).contains(&inputs) && (1..=MAX_BUSES).contains(&outputs) {
            Ok(())
        } else {
            Err("This plugin is not an audio effect: it needs an audio input and an audio output".to_string())
        }
    }

    unsafe fn text_of(controller: &ComPtr<IEditController>, id: ParamID, value: f64) -> String {
        let mut text: String128 = [0; 128];
        if controller.getParamStringByValue(id, value, &mut text) != kResultOk {
            return String::new();
        }
        wide(&text)
    }

    unsafe fn parameters(&self) -> (Vec<Value>, bool) {
        let Some(controller) = self.controller.as_ref() else {
            return (Vec::new(), false);
        };
        let excluded = ParameterInfo_::ParameterFlags_::kIsReadOnly
            | ParameterInfo_::ParameterFlags_::kIsHidden
            | ParameterInfo_::ParameterFlags_::kIsBypass
            | ParameterInfo_::ParameterFlags_::kIsProgramChange;
        let mut parameters = Vec::new();
        for index in 0..controller.getParameterCount() {
            let mut info: ParameterInfo = std::mem::zeroed();
            if controller.getParameterInfo(index, &mut info) != kResultOk || info.flags & excluded != 0 {
                continue;
            }
            if parameters.len() == MAX_PARAMS {
                return (parameters, true);
            }
            let steps = info.stepCount;
            let options: Vec<String> = if (1..=MAX_LISTED_STEPS).contains(&steps) {
                (0..=steps).map(|i| Self::text_of(controller, info.id, f64::from(i) / f64::from(steps))).collect()
            } else {
                Vec::new()
            };
            parameters.push(json!({
                "id": info.id.to_string(),
                "title": wide(&info.title),
                "units": wide(&info.units),
                "default": info.defaultNormalizedValue,
                "steps": steps,
                "defaultText": Self::text_of(controller, info.id, info.defaultNormalizedValue),
                "minText": Self::text_of(controller, info.id, 0.0),
                "maxText": Self::text_of(controller, info.id, 1.0),
                "options": options,
            }));
        }
        (parameters, false)
    }

    unsafe fn bus_channels(&self, direction: BusDirections, count: i32) -> Result<Vec<usize>, String> {
        (0..count)
            .map(|index| {
                let mut info: BusInfo = std::mem::zeroed();
                let kind = MediaTypes_::kAudio as MediaType;
                let result =
                    self.component.getBusInfo(kind, direction as BusDirection, index, &mut info);
                if result != kResultOk || !(0..=MAX_CHANNELS).contains(&info.channelCount) {
                    return Err("The plugin reported an unusable audio bus".to_string());
                }
                Ok(info.channelCount as usize)
            })
            .collect()
    }

    unsafe fn arrangements(
        processor: &ComPtr<IAudioProcessor>,
        direction: BusDirections,
        count: i32,
        main: SpeakerArrangement,
    ) -> Vec<SpeakerArrangement> {
        (0..count)
            .map(|index| {
                if index == 0 {
                    return main;
                }
                let mut arrangement: SpeakerArrangement = 0;
                processor.getBusArrangement(direction as BusDirection, index, &mut arrangement);
                arrangement
            })
            .collect()
    }

    pub(super) unsafe fn process(
        &self,
        source: &[Vec<f32>],
        sample_rate: u32,
        values: &[(ParamID, ParamValue)],
    ) -> Result<Vec<Vec<f32>>, String> {
        self.require_audio_in_and_out()?;
        let channels = source.len();
        let frames = source.first().map_or(0, Vec::len);
        let processor = self.component.cast::<IAudioProcessor>().ok_or("The plugin has no audio processor")?;
        if processor.canProcessSampleSize(SymbolicSampleSizes_::kSample32 as int32) != kResultOk {
            return Err("The plugin cannot process 32-bit audio".to_string());
        }
        let inputs = self.bus_count(BusDirections_::kInput);
        let outputs = self.bus_count(BusDirections_::kOutput);
        let wanted = if channels == 1 { SpeakerArr::kMono } else { SpeakerArr::kStereo };
        let mut in_arrangements = Self::arrangements(&processor, BusDirections_::kInput, inputs, wanted);
        let mut out_arrangements = Self::arrangements(&processor, BusDirections_::kOutput, outputs, wanted);
        processor.setBusArrangements(in_arrangements.as_mut_ptr(), inputs, out_arrangements.as_mut_ptr(), outputs);
        let in_channels = self.bus_channels(BusDirections_::kInput, inputs)?;
        let out_channels = self.bus_channels(BusDirections_::kOutput, outputs)?;
        if in_channels[0] == 0 || out_channels[0] == 0 {
            return Err("The plugin's main audio bus has no channels".to_string());
        }

        let mut setup = ProcessSetup {
            processMode: ProcessModes_::kOffline as int32,
            symbolicSampleSize: SymbolicSampleSizes_::kSample32 as int32,
            maxSamplesPerBlock: BLOCK as int32,
            sampleRate: f64::from(sample_rate),
        };
        let prepared = processor.setupProcessing(&mut setup);
        if prepared != kResultOk && prepared != kNotImplemented {
            return Err(format!("The plugin does not accept {sample_rate} Hz audio"));
        }
        let kind = MediaTypes_::kAudio as MediaType;
        self.component.activateBus(kind, BusDirections_::kInput as BusDirection, 0, 1);
        self.component.activateBus(kind, BusDirections_::kOutput as BusDirection, 0, 1);
        let activated = self.component.setActive(1);
        if activated != kResultOk && activated != kNotImplemented {
            return Err("The plugin could not be activated".to_string());
        }
        processor.setProcessing(1);
        if let Some(controller) = self.controller.as_ref() {
            for &(id, value) in values {
                controller.setParamNormalized(id, value);
            }
        }

        let rate = sample_rate as usize;
        let latency = processor.getLatencySamples() as usize;
        if latency > rate * MAX_LATENCY_SECONDS {
            return Err(format!("The plugin reports more than {MAX_LATENCY_SECONDS} s of latency"));
        }
        let tail = match processor.getTailSamples() {
            u32::MAX => rate * ENDLESS_TAIL_SECONDS,
            tail => (tail as usize).min(rate * MAX_TAIL_SECONDS),
        };

        let mut in_audio: Vec<Vec<Vec<f32>>> = in_channels.iter().map(|&n| vec![vec![0.0; BLOCK]; n]).collect();
        let mut out_audio: Vec<Vec<Vec<f32>>> = out_channels.iter().map(|&n| vec![vec![0.0; BLOCK]; n]).collect();
        let mut in_pointers: Vec<Vec<*mut f32>> =
            in_audio.iter_mut().map(|bus| bus.iter_mut().map(|c| c.as_mut_ptr()).collect()).collect();
        let mut out_pointers: Vec<Vec<*mut f32>> =
            out_audio.iter_mut().map(|bus| bus.iter_mut().map(|c| c.as_mut_ptr()).collect()).collect();
        let buses = |pointers: &mut Vec<Vec<*mut f32>>| -> Vec<AudioBusBuffers> {
            pointers
                .iter_mut()
                .map(|bus| AudioBusBuffers {
                    numChannels: bus.len() as int32,
                    silenceFlags: 0,
                    __field0: AudioBusBuffers__type0 { channelBuffers32: bus.as_mut_ptr() },
                })
                .collect()
        };
        let mut in_buses = buses(&mut in_pointers);
        let mut out_buses = buses(&mut out_pointers);

        let first = ComWrapper::new(ParamChanges::new(values));
        let idle = ComWrapper::new(ParamChanges::new(&[]));
        let first = first.to_com_ptr::<IParameterChanges>().ok_or("No parameter list")?;
        let idle = idle.to_com_ptr::<IParameterChanges>().ok_or("No parameter list")?;

        let mut context: ProcessContext = std::mem::zeroed();
        context.state = (ProcessContext_::StatesAndFlags_::kPlaying
            | ProcessContext_::StatesAndFlags_::kTempoValid
            | ProcessContext_::StatesAndFlags_::kTimeSigValid) as uint32;
        context.sampleRate = f64::from(sample_rate);
        context.tempo = 120.0;
        context.timeSigNumerator = 4;
        context.timeSigDenominator = 4;

        // Constraint: a silent lead-in lets parameter smoothing settle before the clip starts.
        let warm_up = rate / 4;
        let total = frames + latency + tail;
        let mut result: Vec<Vec<f32>> = vec![Vec::with_capacity(total); channels];
        let mut done = 0usize;
        while done < warm_up + total {
            let at = done.checked_sub(warm_up);
            let length = if at.is_some() {
                BLOCK.min(warm_up + total - done)
            } else {
                BLOCK.min(warm_up - done)
            };
            for channel in in_audio.iter_mut().flatten().chain(out_audio.iter_mut().flatten()) {
                channel.fill(0.0);
            }
            if let Some(at) = at {
                for (index, channel) in in_audio[0].iter_mut().enumerate() {
                    for (i, sample) in channel.iter_mut().take(length).enumerate() {
                        let frame = at + i;
                        if frame >= frames {
                            break;
                        }
                        *sample = if in_channels[0] == 1 {
                            source.iter().map(|c| c[frame]).sum::<f32>() / channels as f32
                        } else {
                            source[index.min(channels - 1)][frame]
                        };
                    }
                }
            }
            context.projectTimeSamples = done as int64;
            let changes = if done == 0 { &first } else { &idle };
            let mut data: ProcessData = std::mem::zeroed();
            data.processMode = ProcessModes_::kOffline as int32;
            data.symbolicSampleSize = SymbolicSampleSizes_::kSample32 as int32;
            data.numSamples = length as int32;
            data.numInputs = inputs;
            data.numOutputs = outputs;
            data.inputs = in_buses.as_mut_ptr();
            data.outputs = out_buses.as_mut_ptr();
            data.inputParameterChanges = changes.as_ptr();
            data.processContext = &mut context;
            if processor.process(&mut data) != kResultOk {
                return Err("The plugin failed while processing the clip".to_string());
            }
            if at.is_some() {
                let main = &out_audio[0];
                for (index, channel) in result.iter_mut().enumerate() {
                    for i in 0..length {
                        channel.push(if channels == 1 {
                            main.iter().map(|c| c[i]).sum::<f32>() / main.len() as f32
                        } else {
                            main[index.min(main.len() - 1)][i]
                        });
                    }
                }
            }
            done += length;
        }
        for channel in &mut result {
            channel.drain(..latency.min(channel.len()));
        }
        Ok(result)
    }
}

pub(super) unsafe fn describe(binary: &Path, wanted: &str, loaded: &mut Loaded) -> Result<Value, String> {
    let module = loaded.module.insert(Module::open(binary)?);
    let classes = module.effects();
    let chosen = match wanted {
        "" => classes.first(),
        id => classes.iter().find(|c| c.id == id),
    }
    .ok_or("The plugin file holds no matching audio effect")?;
    let effect = loaded.effect.insert(module.instantiate(&chosen.cid)?);
    effect.require_audio_in_and_out()?;
    let (params, truncated) = effect.parameters();
    Ok(json!({
        "classId": chosen.id,
        "name": chosen.name,
        "vendor": module.vendor(),
        "classes": classes.iter().map(|c| json!({"classId": c.id, "name": c.name})).collect::<Vec<_>>(),
        "params": params,
        "truncated": truncated,
    }))
}

pub(super) unsafe fn process(
    binary: &Path,
    wanted: &str,
    source: &[Vec<f32>],
    sample_rate: u32,
    values: &[(ParamID, ParamValue)],
    loaded: &mut Loaded,
) -> Result<Vec<Vec<f32>>, String> {
    let module = loaded.module.insert(Module::open(binary)?);
    let cid = module
        .effects()
        .into_iter()
        .find(|c| c.id == wanted)
        .ok_or("The plugin file no longer holds the effect this chain names")?
        .cid;
    let effect = loaded.effect.insert(module.instantiate(&cid)?);
    effect.process(source, sample_rate, values)
}
