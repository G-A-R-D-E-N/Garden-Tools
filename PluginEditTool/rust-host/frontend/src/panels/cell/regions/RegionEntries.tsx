import { useState } from 'react';
import { useFo4SchemaVersion } from '../../../core/fo4Schema';
import {
  OBJECT_FLAGS, REGION_ENTRY_TYPES, SOUND_FLAGS, entryForSave, entryProblem, entryTypeLabel, newEntry, newObject, withoutObject,
  type RegionEntry, type RegionObject,
} from './regionModel';

const OBJECT_NUMBERS: { key: keyof RegionObject; label: string }[] = [
  { key: 'density', label: 'Density' }, { key: 'clustering', label: 'Clustering' },
  { key: 'minSlope', label: 'Min slope' }, { key: 'maxSlope', label: 'Max slope' },
  { key: 'radius', label: 'Radius' }, { key: 'radiusWithParent', label: 'Radius wrt parent' },
  { key: 'minHeight', label: 'Min height' }, { key: 'maxHeight', label: 'Max height' },
  { key: 'sink', label: 'Sink' }, { key: 'sinkVariance', label: 'Sink variance' }, { key: 'sizeVariance', label: 'Size variance' },
  { key: 'parentIndex', label: 'Parent index' }, { key: 'flags', label: 'Flags (number)' },
];

function Num({ label, value, onValue, optional = false }: {
  label: string;
  value: number | null;
  onValue: (next: number | null) => void;
  optional?: boolean;
}) {
  return (
    <label className="cell-edit-field">
      <span>{label}</span>
      <input
        type="number"
        step="any"
        key={String(value)}
        defaultValue={value ?? ''}
        onBlur={e => {
          const text = e.currentTarget.value.trim();
          if (text === '') {
            if (optional) onValue(null);
            return;
          }
          const parsed = Number(text);
          if (Number.isFinite(parsed)) onValue(parsed);
        }}
      />
    </label>
  );
}

function Flags({ value, bits, onValue }: { value: number; bits: { bit: number; label: string }[]; onValue: (next: number) => void }) {
  return (
    <span className="region-flags">
      {bits.map(({ bit, label }) => (
        <label key={bit} className="cell-flag">
          <input type="checkbox" checked={(value & bit) !== 0} onChange={e => onValue(e.currentTarget.checked ? value | bit : value & ~bit)} />
          <span>{label}</span>
        </label>
      ))}
    </span>
  );
}

const replace = <T,>(items: T[], index: number, next: T) => items.map((item, i) => (i === index ? next : item));
const without = <T,>(items: T[], index: number) => items.filter((_, i) => i !== index);

function EntryBody({ entry, set }: { entry: RegionEntry; set: (next: RegionEntry) => void }) {
  if (entry.type === 3) {
    return (
      <div className="region-rows">
        {entry.weathers.map((row, i) => (
          <div key={i} className="region-row">
            <label className="cell-edit-field cell-prop-wide"><span>Weather</span>
              <input value={row.weather} placeholder="FormKey" onChange={e => set({ ...entry, weathers: replace(entry.weathers, i, { ...row, weather: e.target.value }) })} />
            </label>
            <Num label="Chance" value={row.chance} onValue={v => set({ ...entry, weathers: replace(entry.weathers, i, { ...row, chance: Math.max(0, Math.round(v ?? 0)) }) })} />
            <label className="cell-edit-field cell-prop-wide"><span>Global</span>
              <input value={row.global ?? ''} placeholder="FormKey or empty" onChange={e => set({ ...entry, weathers: replace(entry.weathers, i, { ...row, global: e.target.value }) })} />
            </label>
            <button type="button" onClick={() => set({ ...entry, weathers: without(entry.weathers, i) })}>Remove</button>
          </div>
        ))}
        <button type="button" onClick={() => set({ ...entry, weathers: [...entry.weathers, { weather: '', chance: 100, global: null }] })}>Add weather</button>
      </div>
    );
  }
  if (entry.type === 7) {
    return (
      <div className="region-rows">
        <label className="cell-edit-field cell-prop-wide"><span>Music</span>
          <input value={entry.music ?? ''} placeholder="MUSC FormKey or empty" onChange={e => set({ ...entry, music: e.target.value })} />
        </label>
        {entry.sounds.map((row, i) => (
          <div key={i} className="region-row">
            <label className="cell-edit-field cell-prop-wide"><span>Sound</span>
              <input value={row.sound ?? ''} placeholder="SNDR or SOUN FormKey" onChange={e => set({ ...entry, sounds: replace(entry.sounds, i, { ...row, sound: e.target.value }) })} />
            </label>
            <Num label="Chance" value={row.chance} onValue={v => set({ ...entry, sounds: replace(entry.sounds, i, { ...row, chance: v ?? 0 }) })} />
            <Flags value={row.flags} bits={SOUND_FLAGS} onValue={flags => set({ ...entry, sounds: replace(entry.sounds, i, { ...row, flags }) })} />
            <button type="button" onClick={() => set({ ...entry, sounds: without(entry.sounds, i) })}>Remove</button>
          </div>
        ))}
        <button type="button" onClick={() => set({ ...entry, sounds: [...entry.sounds, { sound: '', flags: 0, chance: 1 }] })}>Add sound</button>
      </div>
    );
  }
  if (entry.type === 4) {
    if (entry.mapName && 'stringId' in entry.mapName) {
      return <div className="region-note">{`Map name is localized string ID ${entry.mapName.stringId}; it can only be saved into a localized patch as an ID, so a non-localized patch gets the English text.`}</div>;
    }
    return (
      <label className="cell-edit-field cell-prop-wide"><span>Map name</span>
        <input value={entry.mapName?.text ?? ''} onChange={e => set({ ...entry, mapName: e.target.value ? { text: e.target.value } : null })} />
      </label>
    );
  }
  if (entry.type === 6) {
    return (
      <div className="region-rows">
        {entry.grasses.map((grass, i) => (
          <div key={i} className="region-row">
            <label className="cell-edit-field cell-prop-wide"><span>Grass</span>
              <input value={grass} placeholder="GRAS FormKey" onChange={e => set({ ...entry, grasses: replace(entry.grasses, i, e.target.value) })} />
            </label>
            <button type="button" onClick={() => set({ ...entry, grasses: without(entry.grasses, i) })}>Remove</button>
          </div>
        ))}
        <button type="button" onClick={() => set({ ...entry, grasses: [...entry.grasses, ''] })}>Add grass</button>
      </div>
    );
  }
  if (entry.type === 2) {
    return (
      <div className="region-rows">
        {entry.objects.map((row, i) => (
          <div key={i} className="region-object">
            <label className="cell-edit-field cell-prop-wide"><span>Object</span>
              <input value={row.object} placeholder="TREE, FLOR, STAT, LTEX, MSTT or SCOL FormKey" onChange={e => set({ ...entry, objects: replace(entry.objects, i, { ...row, object: e.target.value }) })} />
            </label>
            {OBJECT_NUMBERS.map(({ key, label }) => (
              <Num key={key} label={label} value={row[key] as number}
                onValue={v => set({ ...entry, objects: replace(entry.objects, i, { ...row, [key]: v ?? 0 }) })} />
            ))}
            <Flags value={row.flags} bits={OBJECT_FLAGS} onValue={flags => set({ ...entry, objects: replace(entry.objects, i, { ...row, flags }) })} />
            <button type="button" onClick={() => set({ ...entry, objects: withoutObject(entry.objects, i) })}>Remove</button>
          </div>
        ))}
        <button type="button" onClick={() => set({ ...entry, objects: [...entry.objects, newObject()] })}>Add object</button>
      </div>
    );
  }
  return <div className="region-note">Land entries carry only the header values.</div>;
}

