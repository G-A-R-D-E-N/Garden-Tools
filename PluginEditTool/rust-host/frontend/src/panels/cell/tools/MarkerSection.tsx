import { useState } from 'react';
import type { AuthoredKind, AuthoredRequest, AuthoredResult, CellPlacedReference, MultiboundResult } from '../../../core/backend';
import type { EditRunner } from './BatchSection';
import TransformFields from './TransformFields';
import { emptyTransform, parsePositive, parseSize, parseTransform, type TransformForm } from './authoredRequest';
import { callCellMethod } from '../patch/cellPatchTarget';

type MarkerKind = Exclude<AuthoredKind, 'primitive'>;

const KINDS: { id: MarkerKind; label: string }[] = [
  { id: 'room', label: 'Room bounds' },
  { id: 'portal', label: 'Portal' },
  { id: 'occlusionPlane', label: 'Occlusion plane' },
  { id: 'occlusionBox', label: 'Occlusion box' },
  { id: 'multibound', label: 'Multibound' },
];

interface MarkerInput {
  cellKey: string | undefined;
  kind: MarkerKind;
  transform: TransformForm;
  width: string;
  height: string;
  half: [string, string, string];
  roomA: string;
  roomB: string;
}

function buildMarker({ cellKey, kind, transform, width, height, half, roomA, roomB }: MarkerInput):
  { value: AuthoredRequest } | { error: string } {
  if (!cellKey) return { error: 'Load a cell first.' };
  const at = parseTransform(transform);
  if ('error' in at) return at;
  const request: AuthoredRequest = { cell: cellKey, kind, transform: at.value };
  if (kind === 'portal' || kind === 'occlusionPlane') {
    const w = parsePositive(width, 'Width');
    const h = parsePositive(height, 'Height');
    if ('error' in w) return w;
    if ('error' in h) return h;
    request.width = w.value;
    request.height = h.value;
  }
  if (kind === 'portal') {
    if (!roomA || !roomB) return { error: 'Choose both rooms with Use selected.' };
    if (roomA === roomB) return { error: 'A portal needs two different rooms.' };
    request.roomA = roomA;
    request.roomB = roomB;
  }
  if (kind === 'multibound' || kind === 'occlusionBox') {
    const size = parseSize(half, false);
    if ('error' in size) return size;
    request.size = size.value;
  }
  return { value: request };
}

function PortalRooms({ selected, roomA, roomB, onRoomA, onRoomB }: {
  selected: CellPlacedReference | null;
  roomA: string;
  roomB: string;
  onRoomA: (formKey: string) => void;
  onRoomB: (formKey: string) => void;
}) {
  return (
    <div className="cell-tools-row">
      <button className="papyrus-copy" disabled={!selected} onClick={() => selected && onRoomA(selected.formKey)}>Use selected as room A</button>
      <code className="cell-tools-key-value">{roomA || 'none'}</code>
      <button className="papyrus-copy" disabled={!selected} onClick={() => selected && onRoomB(selected.formKey)}>Use selected as room B</button>
      <code className="cell-tools-key-value">{roomB || 'none'}</code>
    </div>
  );
}

export default function MarkerSection(
  { cellKey, selected, edit, appendLog }:
  { cellKey: string | undefined; selected: CellPlacedReference | null; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [kind, setKind] = useState<MarkerKind>('room');
  const [transform, setTransform] = useState<TransformForm>(emptyTransform);
  const [width, setWidth] = useState('256');
  const [height, setHeight] = useState('256');
  const [half, setHalf] = useState<[string, string, string]>(['512', '512', '512']);
  const [roomA, setRoomA] = useState('');
  const [roomB, setRoomB] = useState('');
  const [multibound, setMultibound] = useState('');
  const [message, setMessage] = useState('');

  const create = async () => {
    const request = buildMarker({ cellKey, kind, transform, width, height, half, roomA, roomB });
    if ('error' in request) { setMessage(request.error); return; }
    const done = await edit(`create ${kind}`, selected?.formKey ?? null, async (c, patch, sessionId) => {
      if (!c.CreateAuthoredReference) throw new Error('Cell bridge not available.');
      const result = JSON.parse(await callCellMethod(c, 'CreateAuthoredReference', [patch, request.value], sessionId)) as AuthoredResult;
      appendLog(`• created ${kind} ${result.reference}`);
      setMessage(`Created ${result.reference}.`);
      return result.reference;
    });
    if (!done) setMessage('');
  };

  const assign = async (target: string | null) => {
    if (!selected) { setMessage('Select a reference first.'); return; }
    if (target !== null && !target) { setMessage('Choose the multibound first.'); return; }
    await edit('set multibound', selected.formKey, async (c, patch, sessionId) => {
      if (!c.ApplyMultibound) throw new Error('Cell bridge not available.');
      const result = JSON.parse(await callCellMethod(c, 'ApplyMultibound', [patch, { multibound: target, references: [selected.formKey] }], sessionId)) as MultiboundResult;
      for (const line of result.skipped) appendLog('! skipped ' + line);
      setMessage(result.changed > 0 ? 'Multibound updated.' : 'Nothing changed.');
      return selected.formKey;
    });
  };

  return (
    <div className="cell-tools-section">
      <h4>Rooms, portals, occlusion and multibounds</h4>
      <div className="cell-tools-row" role="radiogroup" aria-label="Marker kind">
        {KINDS.map(k => (
          <label key={k.id}><input type="radio" name="marker-kind" checked={kind === k.id} onChange={() => { setKind(k.id); setMessage(''); }} /> {k.label}</label>
        ))}
      </div>
      <TransformFields value={transform} onChange={setTransform} selected={selected} />
      {(kind === 'portal' || kind === 'occlusionPlane') && (
        <div className="cell-tools-row">
          <label>Width <input className="cell-tools-number" aria-label="Width" value={width} onChange={e => setWidth(e.target.value)} /></label>
          <label>Height <input className="cell-tools-number" aria-label="Height" value={height} onChange={e => setHeight(e.target.value)} /></label>
        </div>
      )}
      {(kind === 'multibound' || kind === 'occlusionBox') && (
        <div className="cell-tools-row">
          {(['X', 'Y', 'Z'] as const).map((axis, i) => (
            <label key={axis}>Half {axis} <input className="cell-tools-number" aria-label={`Half ${axis}`} value={half[i]}
              onChange={e => setHalf(h => h.map((v, j) => (j === i ? e.target.value : v)) as [string, string, string])} /></label>
          ))}
        </div>
      )}
      {kind === 'portal' && <PortalRooms selected={selected} roomA={roomA} roomB={roomB} onRoomA={setRoomA} onRoomB={setRoomB} />}
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void create()}>Create</button>
      </div>
      <h4>Multibound membership</h4>
      <div className="cell-tools-row">
        <button className="papyrus-copy" disabled={!selected} onClick={() => selected && setMultibound(selected.formKey)}>Use selected as multibound</button>
        <code className="cell-tools-key-value">{multibound || 'none'}</code>
      </div>
      <div className="cell-tools-row">
        <button className="papyrus-copy" disabled={!selected} onClick={() => void assign(multibound)}>Put selected reference in it</button>
        <button className="papyrus-copy" disabled={!selected} onClick={() => void assign(null)}>Clear multibound of selected</button>
      </div>
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
