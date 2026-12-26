import { useEffect, useState } from 'react';
import type { NifHost } from '../../core/backend';
import VertexPaintTools from './VertexPaintTools';
import { sendPaint, useVertexShapes, type Paint } from './useVertexShapes';

type Selection = { block?: number; verts: readonly number[] } | null;

export default function NifVertexColors(
  { nif, nifPath, selection, disabled, onSaved, appendLog, onBusyChange, reloadKey = 0 }: {
    nif: NifHost;
    nifPath: string;
    selection: Selection;
    disabled: boolean;
    onSaved: () => void | Promise<void>;
    appendLog: (line: string) => void;
    onBusyChange?: (busy: boolean) => void;
    reloadKey?: number;
  }
) {
  const {
    shapes, setShapes, source, setSource, loaded, latestPath, block, setBlock, error, setError, notice, setNotice,
  } = useVertexShapes(nif, nifPath, reloadKey, appendLog);
  const [busy, setBusy] = useState(false);

  useEffect(() => {
    onBusyChange?.(busy);
    return () => onBusyChange?.(false);
  }, [busy, onBusyChange]);

  const ready = loaded === nifPath;
  const current = ready ? shapes.find(s => s.block === block) : undefined;
  const hasColours = current?.color.present ?? false;
  const locked = disabled || busy || block === null || !ready;
  const selectedHere = selection !== null && selection.block === block && selection.verts.length > 0;

  const send = async (label: string, op: Paint) => {
    if (block === null || busy) return;
    await sendPaint(label, op, {
      nif, nifPath, block, source, latestPath, appendLog, onSaved, setBusy, setError, setNotice, setShapes, setSource,
    });
  };

  return (
    <div className="nif-vc">
      <div className="nif-uv-toolbar">
        <label className="nif-uv-field">Shape
          <select aria-label="Colour shape" value={block ?? ''} disabled={!shapes.length} onChange={e => setBlock(Number(e.target.value))}>
            {shapes.map(s => <option key={s.block} value={s.block}>{s.name || `shape ${s.block}`}</option>)}
          </select>
        </label>
        {current && <span className="nif-uv-label">{`${current.vertices.toLocaleString()} verts · ${hasColours ? 'has colours' : 'no colours'}`}</span>}
      </div>
      <VertexPaintTools locked={locked} hasColours={hasColours} selectedHere={selectedHere} selection={selection} onPaint={send} />
      {error && (
        <div className="nif-uv-toolbar">
          <span className="papyrus-warn" title={error}>{`Paint failed -- ${error.split('\n')[0]}`}</span>
        </div>
      )}
      {notice && (
        <div className="nif-uv-toolbar">
          <span className="papyrus-warn">{notice}</span>
        </div>
      )}
    </div>
  );
}