export default function RegionEntries({ entries, onSave }: {
  entries: RegionEntry[];
  onSave: (entries: RegionEntry[]) => Promise<string | null>;
}) {
  useFo4SchemaVersion();
  const [draft, setDraft] = useState(entries);
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [addType, setAddType] = useState(3);
  const used = new Set(draft.map(entry => entry.type));
  const free = REGION_ENTRY_TYPES.filter(t => !used.has(t.type));
  const dirty = JSON.stringify(draft) !== JSON.stringify(entries);
  const effectiveAdd = free.some(t => t.type === addType) ? addType : free[0]?.type;

  const save = async () => {
    const problem = draft.map(entryProblem).find(Boolean);
    if (problem) {
      setError(problem);
      return;
    }
    setBusy(true);
    try {
      setError(await onSave(draft.map(entryForSave)));
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="region-entries">
      <div className="cell-layers-head"><span>Data entries</span></div>
      {draft.length === 0 && <div className="region-note">This region has no data entries.</div>}
      {draft.map((entry, index) => (
        <fieldset key={entry.type} className="region-entry">
          <legend>{entryTypeLabel(entry.type)}</legend>
          <div className="region-row">
            <label className="cell-flag"><input type="checkbox" checked={entry.override !== 0} onChange={e => setDraft(replace(draft, index, { ...entry, override: e.currentTarget.checked ? 1 : 0 }))} /><span>Override</span></label>
            <Num label="Priority" value={entry.priority} onValue={v => setDraft(replace(draft, index, { ...entry, priority: Math.min(255, Math.max(0, Math.round(v ?? 0))) }))} />
            <Num label="LOD display distance multiplier" value={entry.lodMultiplier} optional onValue={v => setDraft(replace(draft, index, { ...entry, lodMultiplier: v }))} />
            <Num label="Occlusion accuracy distance" value={entry.occlusion} optional onValue={v => setDraft(replace(draft, index, { ...entry, occlusion: v }))} />
            <button type="button" onClick={() => setDraft(without(draft, index))}>Remove entry</button>
          </div>
          <EntryBody entry={entry} set={next => setDraft(replace(draft, index, next))} />
        </fieldset>
      ))}
      <div className="region-row">
        {free.length > 0 && (
          <>
            <select aria-label="New entry type" value={effectiveAdd} onChange={e => setAddType(Number(e.target.value))}>
              {free.map(t => <option key={t.type} value={t.type}>{t.label}</option>)}
            </select>
            <button type="button" onClick={() => effectiveAdd !== undefined && setDraft([...draft, newEntry(effectiveAdd)])}>Add entry</button>
          </>
        )}
        <button type="button" disabled={!dirty || busy} onClick={() => void save()}>Save entries</button>
      </div>
      {error && <div className="papyrus-warn">{error}</div>}
    </div>
  );
}
