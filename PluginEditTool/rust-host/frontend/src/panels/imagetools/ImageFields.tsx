import type { ReactNode } from 'react';
import type { ImageFilter, ImageFormat } from '../../core/backend';
import { FILTERS, formatLabel, FORMATS, type ConvertValues } from './imageToolsModel';

export function PathRow({ label, value, onChange, placeholder, list, children }: {
  label: string;
  value: string;
  onChange: (value: string) => void;
  placeholder: string;
  list?: string;
  children?: ReactNode;
}) {
  return (
    <div className="archive-toolbar">
      <input className="archive-path-input" value={value} onChange={e => onChange(e.target.value)}
        aria-label={label} placeholder={placeholder} list={list} />
      {children}
    </div>
  );
}

export function Check({ label, checked, onChange }: { label: string; checked: boolean; onChange: (checked: boolean) => void }) {
  return (
    <label className="image-tools-check">
      <input type="checkbox" checked={checked} onChange={e => onChange(e.target.checked)} /> {label}
    </label>
  );
}

export function ErrorBanner({ error }: { error: string }) {
  if (!error) return null;
  return <div className="papyrus-banner error"><span className="image-tools-banner-text">{error}</span></div>;
}

export function ConvertFields({ values, onChange }: { values: ConvertValues; onChange: (values: ConvertValues) => void }) {
  const set = (patch: Partial<ConvertValues>) => onChange({ ...values, ...patch });
  return (
    <div className="archive-toolbar">
      <label>Filter{' '}
        <select value={values.filter} onChange={e => set({ filter: e.target.value as ImageFilter })}>
          {FILTERS.map(filter => <option key={filter} value={filter}>{filter}</option>)}
        </select>
      </label>
      <label>DDS format{' '}
        <select value={values.format} onChange={e => set({ format: e.target.value as ImageFormat })}>
          {FORMATS.map(format => <option key={format} value={format}>{formatLabel(format)}</option>)}
        </select>
      </label>
      <label>Colours{' '}
        <input className="image-tools-number" value={values.colours} onChange={e => set({ colours: e.target.value })}
          placeholder="all" inputMode="numeric" title="Reduce to 2 to 256 colours; blank keeps all" />
      </label>
      <Check label="Mipmaps" checked={values.mips} onChange={mips => set({ mips })} />
      <Check label="Never enlarge" checked={values.noUpscale} onChange={noUpscale => set({ noUpscale })} />
    </div>
  );
}
