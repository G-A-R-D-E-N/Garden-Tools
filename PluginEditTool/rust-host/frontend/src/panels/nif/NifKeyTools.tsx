import { useEffect, useState } from 'react';
import { Boxes } from 'lucide-react';
import type { NifHost } from '../../core/backend';
import KeyRowEditor from './KeyRowEditor';
import { INTERPOLATIONS, blankKey, parseKeys } from './keyToolsClient';
import { applyKeys, useKeyRows } from './useKeyRows';

interface Props {
  nif: NifHost;
  nifPath: string;
  blocks: { id: number; type: string; name: string }[];
  disabled: boolean;
  expectedSource?: string;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  onBusyChange?: (busy: boolean) => void;
}

export default function NifKeyTools(
  { nif, nifPath, blocks, disabled, expectedSource = '', appendLog, onSaved, onBusyChange }: Props,
) {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const {
    block, channelId, interpolation, rows, setRows, picked, channels, channel, labels, loaded, loadKeys,
    pickBlock, pickChannel, pickInterpolation, setCell,
  } = useKeyRows({ nif, nifPath, blocks, appendLog, setError });

  useEffect(() => { onBusyChange?.(busy); }, [busy, onBusyChange]);

  const keys = parseKeys(rows);
  const idle = disabled || busy;

  const apply = async () => {
    if (idle || !channel || !keys) return;
    await applyKeys({
      nif, nifPath, block, channel, channels, interpolation, keys, expectedSource, loaded, loadKeys, appendLog, onSaved, setBusy, setError,
    });
  };

  return (
    <div className="nif-meshtools">
      <div className="nif-flags-head">
        <span className="nif-flabel"><Boxes size={12} /> Key tools</span>
        <select className="nif-in" value={block} disabled={idle} aria-label="Key tools block"
                onChange={e => pickBlock(Number(e.target.value))}>
          <option value={-1}>Select a key block…</option>
          {blocks.map(b => <option key={b.id} value={b.id}>{b.id}: {b.type}{b.name ? ` ${b.name}` : ''}</option>)}
        </select>
        <select className="nif-in" value={channelId} disabled={idle || !picked} aria-label="Key tools channel"
                onChange={e => pickChannel(e.target.value)}>
          {channels.map(c => <option key={c.id} value={c.id}>{c.label}</option>)}
        </select>
        <select className="nif-in" value={interpolation} disabled={idle || !channel} aria-label="Key tools interpolation"
                onChange={e => pickInterpolation(Number(e.target.value))}>
          {INTERPOLATIONS.map(i => <option key={i.value} value={i.value}>{i.label}</option>)}
        </select>
      </div>
      {channel && rows.map((row, at) => (
        <KeyRowEditor key={at} row={row} at={at} labels={labels} idle={idle} removable={rows.length >= 2} onCell={setCell}
          onRemove={() => setRows(current => current.filter((_, i) => i !== at))} />
      ))}
      <div className="nif-editor-actions">
        <button className="sidebar-action-btn" disabled={idle || !channel}
                onClick={() => channel && setRows(current => [...current, blankKey(labels.length)])}>
          Add key
        </button>
        <button className="sidebar-action-btn" disabled={idle || !channel || !keys} onClick={() => void apply()}
                title="Replace the whole channel with these keys and save the file; times must not decrease">
          Apply keys
        </button>
      </div>
      {error && <span className="papyrus-warn" title={error}>{error.split('\n')[0]}</span>}
    </div>
  );
}
