import { useState } from 'react';
import { Search } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import {
  auditChannels, describeChannels, describeObject, describePackfile, describeRepack, describeSearch, describeTree,
  describeUsage, readObject, readObjectTree, readPackfile, readRepackCheck, readSymbolUsage, searchHkx,
} from './hkxInspectClient';
import InspectResult, { type InspectOutcome } from './HkxInspectResults';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

type Mode = InspectOutcome['mode'];

const MODES: { mode: Mode; label: string; extra?: string }[] = [
  { mode: 'object', label: 'Object', extra: 'Object id' },
  { mode: 'tree', label: 'Object tree' },
  { mode: 'search', label: 'Search', extra: 'Search text' },
  { mode: 'packfile', label: 'Packfile' },
  { mode: 'repack', label: 'Repack check' },
  { mode: 'channels', label: 'Channels', extra: 'Animation file or folder' },
  { mode: 'usage', label: 'Symbol usage' },
];

async function inspect(host: HkxHost, mode: Mode, target: string, extra: string): Promise<{ result: InspectOutcome; notice: string }> {
  if (mode === 'object') {
    const id = Number(extra);
    if (!Number.isInteger(id) || id < 0) throw new Error('the object id must be zero or more');
    const value = await readObject(host, target, id);
    return { result: { mode, value }, notice: describeObject(value) };
  }
  if (mode === 'tree') {
    const value = await readObjectTree(host, target);
    return { result: { mode, value }, notice: describeTree(value) };
  }
  if (mode === 'search') {
    const value = await searchHkx(host, target, extra);
    return { result: { mode, value }, notice: describeSearch(value) };
  }
  if (mode === 'packfile') {
    const value = await readPackfile(host, target);
    return { result: { mode, value }, notice: describePackfile(value) };
  }
  if (mode === 'repack') {
    const value = await readRepackCheck(host, target);
    return { result: { mode, value }, notice: describeRepack(value) };
  }
  if (mode === 'channels') {
    const value = await auditChannels(host, target, extra);
    return { result: { mode, value }, notice: describeChannels(value) };
  }
  const value = await readSymbolUsage(host, target);
  return { result: { mode, value }, notice: describeUsage(value) };
}

interface Props {
  host?: HkxHost;
  initialPath: string;
  disabled: boolean;
}

export default function HkxInspectTools({ host, initialPath, disabled }: Props) {
  const [mode, setMode] = useState<Mode>('object');
  const [path, setPath] = useState(initialPath);
  const [extra, setExtra] = useState('');
  const [result, setResult] = useState<InspectOutcome | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const current = MODES.find(item => item.mode === mode)!;
  const locked = disabled || busy;
  const ready = path.trim() !== '' && (!current.extra || extra.trim() !== '');

  const run = async () => {
    if (!host || !ready) return;
    setBusy(true);
    setError('');
    try {
      const found = await inspect(host, mode, path.trim(), extra.trim());
      setResult(found.result);
      setNotice(found.notice);
    } catch (e) {
      setResult(null);
      setError(messageOf(e));
      setNotice('');
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Search size={13} /> Inspect</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Inspection mode</span>
          <select value={mode} disabled={locked} aria-label="Inspection"
                  onChange={e => { setMode(e.target.value as Mode); setExtra(''); setResult(null); setNotice(''); setError(''); }}>
            {MODES.map(item => <option key={item.mode} value={item.mode}>{item.label}</option>)}
          </select>
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">{mode === 'channels' ? 'Skeleton file' : 'Target path'}</span>
          <input value={path} disabled={locked}
                 aria-label={mode === 'channels' ? 'Skeleton path' : 'Inspect path'}
                 placeholder={mode === 'channels' ? 'Path to the skeleton .hkx' : mode === 'search' ? 'An .hkx file or a folder' : 'Path to an .hkx file'}
                 onChange={e => setPath(e.target.value)} />
        </div>
        {current.extra ? (
          <div className="hkx-field">
            <span className="hkx-field-label">{current.extra}</span>
            <input value={extra} disabled={locked} aria-label={current.extra}
                   placeholder={current.extra} onChange={e => setExtra(e.target.value)} />
          </div>
        ) : null}
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={locked || !ready} onClick={() => void run()}>
            Inspect
          </button>
        </div>
      </div>

      {result ? <InspectResult result={result} /> : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}
