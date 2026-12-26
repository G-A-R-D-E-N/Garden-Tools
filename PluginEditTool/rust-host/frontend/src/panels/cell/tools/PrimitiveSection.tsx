import { useState } from 'react';
import type { AuthoredRequest, AuthoredResult, CellFieldSub, CellPlacedReference } from '../../../core/backend';
import { parsePlaceResult, placementsJson } from '../../../assetBrowser/placement/baseObjects';
import type { EditRunner } from './BatchSection';
import KeyField from './KeyField';
import TransformFields from './TransformFields';
import {
  PRIMITIVE_TYPES, buildSpline, emptySplineForm, emptyTransform, hexToColor, parseSize, parseTransform, type SplineForm, type SplinePoint,
  type TransformForm,
} from './authoredRequest';
import { callCellMethod } from '../patch/cellPatchTarget';

export default function PrimitiveSection(
  { cellKey, selected, edit, appendLog }:
  { cellKey: string | undefined; selected: CellPlacedReference | null; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [type, setType] = useState<number>(1);
  const [base, setBase] = useState('');
  const [transform, setTransform] = useState<TransformForm>(emptyTransform);
  const [size, setSize] = useState<[string, string, string]>(['128', '128', '128']);
  const [color, setColor] = useState('#ff8000');
  const [message, setMessage] = useState('');

  const create = async () => {
    if (!cellKey) { setMessage('Load a cell first.'); return; }
    const at = parseTransform(transform);
    if ('error' in at) { setMessage(at.error); return; }
    const extent = parseSize(size, true);
    if ('error' in extent) { setMessage(extent.error); return; }
    const request: AuthoredRequest = {
      cell: cellKey, kind: 'primitive', transform: at.value, size: extent.value, color: hexToColor(color), primitiveType: type,
      ...(base ? { base } : {}),
    };
    await edit('create primitive', selected?.formKey ?? null, async (c, patch, sessionId) => {
      if (!c.CreateAuthoredReference) throw new Error('Cell bridge not available.');
      const result = JSON.parse(await callCellMethod(c, 'CreateAuthoredReference', [patch, request], sessionId)) as AuthoredResult;
      appendLog(`• created primitive ${result.reference} on ${result.base}`);
      setMessage(`Created ${result.reference}.`);
      return result.reference;
    });
  };

  return (
    <div className="cell-tools-section">
      <h4>Primitives</h4>
      <div className="cell-tools-row" role="radiogroup" aria-label="Primitive shape">
        {PRIMITIVE_TYPES.map(t => (
          <label key={t.id}><input type="radio" name="primitive-type" checked={type === t.id} onChange={() => setType(t.id)} /> {t.label}</label>
        ))}
      </div>
      <KeyField label="Base (ACTI)" value={base} refTypes="ACTI" onChange={setBase} />
      <span className="cell-tools-note">leave empty for DefaultEmptyTrigger</span>
      <TransformFields value={transform} onChange={setTransform} selected={selected} />
      <div className="cell-tools-row">
        {(['X', 'Y', 'Z'] as const).map((axis, i) => (
          <label key={axis}>Half {axis} <input className="cell-tools-number" aria-label={`Primitive half ${axis}`} value={size[i]}
            onChange={e => setSize(s => s.map((v, j) => (j === i ? e.target.value : v)) as [string, string, string])} /></label>
        ))}
        <label>Colour <input type="color" aria-label="Primitive colour" value={color} onChange={e => setColor(e.target.value)} /></label>
      </div>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void create()}>Create primitive</button>
      </div>
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}

type SplineEnd = { point: SplinePoint; key: string };

const endOf = (ref: CellPlacedReference): SplineEnd => ({ point: { ...ref.position }, key: ref.formKey });

const pointText = (p: SplinePoint | null) => (p ? `${Math.round(p.x)}, ${Math.round(p.y)}, ${Math.round(p.z)}` : 'none');

export function SplineSection(
  { cellKey, selected, edit, appendLog }:
  { cellKey: string | undefined; selected: CellPlacedReference | null; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [base, setBase] = useState('');
  const [start, setStart] = useState<SplineEnd | null>(null);
  const [end, setEnd] = useState<SplineEnd | null>(null);
  const [form, setForm] = useState<SplineForm>(emptySplineForm);
  const [message, setMessage] = useState('');

  const create = async () => {
    if (!cellKey) { setMessage('Load a cell first.'); return; }
    const request = buildSpline(start?.point ?? null, end?.point ?? null, base, form);
    if ('error' in request) { setMessage(request.error); return; }
    const { transform, fields } = request.value;
    const cell: string = cellKey;
    const ends = [start?.key, end?.key].filter((k): k is string => !!k);
    const splineConnections = ends.map((k): CellFieldSub => ['XPLK', k, 0]);
    const done = await edit('create spline', null, async (c, patch, sessionId) => {
      const placed = parsePlaceResult(await callCellMethod(c, 'PlaceReferences', [patch, cell, placementsJson([{ baseFormKey: base, transform }]), {}], sessionId));
      if (!placed.ok) throw new Error(placed.error);
      const key = placed.reply.created[0];
      if (!key) throw new Error('The spline reference was not created.');
      const reply = await callCellMethod(c, 'EditPlacedReference', [key, patch, { fields: { ...fields, splineConnections } }], sessionId);
      if (/^\s*\{\s*"error"/.test(reply)) throw new Error(reply);
      appendLog(`• created spline ${key}`);
      setMessage(`Created ${key}.`);
      return key;
    });
    if (!done) setMessage('');
  };

  return (
    <div className="cell-tools-section">
      <h4>Bendable splines</h4>
      <KeyField label="Base (BNDS)" value={base} refTypes="BNDS" onChange={setBase} />
      <div className="cell-tools-row">
        <button className="papyrus-copy" disabled={!selected} onClick={() => selected && setStart(endOf(selected))}>Use selected as start</button>
        <code className="cell-tools-key-value">{pointText(start?.point ?? null)}</code>
        <button className="papyrus-copy" disabled={!selected} onClick={() => selected && setEnd(endOf(selected))}>Use selected as end</button>
        <code className="cell-tools-key-value">{pointText(end?.point ?? null)}</code>
      </div>
      <div className="cell-tools-row">
        <label>Slack <input className="cell-tools-number" aria-label="Spline slack" value={form.slack}
          onChange={e => setForm(f => ({ ...f, slack: e.target.value }))} /></label>
        <label>Thickness <input className="cell-tools-number" aria-label="Spline thickness" value={form.thickness}
          onChange={e => setForm(f => ({ ...f, thickness: e.target.value }))} /></label>
        <label><input type="checkbox" checked={form.wind} onChange={e => setForm(f => ({ ...f, wind: e.target.checked }))} /> Wind detached end</label>
      </div>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void create()}>Create spline</button>
      </div>
      <span className="cell-tools-note">the spline is linked to both end references; moving an end later moves and stretches the spline</span>
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
