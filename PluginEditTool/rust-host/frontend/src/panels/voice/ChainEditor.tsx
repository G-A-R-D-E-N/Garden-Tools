import { useState } from 'react';
import { ArrowDown, ArrowUp, Trash2 } from 'lucide-react';
import type { ChainStep, EffectSpec, VoiceHost, Vst3Plugin } from '../../core/hosts/voice';
import { moveStep, newStep } from './chainModel';
import { Vst3Picker, Vst3Settings } from './Vst3Steps';

const pluginKey = (plugin: string | undefined, classId: string | undefined) => `${plugin}|${classId}`;

export default function ChainEditor({ voice, specs, steps, onChange }: {
  voice: VoiceHost;
  specs: EffectSpec[];
  steps: ChainStep[];
  onChange: (next: ChainStep[]) => void;
}) {
  const [plugins, setPlugins] = useState<Record<string, Vst3Plugin>>({});
  const remember = (info: Vst3Plugin) => setPlugins(known => ({ ...known, [pluginKey(info.plugin, info.classId)]: info }));
  const replace = (index: number, step: ChainStep) => onChange(steps.map((s, i) => (i === index ? step : s)));
  const setParam = (index: number, key: string, raw: string) => {
    const params = { ...steps[index].params };
    if (raw === '') delete params[key];
    else params[key] = Number(raw);
    replace(index, { ...steps[index], params });
  };

  return (
    <div className="voice-chain">
      <label className="audio-field">
        <span>Add effect</span>
        <select value="" onChange={e => {
          const spec = specs.find(s => s.type === e.target.value);
          if (spec) onChange([...steps, newStep(spec)]);
        }}>
          <option value="">Choose…</option>
          {specs.map(s => <option key={s.type} value={s.type}>{s.label}</option>)}
        </select>
      </label>
      <Vst3Picker voice={voice} onLoaded={(info, step) => { remember(info); onChange([...steps, step]); }} />
      {steps.map((step, index) => {
        const spec = specs.find(s => s.type === step.type);
        const name = spec?.label ?? step.name ?? step.type;
        return (
          <fieldset key={step.id ?? index} className="voice-step" aria-label={name}>
            <div className="voice-step-head">
              <label>
                <input type="checkbox" checked={step.enabled} onChange={e => replace(index, { ...step, enabled: e.target.checked })} />
                {name}
              </label>
              <button type="button" title="Move up" aria-label={`Move ${name} up`} disabled={index === 0}
                      onClick={() => onChange(moveStep(steps, index, -1))}><ArrowUp size={13} /></button>
              <button type="button" title="Move down" aria-label={`Move ${name} down`} disabled={index === steps.length - 1}
                      onClick={() => onChange(moveStep(steps, index, 1))}><ArrowDown size={13} /></button>
              <button type="button" title="Remove" aria-label={`Remove ${name}`}
                      onClick={() => onChange(steps.filter((_, i) => i !== index))}><Trash2 size={13} /></button>
            </div>
            {step.type === 'vst3' && (
              <Vst3Settings voice={voice} step={step} info={plugins[pluginKey(step.plugin, step.classId)]}
                            onLoaded={remember} onChange={next => replace(index, next)} />
            )}
            {spec?.params.map(param => (
              <label key={param.key} className="voice-param">
                <span>{param.label}</span>
                <input type="number" min={param.min} max={param.max} step="any" placeholder={String(param.default)}
                       value={step.params[param.key] ?? ''} onChange={e => setParam(index, param.key, e.target.value)} />
              </label>
            ))}
          </fieldset>
        );
      })}
    </div>
  );
}
