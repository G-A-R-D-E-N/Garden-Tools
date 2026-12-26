import { useEffect, useRef, useState } from 'react';
import type { ChainStep, VoiceHost, Vst3List, Vst3Param, Vst3Plugin } from '../../core/hosts/voice';
import { vst3Step } from './chainModel';
import { useTask } from './voiceHooks';
import { StatusLine } from './voiceShared';

const FILTER_FROM = 12;

export function Vst3Picker({ voice, onLoaded }: { voice: VoiceHost; onLoaded: (info: Vst3Plugin, step: ChainStep) => void }) {
  const [list, setList] = useState<Vst3List | null>(null);
  const [path, setPath] = useState('');
  const { busy, status, run } = useTask();
  const latest = useRef(onLoaded);
  useEffect(() => { latest.current = onLoaded; }, [onLoaded]);

  const scan = () => run(async () => {
    const found = await voice.Vst3Scan();
    setList(found);
    setPath('');
    return found.plugins.length ? undefined : `No VST3 plugins in ${found.folders.join(' or ')}`;
  });

  const add = () => run(async () => {
    const info = await voice.Vst3Describe(path, '');
    latest.current(info, vst3Step(info));
  });

  return (
    <div className="voice-vst3">
      <div className="voice-actions">
        <button type="button" className="sidebar-action-btn" disabled={busy} onClick={scan}>Find VST3 plugins</button>
        <button type="button" className="sidebar-action-btn" disabled={busy || !path} onClick={add}>Load plugin</button>
      </div>
      {!!list?.plugins.length && (
        <label className="audio-field">
          <span>VST3 plugin</span>
          <select value={path} onChange={e => setPath(e.target.value)}>
            <option value="">Choose…</option>
            {list.plugins.map(p => <option key={p.path} value={p.path}>{p.name}</option>)}
          </select>
        </label>
      )}
      <StatusLine status={status} />
    </div>
  );
}

function ParamRow({ param, value, onSet }: { param: Vst3Param; value: number | undefined; onSet: (next: number | null) => void }) {
  const current = value ?? param.default;
  const units = param.units ? ` ${param.units}` : '';
  return (
    <div className="voice-param" title={`0 is ${param.minText}${units}, 1 is ${param.maxText}${units}`}>
      <span>{param.title}</span>
      {param.options.length ? (
        <select aria-label={param.title} value={Math.min(param.steps, Math.floor(current * (param.steps + 1)))}
                onChange={e => onSet(Number(e.target.value) / param.steps)}>
          {param.options.map((text, i) => <option key={i} value={i}>{text || i}</option>)}
        </select>
      ) : (
        <input type="range" aria-label={param.title} min={0} max={1} step={param.steps > 0 ? 1 / param.steps : 0.001}
               value={current} onChange={e => onSet(Number(e.target.value))} />
      )}
      <span className="voice-muted">{value === undefined ? `${param.defaultText}${units}` : value.toFixed(3)}</span>
      <button type="button" className="sidebar-action-btn" disabled={value === undefined} aria-label={`Reset ${param.title}`} onClick={() => onSet(null)}>Reset</button>
    </div>
  );
}

export function Vst3Settings({ voice, step, info, onLoaded, onChange }: {
  voice: VoiceHost;
  step: ChainStep;
  info: Vst3Plugin | undefined;
  onLoaded: (info: Vst3Plugin) => void;
  onChange: (next: ChainStep) => void;
}) {
  const [filter, setFilter] = useState('');
  const { busy, status, run } = useTask();
  const latest = useRef({ step, onChange });
  const mounted = useRef(true);
  const requestSeq = useRef(0);
  useEffect(() => { latest.current = { step, onChange }; }, [step, onChange]);
  useEffect(() => {
    mounted.current = true;
    return () => { mounted.current = false; };
  }, []);

  const load = (classId: string) => run(async () => {
    const seq = ++requestSeq.current;
    const loaded = await voice.Vst3Describe(step.plugin ?? '', classId);
    if (!mounted.current || seq !== requestSeq.current) return;
    onLoaded(loaded);
    const now = latest.current;
    if (now.step.id !== step.id || now.step.plugin !== step.plugin || now.step.classId !== step.classId) return;
    if (loaded.classId !== now.step.classId) {
      now.onChange({ ...now.step, classId: loaded.classId, name: loaded.name, params: {} });
    }
  });

  const set = (id: string, value: number | null) => {
    const params = { ...step.params };
    if (value === null) delete params[id];
    else params[id] = value;
    onChange({ ...step, params });
  };

  const needle = filter.trim().toLowerCase();

  return (
    <div>
      <div className="voice-muted">{step.plugin}</div>
      {!info && (
        <button type="button" className="sidebar-action-btn" disabled={busy} onClick={() => load(step.classId ?? '')}>
          Show settings
        </button>
      )}
      {info && info.classes.length > 1 && (
        <label className="voice-param">
          <span>Effect in this file</span>
          <select value={info.classId} disabled={busy} onChange={e => { setFilter(''); load(e.target.value); }}>
            {info.classes.map(c => <option key={c.classId} value={c.classId}>{c.name}</option>)}
          </select>
        </label>
      )}
      {info && (info.params.length > FILTER_FROM || filter !== '') && (
        <label className="voice-param">
          <span>Find a setting</span>
          <input value={filter} onChange={e => setFilter(e.target.value)} />
        </label>
      )}
      {info?.params.filter(p => p.title.toLowerCase().includes(needle)).map(param => (
        <ParamRow key={param.id} param={param} value={step.params[param.id]} onSet={value => set(param.id, value)} />
      ))}
      {info && !info.params.length && <div className="voice-muted">This plugin lists no adjustable settings.</div>}
      {info?.truncated && <div className="voice-muted">Only the first {info.params.length} settings are listed.</div>}
      <StatusLine status={status} />
    </div>
  );
}
