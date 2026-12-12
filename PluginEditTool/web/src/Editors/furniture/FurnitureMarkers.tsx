import { useMemo } from 'react';
import OrbitPreview from '../../assetBrowser/preview/OrbitPreview';
import type { Backend } from '../../core/backend';
import { useReadOnly } from '../readOnlyContext';
import { FieldControl } from '../record/FieldControls';
import { fieldOf, type Snapshot } from '../record/recordModel';
import type { RecordEditor } from '../record/useRecordEditor';
import { ENTRY_TYPE_FLAGS, MAX_MARKERS, markersOf, markersPayload, planOf, toggledBit, type FurnitureMarker, type MarkerSet } from './furnitureData';

const PLAN_SIZE = 220;

function entryRowChanges(snap: Snapshot, origin: number[]): { remove: number[]; renumber: [string, number][] } {
  const remove: number[] = [];
  const renumber: [string, number][] = [];
  for (let row = (snap.counts.get('MarkerIndex') ?? 0) - 1; row >= 0; row--) {
    const field = fieldOf(snap, 'MarkerIndex', row);
    if (!field) continue;
    const before = Number(field.value);
    const after = origin.indexOf(before);
    if (after < 0) remove.push(row);
    else if (after !== before) renumber.push([field.path, after]);
  }
  return { remove, renumber };
}

async function rewriteMarkers(b: Backend, editor: RecordEditor, set: MarkerSet, next: FurnitureMarker[], origin: number[]) {
  await b.SetFurnitureMarkers(editor.plugin, editor.formKey, markersPayload(set, next));
  const rows = entryRowChanges(editor.snap!, origin);
  let entryRowsFailed = false;
  try {
    for (const [path, index] of rows.renumber) await b.SetField(editor.plugin, editor.formKey, path, String(index));
    for (const row of rows.remove) await b.RemoveElement(editor.plugin, editor.formKey, `FURN\\Markers[${row}]`);
  } catch {
    entryRowsFailed = true;
  }
  const lost: number[] = [];
  for (let at = 0; at < next.length; at++) {
    if (next[at].keyword === '') continue;
    try {
      await b.SetField(editor.plugin, editor.formKey, `FURN\\MarkerKeyword${set.suffix}[${at}]`, next[at].keyword);
    } catch {
      lost.push(at + 1);
    }
  }
  const problems: string[] = [];
  if (entryRowsFailed) problems.push('its disabled entry point rows could not all be moved with it, so check them under Disabled entry points');
  if (lost.length > 0) problems.push(`the keyword of marker ${lost.join(', ')} could not be put back, so set it again in its row`);
  if (problems.length > 0) throw new Error(`The markers were changed, but ${problems.join(', and ')}.`);
}

function MarkerPlan({ markers }: { markers: FurnitureMarker[] }) {
  const { points, reach } = planOf(markers, PLAN_SIZE);
  const half = PLAN_SIZE / 2;
  return (
    <figure className="furn-plan">
      <svg width={PLAN_SIZE} height={PLAN_SIZE} viewBox={`0 0 ${PLAN_SIZE} ${PLAN_SIZE}`} role="img"
        aria-label={`Markers seen from above: ${markers.length} marker${markers.length === 1 ? '' : 's'}, ${markers.filter(m => m.enabled).length} turned on`}>
        <line className="furn-plan-axis" x1={0} y1={half} x2={PLAN_SIZE} y2={half} />
        <line className="furn-plan-axis" x1={half} y1={0} x2={half} y2={PLAN_SIZE} />
        <rect className="furn-plan-origin" x={half - 4} y={half - 4} width={8} height={8} />
        {points.map(p => (
          <g key={p.index} className={p.enabled ? 'furn-plan-marker' : 'furn-plan-marker furn-plan-off'}>
            <line x1={p.x} y1={p.y} x2={p.tipX} y2={p.tipY} />
            <circle cx={p.x} cy={p.y} r={7} />
            <text x={p.x} y={p.y + 3.5} textAnchor="middle">{p.index + 1}</text>
          </g>
        ))}
      </svg>
      <figcaption className="rec-muted">Seen from above, +Y up the page, {Math.round(reach)} units from the centre to each edge. The short line shows which way the actor faces.</figcaption>
    </figure>
  );
}

function MarkerModel({ modelPath, markers }: { modelPath: string; markers: FurnitureMarker[] }) {
  const pins = useMemo(() => markers.map(m => ({ x: m.offsetX, y: m.offsetY, z: m.offsetZ, rotation: m.rotationZ, on: m.enabled })), [markers]);
  return (
    <figure className="furn-model" aria-label="Markers on the model">
      <OrbitPreview modelPath={modelPath} markers={pins} />
      <figcaption className="rec-muted">Drag to turn the model. Blue pins are turned on, grey pins are off, and each cone points the way the actor faces.</figcaption>
    </figure>
  );
}

