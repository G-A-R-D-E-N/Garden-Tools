import { useEffect, useState } from 'react';
import { useReadOnly } from '../readOnlyContext';
import CountedRows from '../record/CountedRows';
import { FieldRows } from '../record/RecordForm';
import { fieldOf, listOf, prettyLabel, type Field, type Hints } from '../record/recordModel';
import type { RecordEditor } from '../record/useRecordEditor';
import { SUN_TIMES, clockOf, moonsOf, moonsValue, storedOf } from './environmentData';

export function WeatherList({ editor }: { editor: RecordEditor }) {
  const snap = editor.snap!;
  const chances = listOf(snap, 'WeatherChance').map(field => Number(field.value) || 0);
  const total = chances.reduce((sum, value) => sum + value, 0);
  const footer = chances.length > 0 && (
    total === 100
      ? <span className="rec-muted">Chances add up to 100.</span>
      : <p className="rec-warning">Chances add up to {total}, not 100. The game still works, but each chance is then a share of {total}.</p>
  );
  return (
    <CountedRows editor={editor} list="WeatherTypes" subrecord="WLST" seeded noun="Weather" footer={footer}
      columns={[
        { base: 'Weather', label: 'Weather' },
        { base: 'WeatherChance', label: 'Chance' },
        { base: 'WeatherGlobal', label: 'Global' },
      ]} />
  );
}

function TimeControl({ field, title, disabled, onSet }: { field: Field; title: string; disabled: boolean; onSet: (value: string) => void }) {
  const [draft, setDraft] = useState(clockOf(field.value));
  useEffect(() => { void Promise.resolve().then(() => setDraft(clockOf(field.value))); }, [field.value]);
  const commit = () => {
    const stored = storedOf(draft);
    if (stored === null) setDraft(clockOf(field.value));
    else if (stored !== field.value) onSet(stored);
  };
  return (
    <input className="rec-input" type="time" step={600} aria-label={title} value={draft} disabled={disabled}
      onChange={e => setDraft(e.target.value)} onBlur={commit}
      onKeyDown={e => { if (e.key === 'Enter') { e.preventDefault(); commit(); } }} />
  );
}

function Moons({ field, disabled, onSet }: { field: Field; disabled: boolean; onSet: (value: string) => void }) {
  const moons = moonsOf(field.value);
  const [phase, setPhase] = useState(String(moons.phase));
  useEffect(() => { void Promise.resolve().then(() => setPhase(String(moonsOf(field.value).phase))); }, [field.value]);
  const write = (next: number, masser: boolean, secunda: boolean) => {
    const value = moonsValue(next, masser, secunda);
    if (value !== field.value) onSet(value);
    else setPhase(String(moons.phase));
  };
  return (
    <span className="rec-table-row">
      <input className="rec-input" type="number" min={0} max={63} aria-label="Moon phase length (days)" value={phase} disabled={disabled}
        onChange={e => setPhase(e.target.value)} onBlur={() => write(Number(phase) || 0, moons.masser, moons.secunda)} />
      <label><input type="checkbox" checked={moons.masser} disabled={disabled}
        onChange={e => write(moons.phase, e.target.checked, moons.secunda)} /> Masser</label>
      <label><input type="checkbox" checked={moons.secunda} disabled={disabled}
        onChange={e => write(moons.phase, moons.masser, e.target.checked)} /> Secunda</label>
    </span>
  );
}

export function SunAndMoons({ editor, hints }: { editor: RecordEditor; hints: Hints }) {
  const readOnly = useReadOnly();
  const snap = editor.snap!;
  const set = (field: Field, label: string) => (value: string) => void editor.setField(field.path, value, label);
  const moons = fieldOf(snap, 'MoonsPhaseLength');
  return (
    <>
      <FieldRows editor={editor} bases={['SunTexture', 'SunGlareTexture', 'Volatility']} hints={hints} />
      <div className="rec-rows">
        {SUN_TIMES.map(base => {
          const field = fieldOf(snap, base);
          if (!field) return null;
          const title = prettyLabel(base);
          return (
            <div key={base} className="rec-row"><span className="rec-label">{title}</span>
              <TimeControl field={field} title={title} disabled={readOnly || !field.editable} onSet={set(field, title)} />
            </div>);
        })}
        {moons && (
          <div className="rec-row"><span className="rec-label">Moons</span>
            <Moons field={moons} disabled={readOnly || !moons.editable} onSet={set(moons, 'Moons')} />
          </div>)}
      </div>
      <span className="rec-muted">Times are kept in steps of ten minutes.</span>
    </>
  );
}
