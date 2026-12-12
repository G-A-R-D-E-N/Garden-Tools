import { useEffect, useRef, useState } from 'react';
import { parsePlaceResult } from '../../../assetBrowser/placement/baseObjects';
import type { EditRunner } from './BatchSection';
import KeyField from './KeyField';
import type { CellPlacementApi } from '../viewport/CellViewport';
import {
  DEFAULT_PALETTE_SETTINGS, MAX_PALETTE_PLACEMENTS, PALETTE_TYPES, loadPalettes, planPlacements, savePalettes, scatterPoints, strokePoints,
  validateSettings, withPalette, type Palette, type PaletteSettings, type Point3,
} from './objectPalette';

const NUMBER_FIELDS: { key: Exclude<keyof PaletteSettings, 'alignToSlope'>; label: string }[] = [
  { key: 'count', label: 'Count' }, { key: 'radius', label: 'Radius' }, { key: 'spacing', label: 'Spacing' },
  { key: 'scaleMin', label: 'Scale min' }, { key: 'scaleMax', label: 'Scale max' },
  { key: 'yawMin', label: 'Turn min' }, { key: 'yawMax', label: 'Turn max' },
  { key: 'slopeMin', label: 'Slope min' }, { key: 'slopeMax', label: 'Slope max' }, { key: 'sink', label: 'Sink' },
];

function WeightInput({ formKey, weight, onCommit }: { formKey: string; weight: number; onCommit: (weight: number) => void }) {
  const [draft, setDraft] = useState<string | null>(null);
  return (
    <input type="number" min="0" step="any" className="cell-tools-number" aria-label={`Weight of ${formKey}`} value={draft ?? String(weight)}
      onChange={e => {
        setDraft(e.target.value);
        const next = Number(e.target.value);
        if (e.target.value.trim() !== '' && Number.isFinite(next) && next > 0) onCommit(next);
      }}
      onBlur={() => setDraft(null)} />
  );
}