export default function FurnitureMarkers({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const snap = editor.snap!;
  const set = markersOf(snap);
  const { markers, suffix } = set;
  const active = fieldOf(snap, 'ActiveMarkers');
  const modelPath = (fieldOf(snap, 'Model')?.value ?? '').trim();
  const locked = readOnly || (active !== undefined && !active.editable);
  const onSet = (path: string, value: string, label: string) => void editor.setField(path, value, label);
  const keep = markers.map((_, index) => index);
  const rewrite = (next: FurnitureMarker[], origin: number[]) => void editor.edit(b => rewriteMarkers(b, editor, set, next, origin), true);
  const toggle = (index: number) =>
    void editor.setField('FURN\\ActiveMarkers', String(toggledBit(Number(active?.value ?? '0'), index)), `Marker ${index + 1} turned on`);
  const move = (index: number, delta: number) => {
    const next = [...markers];
    const origin = [...keep];
    [next[index], next[index + delta]] = [next[index + delta], next[index]];
    [origin[index], origin[index + delta]] = [origin[index + delta], origin[index]];
    rewrite(next, origin);
  };
  const add = () => {
    const last = markers[markers.length - 1];
    rewrite([...markers, { enabled: true, offsetX: last ? last.offsetX + 50 : 0, offsetY: last?.offsetY ?? 0, offsetZ: last?.offsetZ ?? 0,
      rotationZ: last?.rotationZ ?? 0, entryTypes: 1, keyword: '' }], keep);
  };
  const numberFields = [['MarkerOffsetX', 'X'], ['MarkerOffsetY', 'Y'], ['MarkerOffsetZ', 'Z'], ['MarkerRotationZ', 'Rotation (radians)']] as const;
  return (
    <div className="furn-markers">
      <MarkerPlan markers={markers} />
      {modelPath !== '' && <MarkerModel modelPath={modelPath} markers={markers} />}
      <div className="rec-table">
        {markers.length === 0 && <span className="rec-muted">No markers yet, so no actor can use this furniture.</span>}
        {markers.map((marker, index) => {
          const name = `Marker ${index + 1}`;
          const keyword = fieldOf(snap, `MarkerKeyword${suffix}`, index);
          const entry = fieldOf(snap, 'MarkerEntryTypes', index);
          return (
            <div key={index} className="rec-table-row" role="group" aria-label={name}>
              <span className="rec-label">{name}</span>
              <label><input type="checkbox" checked={marker.enabled} disabled={locked || index >= MAX_MARKERS} onChange={() => toggle(index)} /> On</label>
              {numberFields.map(([base, label]) => {
                const field = fieldOf(snap, `${base}${suffix}`, index);
                return field ? (
                  <label key={base}><span className="rec-muted">{label}</span>{' '}
                    <FieldControl field={field} title={`${name} ${label.toLowerCase()}`} readOnly={readOnly} onSet={onSet} />
                  </label>
                ) : null;
              })}
              {entry && (
                <label><span className="rec-muted">Entry from</span>{' '}
                  <FieldControl field={entry} title={`${name} entry types`} hint={{ flags: ENTRY_TYPE_FLAGS }} readOnly={readOnly} onSet={onSet} />
                </label>
              )}
              {keyword && (
                <label><span className="rec-muted">Keyword</span>{' '}
                  <FieldControl field={keyword} title={`${name} keyword`} hint={{ refTypes: 'KYWD' }} readOnly={readOnly} onSet={onSet} />
                </label>
              )}
              <button type="button" className="sidebar-action-btn" disabled={locked || index === 0} aria-label={`Move marker ${index + 1} up`}
                onClick={() => move(index, -1)}>Up</button>
              <button type="button" className="sidebar-action-btn" disabled={locked || index === markers.length - 1} aria-label={`Move marker ${index + 1} down`}
                onClick={() => move(index, 1)}>Down</button>
              <button type="button" className="sidebar-action-btn" disabled={locked} aria-label={`Remove marker ${index + 1}`}
                onClick={() => rewrite(markers.filter((_, at) => at !== index), keep.filter(at => at !== index))}>Remove</button>
            </div>
          );
        })}
        {markers.length >= MAX_MARKERS && <span className="rec-muted">A furniture record holds at most {MAX_MARKERS} markers.</span>}
        <button type="button" className="sidebar-action-btn" disabled={locked || markers.length >= MAX_MARKERS} onClick={add}>Add marker</button>
      </div>
    </div>
  );
}
