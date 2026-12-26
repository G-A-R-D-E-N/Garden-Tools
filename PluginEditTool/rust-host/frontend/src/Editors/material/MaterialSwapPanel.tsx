import { useCallback, useEffect, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { unavailableReason } from '../../core/unportedMethods';
import { friendlyError } from '../friendlyErrors';
import { useReadOnly } from '../readOnlyContext';
import type { RecordEditor } from '../record/useRecordEditor';
import { draftOf, emptyRow, parseMaterialSwap, rowProblems, sameDraft, swapOf, type SwapDraft, type SwapRow } from './materialSwapData';

const COLUMNS: { key: 'original' | 'replacement' | 'folder' | 'remap'; label: string; placeholder: string }[] = [
  { key: 'original', label: 'Original material', placeholder: 'Props\\Box.BGSM' },
  { key: 'replacement', label: 'Replacement material', placeholder: 'Props\\BoxRust.BGSM' },
  { key: 'remap', label: 'Colour remap index', placeholder: 'Blank keeps the material colour' },
  { key: 'folder', label: 'Folder', placeholder: 'Optional' },
];

export default function MaterialSwapPanel({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const [saved, setSaved] = useState<SwapDraft | null>(null);
  const [draft, setDraft] = useState<SwapDraft | null>(null);
  const [error, setError] = useState('');
  const [saving, setSaving] = useState(false);
  const { plugin, formKey } = editor;

  const load = useCallback(async () => {
    const b = getBackend();
    if (!b?.GetMaterialSwap) { setError(unavailableReason('backend', 'GetMaterialSwap') ?? 'This version cannot read material swaps.'); return; }
    try {
      const next = draftOf(parseMaterialSwap(await b.GetMaterialSwap(plugin, formKey)));
      setSaved(next);
      setDraft(next);
      setError('');
    } catch (e) {
      setError(friendlyError(errorText(e)).text);
    }
  }, [plugin, formKey]);

  useEffect(() => { void Promise.resolve().then(load); }, [load]);

  if (draft === null || saved === null) {
    return error ? <p className="rec-error" role="alert">{error}</p> : <p className="rec-muted">Reading the material swap…</p>;
  }

  const locked = readOnly || saving;
  const problems = rowProblems(draft);
  const dirty = !sameDraft(draft, saved);
  const setRow = (index: number, change: Partial<SwapRow>) =>
    setDraft({ ...draft, rows: draft.rows.map((row, at) => (at === index ? { ...row, ...change } : row)) });
  const save = async () => {
    const payload = JSON.stringify(swapOf(draft));
    setSaving(true);
    try {
      const written = await editor.edit(async b => {
        if (!b.SetMaterialSwap) throw new Error('This version cannot write material swaps.');
        await b.SetMaterialSwap(plugin, formKey, payload);
      }, true);
      if (written) await load();
    } finally {
      setSaving(false);
    }
  };

  return (
    <div className="rec-list" role="group" aria-label="Material swap">
      <label className="rec-list-row">
        <span className="rec-label">Tree folder</span>
        <input className="rec-input" aria-label="Tree folder" value={draft.treeFolder} disabled={locked}
          placeholder="Where the swap is listed in the Creation Kit" onChange={e => setDraft({ ...draft, treeFolder: e.target.value })} />
      </label>
      {draft.rows.length === 0 && <span className="rec-muted">No substitutions yet. Add one to swap a material.</span>}
      {draft.rows.map((row, index) => (
        <div key={index} className="rec-table-row" role="group" aria-label={`Substitution ${index + 1}`}>
          <span className="rec-label">Substitution {index + 1}</span>
          {COLUMNS.map(column => (
            <label key={column.key}><span className="rec-muted">{column.label}</span>{' '}
              <input className="rec-input" aria-label={`Substitution ${index + 1} ${column.label.toLowerCase()}`}
                value={row[column.key]} placeholder={column.placeholder} disabled={locked}
                inputMode={column.key === 'remap' ? 'decimal' : undefined}
                onChange={e => {
                  const change: Partial<SwapRow> = {};
                  change[column.key] = e.target.value;
                  setRow(index, change);
                }} />
            </label>
          ))}
          <button type="button" className="sidebar-action-btn" disabled={locked} aria-label={`Remove substitution ${index + 1}`}
            onClick={() => setDraft({ ...draft, rows: draft.rows.filter((_, at) => at !== index) })}>Remove</button>
        </div>
      ))}
      {problems.map(problem => <p key={problem} className="rec-warning">{problem}</p>)}
      {error && <p className="rec-error" role="alert">{error}</p>}
      <div className="rec-list-row">
        <button type="button" className="sidebar-action-btn" disabled={locked}
          onClick={() => setDraft({ ...draft, rows: [...draft.rows, emptyRow()] })}>Add substitution</button>
        <button type="button" className="sidebar-action-btn" disabled={locked || !dirty || problems.length > 0 || !getBackend()?.SetMaterialSwap}
          onClick={() => void save()}>Save substitutions</button>
        <button type="button" className="sidebar-action-btn" disabled={saving || !dirty} onClick={() => setDraft(saved)}>Undo changes</button>
      </div>
    </div>
  );
}
