import { useEffect, useRef, useState } from 'react';
import type { ChainStep, EffectPreset, EffectSpec, VoiceHost } from '../../core/hosts/voice';
import { getAudio } from '../../core/backend';
import BulkProcess from './BulkProcess';
import ChainEditor from './ChainEditor';
import { chainJson, EMPTY_CHAIN, readChain, toSteps } from './chainModel';
import LiveMonitor from './LiveMonitor';
import {
  OverwriteBox, PathField, PRESET_FILTER, SOUND_FILTER, StatusLine, WAV_OUT_FILTER,
} from './voiceShared';
import { useStored, useTask } from './voiceHooks';

export default function EffectsTab({ voice }: { voice: VoiceHost }) {
  const [specs, setSpecs] = useState<EffectSpec[]>([]);
  const [presets, setPresets] = useState<EffectPreset[]>([]);
  const [stored, setStored] = useStored('chain', EMPTY_CHAIN);
  const [source, setSource] = useStored('effectsSource', '');
  const [output, setOutput] = useStored('effectsOutput', '');
  const [overwrite, setOverwrite] = useState(false);
  const [playback, setPlayback] = useState<{ label: string; url: string } | null>(null);
  const { busy, status, run } = useTask();
  const latestSource = useRef(source);
  const chainVersion = useRef(0);
  const mounted = useRef(true);
  useEffect(() => { latestSource.current = source; }, [source]);
  useEffect(() => {
    mounted.current = true;
    return () => { mounted.current = false; };
  }, []);
  const [steps, setStepsState] = useState<ChainStep[]>(() => readChain(stored));
  const setSteps = (next: ChainStep[]) => {
    if (!mounted.current) return;
    chainVersion.current += 1;
    setStepsState(next);
    setStored(chainJson(next));
  };
  const chain = chainJson(steps);

  useEffect(() => {
    void run(async () => {
      const catalog = await voice.EffectCatalog();
      setSpecs(catalog.effects);
      setPresets(catalog.presets ?? []);
    });
  }, [voice, run]);

  const play = (label: string, effects: string) => run(async () => {
    setPlayback(null);
    const preview = await voice.ProcessSound(source.trim(), effects);
    if (latestSource.current !== source) return;
    setPlayback({ label, url: preview.dataUrl });
    return `${label}: ${preview.seconds.toFixed(2)} s, ${preview.sampleRate} Hz, ${preview.channels} ch`;
  });

  const save = () => run(async () => {
    const reply = await voice.ProcessFile(source.trim(), chain, output.trim(), overwrite);
    return reply.lipPath ? `Saved ${reply.outputPath} and ${reply.lipPath}` : `Saved ${reply.outputPath}`;
  });

  const loadPreset = () => run(async () => {
    const version = chainVersion.current;
    const path = await getAudio()?.BrowseForFile('Load effect preset', PRESET_FILTER);
    if (!path) return;
    const loaded = (await voice.LoadPreset(path)).effects;
    if (chainVersion.current !== version) return `Skipped ${path}: chain changed while loading`;
    setSteps(toSteps(loaded));
    return `Loaded ${path}`;
  });

  const savePreset = () => run(async () => {
    const path = await getAudio()?.BrowseForSave('Save effect preset', PRESET_FILTER);
    if (!path) return;
    return `Saved ${(await voice.SavePreset(path, chain, overwrite)).outputPath}`;
  });

  return (
    <div className="audio-body">
      <div className="audio-form">
        <PathField label="Source sound" value={source} onChange={next => { setSource(next); setPlayback(null); }}
                   browse={{ kind: 'file', title: 'Select a sound', filter: SOUND_FILTER }} />
        <label className="audio-field">
          <span>Built-in preset</span>
          <select value="" disabled={!presets.length} onChange={e => {
            const preset = presets.find(p => p.name === e.target.value);
            if (preset) setSteps(toSteps(preset.effects));
          }}>
            <option value="">Replace the chain with…</option>
            {presets.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
          </select>
        </label>
        <ChainEditor voice={voice} specs={specs} steps={steps} onChange={setSteps} />
        <div className="voice-actions">
          <button type="button" className="sidebar-action-btn" disabled={busy} onClick={loadPreset}>Load preset…</button>
          <button type="button" className="sidebar-action-btn" disabled={busy || !steps.length} onClick={savePreset}>Save preset…</button>
        </div>
      </div>
      <div className="voice-single">
        <div className="voice-actions">
          <button type="button" className="sidebar-action-btn" disabled={busy || !source.trim()} onClick={() => play('Original', EMPTY_CHAIN)}>Preview original</button>
          <button type="button" className="sidebar-action-btn" disabled={busy || !source.trim()} onClick={() => play('Processed', chain)}>Preview processed</button>
        </div>
        {playback && <audio aria-label={`${playback.label} preview`} controls autoPlay src={playback.url} />}
        <LiveMonitor voice={voice} chain={chain}
                     skipped={steps.some(s => s.enabled && ['speed', 'normalize', 'vst3'].includes(s.type))} />
        <PathField label="Output .wav" value={output} onChange={setOutput}
                   browse={{ kind: 'save', title: 'Save processed sound as', filter: WAV_OUT_FILTER }} />
        <OverwriteBox checked={overwrite} onChange={setOverwrite} />
        <div className="voice-actions">
          <button type="button" className="audio-run" disabled={busy || !source.trim() || !output.trim()} onClick={save}>Save processed</button>
        </div>
        <StatusLine status={status} />
        <BulkProcess voice={voice} chain={chain} overwrite={overwrite} />
      </div>
    </div>
  );
}
