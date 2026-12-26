export const MAX_RECORDING_SAMPLES = 23_000_000;

export interface Take { sampleRate: number; pcm: Int16Array }
export interface Capture { sampleRate: number; stop: () => Take }

export function toPcm16(input: Float32Array): Int16Array {
  const out = new Int16Array(input.length);
  for (let i = 0; i < input.length; i++) {
    const sample = Math.max(-1, Math.min(1, input[i]));
    out[i] = Math.round(sample < 0 ? sample * 32768 : sample * 32767);
  }
  return out;
}

export function pcmToBase64(pcm: Int16Array): string {
  const bytes = new Uint8Array(pcm.buffer, pcm.byteOffset, pcm.byteLength);
  const chunks: string[] = [];
  for (let i = 0; i < bytes.length; i += 0x8000) {
    chunks.push(String.fromCharCode(...bytes.subarray(i, i + 0x8000)));
  }
  return btoa(chunks.join(''));
}

function join(chunks: Int16Array[], length: number): Int16Array {
  const out = new Int16Array(length);
  let at = 0;
  for (const chunk of chunks) {
    out.set(chunk, at);
    at += chunk.length;
  }
  return out;
}

export function base64ToPcm(data: string): Int16Array {
  const binary = atob(data);
  const bytes = new Uint8Array(binary.length & ~1);
  for (let i = 0; i < bytes.length; i++) bytes[i] = binary.charCodeAt(i);
  return new Int16Array(bytes.buffer);
}

interface Microphone { context: AudioContext; close: () => void }

async function openMicrophone(deviceId: string, onInput: (input: Float32Array) => void): Promise<Microphone> {
  if (!navigator.mediaDevices?.getUserMedia) throw new Error('This window does not offer microphone capture.');
  const stream = await navigator.mediaDevices.getUserMedia({
    audio: {
      deviceId: deviceId ? { exact: deviceId } : undefined,
      channelCount: 1,
      echoCancellation: false,
      noiseSuppression: false,
      autoGainControl: false,
    },
  });
  const release = () => stream.getTracks().forEach(track => track.stop());
  try {
    const context = new AudioContext();
    await context.resume();
    const source = context.createMediaStreamSource(stream);
    const processor = context.createScriptProcessor(4096, 1, 1);
    processor.onaudioprocess = event => onInput(event.inputBuffer.getChannelData(0));
    source.connect(processor);
    processor.connect(context.destination);
    return {
      context,
      close: () => {
        processor.onaudioprocess = null;
        processor.disconnect();
        source.disconnect();
        release();
        void context.close();
      },
    };
  } catch (e) {
    release();
    throw e;
  }
}

export async function startCapture(
  deviceId: string,
  onProgress: (samples: number, peak: number) => void,
): Promise<Capture> {
  const chunks: Int16Array[] = [];
  let total = 0;
  const { context, close } = await openMicrophone(deviceId, input => {
    const chunk = toPcm16(input.subarray(0, Math.max(0, MAX_RECORDING_SAMPLES - total)));
    if (!chunk.length) return;
    chunks.push(chunk);
    total += chunk.length;
    onProgress(total, input.reduce((max, sample) => Math.max(max, Math.abs(sample)), 0));
  });
  return {
    sampleRate: context.sampleRate,
    stop: () => {
      close();
      return { sampleRate: context.sampleRate, pcm: join(chunks, total) };
    },
  };
}

const MAX_QUEUED_BLOCKS = 4;

export async function startMonitor(
  deviceId: string,
  process: (pcm: Int16Array, sampleRate: number, restart: boolean) => Promise<Int16Array>,
  onError: (error: unknown) => void,
): Promise<{ stop: () => void }> {
  const queue: Int16Array[] = [];
  let output: AudioContext | null = null;
  let playAt = 0;
  let restart = true;
  let draining = false;
  let stopped = false;

  const play = (pcm: Int16Array, context: AudioContext) => {
    const buffer = context.createBuffer(1, pcm.length, context.sampleRate);
    const channel = buffer.getChannelData(0);
    for (let i = 0; i < pcm.length; i++) channel[i] = pcm[i] / 32768;
    const node = context.createBufferSource();
    node.buffer = buffer;
    node.connect(context.destination);
    playAt = Math.max(playAt, context.currentTime + 0.02);
    node.start(playAt);
    playAt += buffer.duration;
  };

  const drain = async () => {
    if (draining || !output) return;
    draining = true;
    const context = output;
    try {
      for (let block = queue.shift(); block && !stopped; block = queue.shift()) {
        const first = restart;
        restart = false;
        const processed = await process(block, context.sampleRate, first);
        if (!stopped && processed.length) play(processed, context);
      }
    } catch (e) {
      if (!stopped) onError(e);
    } finally {
      draining = false;
    }
  };

  const microphone = await openMicrophone(deviceId, input => {
    queue.push(toPcm16(input));
    if (queue.length > MAX_QUEUED_BLOCKS) queue.splice(0, queue.length - 1);
    void drain();
  });
  output = microphone.context;
  return {
    stop: () => {
      if (stopped) return;
      stopped = true;
      queue.length = 0;
      microphone.close();
    },
  };
}
