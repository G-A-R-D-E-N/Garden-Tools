import { useState } from 'react';
import type { BatchApplyResult, BatchPreview, CellHost, CellPlacedReference } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import KeyField from './KeyField';
import { buildRequest, buildTargets, emptyBatchForm, previewText, type BatchForm, type FieldChange } from './batchRequest';

export type EditRunner = (
  label: string, from: string | null,
  act: (c: CellHost, patch: string) => Promise<string | null>
) => Promise<boolean>;

const SCOPES = [
  { id: 'references', label: 'Selected reference' },
  { id: 'cell', label: 'This cell' },
  { id: 'loaded', label: 'All loaded cells' },
] as const;

export default function BatchSection(
  { host, cellKey, selected, edit, appendLog }:
  { host: CellHost | undefined; cellKey: string | undefined; selected: CellPlacedReference | null; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [form, setForm] = useState<BatchForm>(() => emptyBatchForm(selected?.baseFormKey ?? ''));
  const [stored, setPreview] = useState<{ key: string; data: BatchPreview } | null>(null);
  const [confirmed, setConfirmed] = useState(false);
  const [message, setMessage] = useState('');
  const ctx = { selectedKey: selected?.formKey ?? null, cellKey };
  const targets = buildTargets(form, ctx);
  const searchKey = `${cellKey}|${selected?.formKey}|${JSON.stringify(targets)}`;
  const preview = stored?.key === searchKey ? stored.data : null;
  const change = (next: Partial<BatchForm>) => { setForm(f => ({ ...f, ...next })); setPreview(null); setConfirmed(false); setMessage(''); };

  const runPreview = async () => {
    if ('error' in targets) { setMessage(targets.error); return; }
    if (!host?.FindPlacedBatchTargets) { setMessage('Cell bridge not available.'); return; }
    try {
      setPreview({ key: searchKey, data: JSON.parse(await host.FindPlacedBatchTargets(targets.value)) as BatchPreview });
      setConfirmed(false);
      setMessage('');
    } catch (e) { setPreview(null); setMessage(errorText(e)); }
  };

  const request = buildRequest(form, ctx);
  const strong = form.scope === 'loaded';
  const canApply = preview !== null && preview.matched > 0 && !preview.overLimit && 'value' in request && (!strong || confirmed);

  const apply = async () => {
    if (!('value' in request)) return;
    const body = request.value;
    const done = await edit('batch edit', selected?.formKey ?? null, async (c, patch) => {
      if (!c.ApplyPlacedBatch) throw new Error('Cell bridge not available.');
      const result = JSON.parse(await c.ApplyPlacedBatch(patch, body)) as BatchApplyResult;
      appendLog(`• batch changed ${result.changed} of ${result.matched} references`);
      for (const line of result.skipped) appendLog('! skipped ' + line);
      setMessage(`Changed ${result.changed} of ${result.matched}${result.skipped.length ? `, skipped ${result.skipped.length} (see the log)` : ''}.`);
      return selected?.formKey ?? null;
    });
    if (done) setPreview(null);
  };

  const changeSelect = (value: FieldChange, onChange: (v: FieldChange) => void, label: string) => (
    <select aria-label={label} value={value} onChange={e => onChange(e.target.value as FieldChange)}>
      <option value="keep">Keep</option>
      <option value="set">Set</option>
      <option value="clear">Clear</option>
    </select>
  );

  return (
    <div className="cell-tools-section">
      <h4>Search and replace</h4>
      <div className="cell-tools-row" role="radiogroup" aria-label="Scope">
        {SCOPES.map(s => (
          <label key={s.id}>
            <input type="radio" name="batch-scope" checked={form.scope === s.id} onChange={() => change({ scope: s.id })} /> {s.label}
          </label>
        ))}
      </div>
      {form.scope !== 'references' && (
        <div className="cell-tools-row">
          <KeyField label="Match base" value={form.matchBase} refTypes="STAT,MSTT,ACTI,FURN,CONT,DOOR,MISC,SCOL,LIGH,TREE,FLOR,TERM"
            onChange={matchBase => change({ matchBase })} />
          {selected && <button className="papyrus-copy" onClick={() => change({ matchBase: selected.baseFormKey })}>Use selected base</button>}
        </div>
      )}
      <KeyField label="Replace base" value={form.replaceBase} refTypes="STAT,MSTT,ACTI,FURN,CONT,DOOR,MISC,SCOL,LIGH,TREE,FLOR,TERM,NPC_,WEAP,ALCH,AMMO,BOOK"
        onChange={replaceBase => change({ replaceBase })} />
      <div className="cell-tools-row">
        <span>Enable parent</span>
        {changeSelect(form.parentChange, parentChange => change({ parentChange }), 'Enable parent change')}
        {form.parentChange === 'set' && (<>
          <KeyField label="Parent" value={form.parent} refTypes="" onChange={parent => change({ parent })} />
          <label>Flags <input type="number" min={0} max={255} value={form.parentFlags}
            onChange={e => change({ parentFlags: Math.max(0, Math.min(255, Number(e.target.value) || 0)) })} /></label>
        </>)}
      </div>
      <div className="cell-tools-row">
        <span>Layer</span>
        {changeSelect(form.layerChange, layerChange => change({ layerChange }), 'Layer change')}
        {form.layerChange === 'set' && <KeyField label="Layer" value={form.layer} refTypes="LAYR" onChange={layer => change({ layer })} />}
      </div>
      <div className="cell-tools-row">
        <span>Persistence</span>
        <select aria-label="Persistence change" value={form.persistence}
          onChange={e => change({ persistence: e.target.value as BatchForm['persistence'] })}>
          <option value="keep">Keep</option>
          <option value="persistent">Make persistent</option>
          <option value="temporary">Make temporary</option>
        </select>
      </div>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void runPreview()}>Preview</button>
        <button className="papyrus-copy" disabled={!canApply} onClick={() => void apply()}>Apply</button>
      </div>
      {preview && <div className="cell-tools-note">{previewText(preview.matched, preview.cells, preview.limit, preview.overLimit)}</div>}
      {strong && preview && preview.matched > 0 && !preview.overLimit && (
        <label className="cell-tools-warn">
          <input type="checkbox" checked={confirmed} onChange={e => setConfirmed(e.target.checked)} />
          {' '}This writes {preview.matched} reference{preview.matched === 1 ? '' : 's'} across {preview.cells} cell{preview.cells === 1 ? '' : 's'} of the whole load order into your patch. I understand.
        </label>
      )}
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
