import { useEffect, useMemo, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import { X, Plus, Search } from 'lucide-react';
import type { ConditionDto } from '../../core/backend';
import RecordPicker from './RecordPicker';
import './ConditionsEditor.css';
import { errorText } from '../../core/errors';
import ConditionList from './ConditionRows';
import { back, useConditions, type PickTarget } from './useConditions';

const BLANK: ConditionDto = { function: 'GetItemCount', operator: '==', value: 1, runOn: 'Subject' };

export interface ConditionsDraft { rows: ConditionDto[]; onApply: (rows: ConditionDto[]) => void }

function unsetGlobalError(rows: ConditionDto[]) {
  const unset = rows.findIndex(r => r.compareGlobal !== undefined && !String(r.compareGlobal).trim());
  if (unset < 0) return '';
  return `Condition ${unset + 1} compares against a global but none is picked. `
    + 'Choose one, or switch it back to comparing against a number -- saving as-is would quietly '
    + 'turn it into a numeric comparison against 1.';
}

function useRowEdits(setRows: Dispatch<SetStateAction<ConditionDto[] | null>>) {
  const patch = (i: number, change: Partial<ConditionDto>) =>
    setRows(rs => (rs ?? []).map((r, ri) => (ri === i ? {
      ...r, ...change,
      ...(change.runOn && change.runOn !== 'Reference' ? { reference: undefined } : {}),
      ...(r._native ? { _edited: [...new Set([...(r._edited ?? []), ...Object.keys(change)])] } : {}),
    } : r)));

  const move = (i: number, delta: number) =>
    setRows(rs => {
      if (!rs) return rs;
      const j = i + delta;
      if (j < 0 || j >= rs.length) return rs;
      const next = [...rs];
      [next[i], next[j]] = [next[j], next[i]];
      return next;
    });

  const remove = (i: number) => setRows(rs => (rs ?? []).filter((_, ri) => ri !== i));
  const add = () => setRows(rs => [...(rs ?? []), { ...BLANK }]);

  return { patch, move, remove, add };
}

function ConditionPicker({ pick, onPick, onClose }: { pick: PickTarget; onPick: (formKey: string) => void; onClose: () => void }) {
  return (
    <RecordPicker
      title={pick.key}
      refType={pick.types.split(',')[0] || null}
      refTypes={pick.types || null}
      onPick={onPick}
      onClose={onClose}
    />
  );
}

export default function ConditionsEditor(
  { plugin, record = '', path = 'Conditions', label, onClose, onSaved, draft }:
  { plugin: string; record?: string; path?: string; label: string;
    onClose: () => void; onSaved?: (msg: string) => void; draft?: ConditionsDraft }
) {
  const { rows, setRows, functions, runOns, paramTable, labels, error, setError, loadFailed } =
    useConditions(plugin, record, path, draft?.rows);
  const [saving, setSaving] = useState(false);
  const [pick, setPick] = useState<PickTarget | null>(null);
  const [fnFilter, setFnFilter] = useState('');
  const mountedRef = useRef(true);

  useEffect(() => {
    mountedRef.current = true;
    return () => { mountedRef.current = false; };
  }, []);

  const shownFunctions = useMemo(() => {
    const q = fnFilter.trim().toLowerCase();
    return q ? functions.filter(f => f.toLowerCase().includes(q)) : functions;
  }, [functions, fnFilter]);

  const { patch, move, remove, add } = useRowEdits(setRows);

  const save = async () => {
    const b = back();
    if (!rows || loadFailed || (!b && !draft)) return;

    const unset = unsetGlobalError(rows);
    if (unset) {
      setError(unset);
      return;
    }

    if (draft) {
      draft.onApply(rows);
      onClose();
      return;
    }
    if (!b) return;
    setError('');
    setSaving(true);
    try {
      const result = await b.SetConditionsAt(plugin, record, path, JSON.stringify(rows));
      if (!mountedRef.current) return;
      onSaved?.(result);
      onClose();
    } catch (e) {
      if (!mountedRef.current) return;
      setError('Save failed: ' + errorText(e));
      setSaving(false);
    }
  };

  const shown = (v: unknown) => {
    const s = String(v ?? '');
    return labels[s] ?? s;
  };

  const actions = { patch, move, remove, setPick };

  return (
    <div className="ce-overlay" onClick={onClose}>
      <div className="ce-modal" onClick={e => e.stopPropagation()}>
        <div className="ce-header">
          <div className="ce-title">
            <span className="ce-title-main">Conditions</span>
            <span className="ce-title-sub">{label} · {plugin}{path === 'Conditions' ? '' : ` · ${path}`}</span>
          </div>
          <button className="ce-icon" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {error && <div className="ce-error">{error}</div>}

        <div className="ce-search">
          <Search size={13} />
          <input value={fnFilter} onChange={e => setFnFilter(e.target.value)}
            placeholder="Filter the function list…" />
        </div>

        <div className="ce-rows">
          <ConditionList rows={rows} loadFailed={loadFailed}
            lookups={{ shownFunctions, runOns, paramTable, shown }} actions={actions} />
        </div>

        <div className="ce-footer">
          <button disabled={rows === null || loadFailed} onClick={add}>
            <Plus size={13} /> Add condition
          </button>
          <span className="ce-grow" />
          <button onClick={onClose}>Cancel</button>
          <button className="ce-primary" disabled={rows === null || loadFailed || saving} onClick={save}>
            {saving ? 'Saving…' : 'Save'}
          </button>
        </div>
      </div>

      {pick && (
        <ConditionPicker pick={pick}
          onPick={fk => { patch(pick.index, { [pick.key]: fk } as Partial<ConditionDto>); setPick(null); }}
          onClose={() => setPick(null)} />
      )}
    </div>
  );
}
