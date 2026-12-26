import { useRef, useState, type DragEvent } from 'react';
import type { AudioHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { baseName, isSuccess, modeVerb, normalizeAudioReply, type AudioJob, type Mode } from './audioModel';
import { readLS, setLS, type Field } from './useAudioForm';

export function useAudioLog() {
  const [log, setLog] = useState<string[]>([]);
  const append = (line: string) =>
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));
  return { log, append, clear: () => setLog([]) };
}

export function useAudioRun(audio: AudioHost | undefined, appendLog: (line: string) => void) {
  const [mode, setMode] = useState<Mode>(() => (readLS('mode', 'to-xwm') as Mode));
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');
  const [lastOutDir, setLastOutDir] = useState('');
  const runRequestRef = useRef(0);

  const switchMode = (next: Mode) => {
    if (next === mode) return;
    runRequestRef.current++;
    setMode(next);
    setLS('mode', next);
    setBusy(false);
    setResult('');
    setLastOutDir('');
  };

  const run = async (job: AudioJob) => {
    if (!job) return;
    const verb = modeVerb(mode);
    const name = baseName(job.source);
    const requestId = ++runRequestRef.current;
    const active = () => requestId === runRequestRef.current;
    setBusy(true); setResult('Working…');
    try {
      const out = await job.execute();
      if (!active()) return;
      const text = normalizeAudioReply(out || '(no output)');
      const ok = isSuccess(text);
      setResult(text);
      setLastOutDir('');
      if (ok) {
        const savedMatch = text.match(/-> ([^,)\n]+)/);
        if (savedMatch) setLastOutDir(savedMatch[1].trim());
      }
      appendLog(`${ok ? '✓' : '✗'} ${verb} ${name} -- ${text.split('\n')[0]}`);
    } catch (e) {
      if (!active()) return;
      const msg = 'Error: ' + errorText(e);
      setResult(msg);
      setLastOutDir('');
      appendLog(`✗ ${verb} ${name} -- ${msg}`);
    } finally { if (active()) setBusy(false); }
  };

  const openOut = async () => {
    if (!audio || !lastOutDir) return;
    try {
      const error = await audio.OpenFolder(lastOutDir);
      if (error) setResult('Could not open folder: ' + error);
    } catch (e) { setResult('Could not open folder: ' + errorText(e)); }
  };

  return { mode, busy, result, lastOutDir, switchMode, run, openOut };
}

export interface AudioIo {
  unavailable: boolean;
  dragOver: boolean;
  setDragOver: (over: boolean) => void;
  onDrop: (e: DragEvent, field: Field) => void;
  browseFile: (field: Field, title: string, filter: string) => void;
  browseSave: (field: Field, title: string, filter: string) => void;
  appendLog: (line: string) => void;
}

export function useAudioIo(audio: AudioHost | undefined, appendLog: (line: string) => void): AudioIo {
  const [dragOver, setDragOver] = useState(false);
  const onDrop = async (e: DragEvent, field: Field) => {
    e.preventDefault(); setDragOver(false);
    if (!audio) return;
    try {
      const f = e.dataTransfer?.files?.[0];
      if (!f) return;
      const buf = await f.arrayBuffer();
      const bytes = new Uint8Array(buf);
      const chunks: string[] = [];
      for (let i = 0; i < bytes.length; i += 0x8000) {
        chunks.push(String.fromCharCode(...bytes.subarray(i, i + 0x8000)));
      }
      const b64 = btoa(chunks.join(''));
      const path = await audio.StageDroppedFile(f.name, b64);
      if (path.startsWith('ERR:')) { appendLog('✗ drop failed -- ' + path); return; }
      field.set(path);
      appendLog('• dropped ' + f.name + ' -> source set');
    } catch (err) {
      appendLog('✗ drop failed -- ' + errorText(err));
    }
  };
  const pickInto = async (field: Field, pick: () => Promise<string>) => {
    try {
      const p = await pick();
      if (p) field.set(p);
    } catch (e) {
      appendLog('✗ browse failed -- ' + errorText(e));
    }
  };
  const browseFile = async (field: Field, title: string, filter: string) => {
    if (audio) await pickInto(field, () => audio.BrowseForFile(title, filter));
  };
  const browseSave = async (field: Field, title: string, filter: string) => {
    if (audio) await pickInto(field, () => audio.BrowseForSave(title, filter));
  };
  return { unavailable: !audio, dragOver, setDragOver, onDrop, browseFile, browseSave, appendLog };
}
