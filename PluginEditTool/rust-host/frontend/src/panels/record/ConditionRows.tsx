import { ArrowDown, ArrowUp, Trash2 } from 'lucide-react';
import type { ConditionDto } from '../../core/backend';
import type { ParamSlot, PickTarget } from './useConditions';

const OPERATORS = ['==', '!=', '>', '>=', '<', '<='];
// GetVATSValue selectors whose second parameter is a form.
const takesForm = (selector: unknown) => [0, 1, 2, 3, 9, 10].includes(Number(selector ?? 0));

export interface RowActions {
  patch: (i: number, change: Partial<ConditionDto>) => void;
  move: (i: number, delta: number) => void;
  remove: (i: number) => void;
  setPick: (target: PickTarget) => void;
}

interface Lookups {
  shownFunctions: string[];
  runOns: string[];
  paramTable: Record<string, ParamSlot[]>;
  shown: (v: unknown) => string;
}

interface ParamProps {
  r: ConditionDto; index: number; slot: ParamSlot; name: 'param1' | 'param2';
  shown: (v: unknown) => string; actions: RowActions;
}

function ParamField({ r, index, slot, name, shown, actions }: ParamProps) {
  const { patch, setPick } = actions;
  const formSelector = name === 'param2' && r.function === 'GetVATSValue' && takesForm(r.param1);
  const numeric = slot.kind === 'number' && !formSelector;
  return (
    <label className="ce-field">
      <span>{slot.label}</span>
      {slot.kind === 'record' ? (
        <button className="ce-ref" onClick={() => setPick({ index, key: name, types: slot.types })}
          title={String(r[name] ?? '')}>
          {r[name] ? shown(r[name]) : 'pick a record…'}
        </button>
      ) : (
        <input
          type={numeric ? 'number' : 'text'}
          value={String(r[name] ?? '')}
          onChange={e => {
            const value = numeric ? Number(e.target.value) : e.target.value;
            // A form key left behind a numeric selector would be saved and never remapped.
            // An emptied selector reads as 0, so it must not drop a numeric operand.
            const stale = name === 'param1' && r.function === 'GetVATSValue'
              && (typeof r.param2 === 'string' ? !takesForm(value) : e.target.value !== '' && takesForm(value));
            patch(index, { [name]: value, ...(stale && { param2: undefined }) } as Partial<ConditionDto>);
          }}
        />
      )}
    </label>
  );
}

interface RowProps { r: ConditionDto; i: number; count: number; lookups: Lookups; actions: RowActions }

function ConditionLine({ r, i, count, lookups, actions }: RowProps) {
  const { shownFunctions, shown } = lookups;
  const { patch, move, remove, setPick } = actions;
  const usesGlobal = r.compareGlobal !== undefined;
  return (
    <div className="ce-line">
      <span className="ce-index">{i + 1}</span>

      <select className="ce-fn" value={r.function} disabled={!!r._native}
        title={r._native ? 'Replace the row to change its function' : undefined}
        onChange={e => patch(i, { function: e.target.value })}>
        {(shownFunctions.includes(r.function) ? shownFunctions : [r.function, ...shownFunctions])
          .map(f => <option key={f} value={f}>{f}</option>)}
      </select>

      <select className="ce-op" value={r.operator} onChange={e => patch(i, { operator: e.target.value })}>
        {(OPERATORS.includes(r.operator) ? OPERATORS : [r.operator, ...OPERATORS])
          .map(o => <option key={o} value={o}>{o}</option>)}
      </select>

      {usesGlobal ? (
        <button className="ce-ref ce-cmp" onClick={() => setPick({ index: i, key: 'compareGlobal', types: 'Global' })}>
          {r.compareGlobal ? shown(r.compareGlobal) : 'pick a global…'}
        </button>
      ) : (
        <input className="ce-cmp" type="number" step="any" value={r.value ?? 0}
          onChange={e => patch(i, { value: Number(e.target.value) })} />
      )}

      <button className="ce-toggle"
        title={usesGlobal ? 'Compare against a number instead' : 'Compare against a global variable instead'}
        onClick={() => patch(i, usesGlobal
          ? { compareGlobal: undefined, value: r.value ?? 1 }
          : { compareGlobal: '', value: undefined })}>
        {usesGlobal ? 'global' : 'number'}
      </button>

      <span className="ce-grow" />
      <button className="ce-icon" title="Move up" disabled={i === 0}
        onClick={() => move(i, -1)}><ArrowUp size={13} /></button>
      <button className="ce-icon" title="Move down" disabled={i === count - 1}
        onClick={() => move(i, 1)}><ArrowDown size={13} /></button>
      <button className="ce-icon ce-danger" title="Remove"
        onClick={() => remove(i)}><Trash2 size={13} /></button>
    </div>
  );
}

function ConditionArgs({ r, i, lookups, actions }: RowProps) {
  const { runOns, paramTable, shown } = lookups;
  const { patch, setPick } = actions;
  const slots = paramTable[r.function] ?? [];
  return (
    <>
      {(slots.length > 0 || r.runOn !== 'Subject') && (
        <div className="ce-args">
          {slots[0] && <ParamField r={r} slot={slots[0]} name="param1" shown={shown} actions={actions} index={i} />}
          {slots[1] && <ParamField r={r} slot={slots[1]} name="param2" shown={shown} actions={actions} index={i} />}

          <label className="ce-field">
            <span>Run on</span>
            <select value={r.runOn ?? 'Subject'} onChange={e => patch(i, { runOn: e.target.value })}>
              {(runOns.length ? runOns : ['Subject']).map(o => <option key={o} value={o}>{o}</option>)}
            </select>
          </label>

          {r.runOn === 'Reference' && (
            <label className="ce-field">
              <span>Reference</span>
              <button className="ce-ref"
                onClick={() => setPick({ index: i, key: 'reference', types: 'PlacedObject,PlacedNpc' })}>
                {r.reference ? shown(r.reference) : 'pick a reference…'}
              </button>
            </label>
          )}
        </div>
      )}

      {slots.length === 0 && (r.runOn ?? 'Subject') === 'Subject' && (
        <div className="ce-args ce-args-empty">
          <span>Takes no parameters.</span>
          <button className="ce-linkish" onClick={() => patch(i, { runOn: 'Reference' })}>
            run it on a reference instead
          </button>
        </div>
      )}
    </>
  );
}

interface ListProps { rows: ConditionDto[] | null; loadFailed: boolean; lookups: Lookups; actions: RowActions }

export default function ConditionList({ rows, loadFailed, lookups, actions }: ListProps) {
  if (loadFailed) return <div className="ce-note">Conditions could not be loaded.</div>;
  if (rows === null) return <div className="ce-note">Reading…</div>;
  if (rows.length === 0) return <div className="ce-note">No conditions. An empty list means the record always applies.</div>;
  return rows.map((r, i) => (
    <div className="ce-row" key={i}>
      <ConditionLine r={r} i={i} count={rows.length} lookups={lookups} actions={actions} />
      <ConditionArgs r={r} i={i} count={rows.length} lookups={lookups} actions={actions} />
    </div>
  ));
}