export default function ObjectPaletteSection(
  { cellKey, edit, appendLog, placement }:
  { cellKey: string | undefined; edit: EditRunner; appendLog: (line: string) => void; placement?: { current: CellPlacementApi | null } }
) {
  const [palettes, setPalettes] = useState<Palette[]>(() => loadPalettes());
  const [name, setName] = useState(() => palettes[0]?.name ?? '');
  const [newName, setNewName] = useState('');
  const [fields, setFields] = useState<Record<string, string>>(() =>
    Object.fromEntries(NUMBER_FIELDS.map(f => [f.key, String(DEFAULT_PALETTE_SETTINGS[f.key])])));
  const [align, setAlign] = useState(false);
  const [painting, setPainting] = useState(false);
  const [message, setMessage] = useState('');
  const palette = palettes.find(p => p.name === name) ?? null;

  const store = (next: Palette[]) => { setPalettes(next); savePalettes(next); };
  const update = (entries: Palette['entries']) => { if (palette) store(withPalette(palettes, { ...palette, entries })); };
  const create = () => {
    const trimmed = newName.trim();
    if (!trimmed) { setMessage('Give the palette a name.'); return; }
    if (!palettes.some(p => p.name === trimmed)) store(withPalette(palettes, { name: trimmed, entries: [] }));
    setName(trimmed);
    setNewName('');
    setMessage('');
  };
  const remove = () => {
    const next = palettes.filter(p => p.name !== name);
    store(next);
    setName(next[0]?.name ?? '');
  };

  const settings = (): PaletteSettings | string => {
    const parsed = { ...DEFAULT_PALETTE_SETTINGS, alignToSlope: align };
    for (const f of NUMBER_FIELDS) parsed[f.key] = fields[f.key].trim() === '' ? NaN : Number(fields[f.key]);
    return validateSettings(parsed) ?? parsed;
  };

  const place = async (label: string, points: (s: PaletteSettings) => Point3[], stroke = false) => {
    setMessage('');
    const s = settings();
    if (typeof s === 'string') { setMessage(s); return; }
    if (!cellKey) { setMessage('Load a cell first.'); return; }
    if (!palette || palette.entries.length === 0) { setMessage('Add at least one object to the palette.'); return; }
    const api = placement?.current;
    const spots = points(s);
    const capped = stroke && spots.length >= MAX_PALETTE_PLACEMENTS
      ? ` The stroke stopped at the limit of ${MAX_PALETTE_PLACEMENTS} objects; paint the rest as another stroke.` : '';
    const plan = planPlacements(palette, spots, s, api ? api.groundAt : null, Math.random);
    if (plan.placements.length === 0) {
      setMessage(`Nothing placed: ${plan.skipped} spot${plan.skipped === 1 ? '' : 's'} had no surface within the slope range.${capped}`);
      return;
    }
    const placed = await edit(label, null, async (c, patch) => {
      const reply = parsePlaceResult(await c.PlaceReferences(patch, cellKey, JSON.stringify(plan.placements), {}));
      if (!reply.ok) throw new Error(reply.error);
      appendLog(`• ${label}: placed ${reply.reply.created.length} from palette ${palette.name}`);
      return reply.reply.created[0] ?? null;
    });
    if (!placed) { setMessage(`Nothing placed: the ${label} was not saved. The log says why.`); return; }
    const skipped = plan.skipped ? `, skipped ${plan.skipped} outside the slope range` : '';
    setMessage(`Placed ${plan.placements.length} object${plan.placements.length === 1 ? '' : 's'}${skipped}.${capped}`);
  };

  const scatter = () => {
    const centre = placement?.current?.viewCentre();
    if (!centre) { setMessage('The render window is not ready yet.'); return; }
    void place('palette scatter', s => scatterPoints(centre, s, Math.random));
  };

  const placeRef = useRef(place);
  useEffect(() => { placeRef.current = place; });
  useEffect(() => {
    const api = placement?.current;
    if (!painting || !api) return;
    api.setPaint(stroke => void placeRef.current('palette stroke', s => strokePoints(stroke, s, Math.random), true));
    return () => api.setPaint(null);
  }, [painting, placement]);

  return (
    <div className="cell-tools-section">
      <h4>Object palette</h4>
      <div className="cell-tools-row">
        <label>Palette{' '}
          <select aria-label="Palette" value={name} onChange={e => setName(e.target.value)}>
            {palettes.length === 0 && <option value="">none saved</option>}
            {palettes.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
          </select>
        </label>
        {palette && <button className="papyrus-copy" onClick={remove}>Delete palette</button>}
      </div>
      <div className="cell-tools-row">
        <input aria-label="New palette name" placeholder="New palette name" value={newName} onChange={e => setNewName(e.target.value)} />
        <button className="papyrus-copy" onClick={create}>Save as new palette</button>
      </div>
      {palette && (
        <>
          <ul className="cell-tools-list" aria-label="Palette objects">
            {palette.entries.map((entry, i) => (
              <li key={entry.formKey} className="cell-tools-row">
                <code className="cell-tools-key-value">{entry.formKey}</code>
                <label>Weight <WeightInput formKey={entry.formKey} weight={entry.weight}
                  onCommit={weight => update(palette.entries.map((x, j) => (j === i ? { ...x, weight } : x)))} /></label>
                <button className="papyrus-copy" aria-label={`Remove ${entry.formKey}`}
                  onClick={() => update(palette.entries.filter((_, j) => j !== i))}>Remove</button>
              </li>
            ))}
          </ul>
          {palette.entries.length === 0 && <span className="cell-tools-note">No objects yet.</span>}
          <KeyField label="Add object" value="" refTypes={PALETTE_TYPES}
            onChange={formKey => { if (formKey && !palette.entries.some(e => e.formKey === formKey)) update([...palette.entries, { formKey, weight: 1 }]); }} />
        </>
      )}
      <div className="cell-tools-row">
        {NUMBER_FIELDS.map(f => (
          <label key={f.key}>{f.label} <input className="cell-tools-number" aria-label={`Palette ${f.label.toLowerCase()}`} value={fields[f.key]}
            onChange={e => setFields(v => ({ ...v, [f.key]: e.target.value }))} /></label>
        ))}
        <label><input type="checkbox" checked={align} onChange={e => setAlign(e.target.checked)} /> Align to slope</label>
      </div>
      <span className="cell-tools-note">Turn and slope are in degrees. Spacing is the gap between objects; in a stroke the radius is half the band width.</span>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={scatter}>Scatter at view centre</button>
        <button className="papyrus-copy" aria-pressed={painting}
          onClick={() => (painting || placement?.current ? setPainting(!painting) : setMessage('The render window is not ready yet.'))}>
          {painting ? 'Stop painting' : 'Paint in render window'}
        </button>
      </div>
      {painting && <span className="cell-tools-note">Drag in the render window to paint. Each stroke is one undo step.</span>}
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
