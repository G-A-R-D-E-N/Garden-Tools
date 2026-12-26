import { Undo2, FolderOpen, Info } from 'lucide-react';
import { toHex, fromHex } from '../../util/colorHex';
import { fieldHelp } from './nifFieldHelp';
import type { TreeField } from './nifTree';

type Value = { value: unknown; onChange: (v: unknown) => void };

function arrayControl(t: 'vec2' | 'vec3' | 'color', { value, onChange }: Value) {
  const arr = (Array.isArray(value) ? value : [0, 0, 0]) as number[];
  if (t === 'color') {
    return (
      <div className="nif-color">
        <input type="color" value={toHex(arr)} onChange={e => onChange(fromHex(e.target.value))} />
        <span className="nif-color-hex">{toHex(arr)}</span>
      </div>
    );
  }
  const n = t === 'vec2' ? 2 : 3;
  return (
    <div className="nif-vec">
      {Array.from({ length: n }, (_, i) => (
        <input key={i} className="nif-in nif-num" type="number" step="any" value={Number(arr[i] ?? 0)}
               onChange={e => { const a = arr.slice(); a[i] = Number(e.target.value); onChange(a); }} />
      ))}
    </div>
  );
}

function fieldControl(t: string, { value, onChange }: Value, onBrowseTex: () => void) {
  const num = (e: React.ChangeEvent<HTMLInputElement>) => (e.target.value === '' ? 0 : Number(e.target.value));
  if (t === 'readonly') return <span className="nif-ro">{String(value)}</span>;
  if (t === 'string') return <input className="nif-in" value={String(value ?? '')} onChange={e => onChange(e.target.value)} />;
  if (t === 'tex') {
    return (
      <div className="nif-tex-row">
        <input className="nif-in" value={String(value ?? '')} placeholder="(empty slot)"
               onChange={e => onChange(e.target.value)} />
        <button className="nif-mini-btn" onClick={onBrowseTex} title="Browse for a .dds"><FolderOpen size={12} /></button>
      </div>
    );
  }
  if (t === 'bool') return <label className="nif-switch"><input type="checkbox" checked={!!value} onChange={e => onChange(e.target.checked)} /><span /></label>;
  if (t === 'float' || t === 'int') {
    return <input className="nif-in nif-num" type="number" step={t === 'int' ? 1 : 'any'}
                  value={Number(value ?? 0)} onChange={e => onChange(num(e))} />;
  }
  if (t === 'vec2' || t === 'vec3' || t === 'color') return arrayControl(t, { value, onChange });
  return <span className="nif-ro">{String(value)}</span>;
}

export default function FieldRow(
  { field, value, dirty, onChange, onRevert, onBrowseTex }: {
    field: TreeField; value: unknown; dirty: boolean;
    onChange: (v: unknown) => void; onRevert: () => void; onBrowseTex: () => void;
  }
) {
  const t = field.type;
  const help = fieldHelp(field.key, t);
  const info = help ? <span className="nif-help" title={help}><Info size={12} /></span> : null;

  if (t === 'flags') {
    const flags = (Array.isArray(value) ? value : []) as { key: string; label: string; on: boolean }[];
    const toggle = (k: string) => onChange(flags.map(f => (f.key === k ? { ...f, on: !f.on } : f)));
    return (
      <div className={`nif-frow nif-frow-flags ${dirty ? 'dirty' : ''}`}>
        <div className="nif-flags-head">
          <span className="nif-flabel">{field.label}</span>
          {info}
          {dirty && <button className="nif-revert" onClick={onRevert} title="Revert flags"><Undo2 size={12} /></button>}
        </div>
        <div className="nif-flags-grid">
          {flags.map(f => (
            <label key={f.key} className={`nif-flagchip ${f.on ? 'on' : ''}`} title={f.key}>
              <input type="checkbox" checked={f.on} onChange={() => toggle(f.key)} />
              <span>{f.label}</span>
            </label>
          ))}
        </div>
      </div>
    );
  }

  const control = fieldControl(t, { value, onChange }, onBrowseTex);
  const stacked = t === 'string' || t === 'tex' || t === 'vec2' || t === 'vec3';
  return (
    <div className={`nif-frow ${stacked ? 'nif-frow-stack' : ''} ${dirty ? 'dirty' : ''}`}>
      <div className="nif-frow-labelline">
        <span className="nif-flabel" title={field.key}>{field.label}</span>
        {info}
      </div>
      <div className="nif-fctl">
        {control}
        {dirty && <button className="nif-revert" onClick={onRevert} title="Revert this field"><Undo2 size={12} /></button>}
      </div>
    </div>
  );
}
