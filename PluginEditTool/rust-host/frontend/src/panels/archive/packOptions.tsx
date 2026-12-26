import type { ArchiveCompressionMode, ArchivePackOptions } from '../../core/backend';
import { SPLIT_CHOICES, SPLIT_NAMING_NOTE } from './packOptionsModel';

export function PackOptionsFields({ value, onChange, disabled }: {
  value: ArchivePackOptions;
  onChange: (next: ArchivePackOptions) => void;
  disabled?: boolean;
}) {
  return (
    <>
      <label title="Two files with the same contents share one stored copy" style={{ display: 'inline-flex', alignItems: 'center', gap: 6, fontSize: 12.5 }}>
        <input type="checkbox" checked={value.shareData} disabled={disabled}
               onChange={e => onChange({ ...value, shareData: e.target.checked })} /> Shared data (store identical files once)
      </label>
      <select className="archive-filter-mode" aria-label="Compression" title="Sound, music and string files stay stored in the by-type mode because the game does not read them compressed" value={value.compression} disabled={disabled}
              onChange={e => onChange({ ...value, compression: e.target.value as ArchiveCompressionMode })}>
        <option value="perType">Compress by file type (sound files stay stored)</option>
        <option value="all">Compress every file</option>
        <option value="none">Store without compression (texture archives always compress)</option>
      </select>
      <select className="archive-filter-mode" aria-label="Split archive" title="Start a new numbered archive when the size limit would be passed" value={value.splitMb} disabled={disabled}
              onChange={e => onChange({ ...value, splitMb: Number(e.target.value) })}>
        {SPLIT_CHOICES.map(c => <option key={c.mb} value={c.mb}>{c.label}</option>)}
      </select>
      {value.splitMb > 0 && <div className="archive-meta">{SPLIT_NAMING_NOTE}</div>}
    </>
  );
}
