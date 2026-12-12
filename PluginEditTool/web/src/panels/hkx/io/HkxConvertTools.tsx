import { useState } from 'react';
import { RefreshCw } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import { convertAsset, describeConversion, type HkxConvertReply } from './hkxWriteClient';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface Props {
  host?: HkxHost;
  initialPath: string;
  disabled: boolean;
}

export default function HkxConvertTools({ host, initialPath, disabled }: Props) {
  const [path, setPath] = useState(initialPath);
  const [target, setTarget] = useState('');
  const [outPath, setOutPath] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [pointerSize, setPointerSize] = useState(0);
  const [preview, setPreview] = useState<HkxConvertReply | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const run = async (save: boolean) => {
    if (!host || !path.trim()) return;
    setBusy(true);
    setError('');
    try {
      const reply = await convertAsset(host, path.trim(), target.trim(), save ? outPath.trim() : '',
        save && preview ? preview.source : '', overwrite, pointerSize);
      setPreview(save ? null : reply);
      setNotice(describeConversion(reply));
    } catch (e) {
      setError(messageOf(e));
      setNotice('');
      setPreview(null);
    } finally {
      setBusy(false);
    }
  };

  const reset = () => setPreview(null);

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><RefreshCw size={13} /> Convert Havok version</div>
      <div className="hkx-tool-body">
        <div className="hkx-tool-note">Checks hk_2014.1.0-r1 packfiles: same-version identity, or pointer re-layout (4-byte layouts are derived and unverified until issue #1731); no field-changing version pair exists yet.</div>
        <div className="hkx-field">
          <span className="hkx-field-label">Source HKX</span>
          <input value={path} disabled={disabled || busy} aria-label="Convert source path"
                 placeholder="Path to the .hkx" onChange={e => { setPath(e.target.value); reset(); }} />
        </div>
        <div className="hkx-field-row">
          <div className="hkx-field">
            <span className="hkx-field-label">Target version</span>
            <input value={target} disabled={disabled || busy} aria-label="Target version"
                   placeholder="Target version (default: the file's own)" onChange={e => { setTarget(e.target.value); reset(); }} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">Pointer size</span>
            <select value={pointerSize} disabled={disabled || busy} aria-label="Pointer size"
                    onChange={e => { setPointerSize(Number(e.target.value)); reset(); }}>
              <option value={0}>Keep the pointer size</option>
              <option value={4}>4-byte pointers</option>
              <option value={8}>8-byte pointers</option>
            </select>
          </div>
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Output HKX</span>
          <input value={outPath} disabled={disabled || busy} aria-label="Convert output path"
                 placeholder="Output .hkx, a different file (needed to save)" onChange={e => setOutPath(e.target.value)} />
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={overwrite} disabled={disabled || busy}
                 onChange={e => { setOverwrite(e.target.checked); reset(); }} /> Replace an existing output file
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={disabled || busy || !path.trim()}
                  onClick={() => void run(false)}>
            Preview conversion
          </button>
          <button className="sidebar-action-btn"
                  disabled={disabled || busy || !path.trim() || !outPath.trim() || !preview || !preview.ok}
                  onClick={() => void run(true)}>
            Save conversion
          </button>
        </div>
      </div>

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
      {preview && preview.relayout_classes && preview.relayout_classes.length > 0 ? (
        <div className="hkx-status" aria-label="Converted classes">
          Converted classes (decode table): {preview.relayout_classes.join(', ')}
          {preview.relaid_out && !preview.narrow_layout_measured
            ? '; 4-byte layout derived, unverified (issue #1731)'
            : ''}
        </div>
      ) : null}
      {preview?.relaid_out && preview.evidence
        ? <div className="hkx-status" aria-label="Conversion evidence">{preview.evidence}</div>
        : null}
      {preview && preview.opaque_classes.length > 0
        ? <div className="hkx-status">Left opaque: {preview.opaque_classes.join(', ')}</div> : null}
      {preview && preview.changes.length > 0 ? (
        <ul className="hkx-list" aria-label="Changed fields">
          {preview.changes.map((c, i) => (
            <li key={i}>{`${c.class} ${c.object} ${c.member}: ${c.before} to ${c.after}`}</li>
          ))}
        </ul>
      ) : null}
      {preview && preview.diagnostics.length > 0 ? (
        <ul className="hkx-list-warn" aria-label="Conversion diagnostics">
          {preview.diagnostics.map((d, i) => <li key={i}>{`${d.level}: ${d.member || 'object'} ${d.message}`}</li>)}
        </ul>
      ) : null}
    </div>
  );
}
