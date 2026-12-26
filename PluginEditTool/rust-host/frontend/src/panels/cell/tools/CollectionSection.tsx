import { useState } from 'react';
import type { CellHost, CellPlacedReference, CollectionCreateResult, CollectionKind, CollectionPlanResult } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import type { EditRunner } from './BatchSection';
import KeyField from './KeyField';
import { addToBasket, buildCollectionRequest, emptyCollectionForm, planText, type CollectionForm } from './collectionRequest';
import { callCellMethod } from '../patch/cellPatchTarget';

const planAllows = (plan: CollectionPlanResult | null): plan is CollectionPlanResult =>
  plan !== null && plan.refused.length === 0 && plan.members.length > 0;

export default function CollectionSection(
  { host, cellKey, selected, edit, appendLog }:
  { host: CellHost | undefined; cellKey: string | undefined; selected: CellPlacedReference | null; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [form, setForm] = useState<CollectionForm>(emptyCollectionForm);
  const [plan, setPlan] = useState<{ key: string; data: CollectionPlanResult } | null>(null);
  const [message, setMessage] = useState('');
  const ctx = { cellKey, selectedPosition: selected?.position ?? null };
  const formKey = JSON.stringify([form.kind, form.basket, form.gatherBase, form.pivotAtSelected, form.pivotAtSelected ? ctx.selectedPosition : null, cellKey]);
  const shown = plan?.key === formKey ? plan.data : null;
  const change = (next: Partial<CollectionForm>) => { setForm(f => ({ ...f, ...next })); setMessage(''); };

  const runPlan = async () => {
    const request = buildCollectionRequest(form, ctx, false);
    if ('error' in request) { setMessage(request.error); return; }
    if (!host?.PlanCollection) { setMessage('Cell bridge not available.'); return; }
    try {
      setPlan({ key: formKey, data: JSON.parse(await host.PlanCollection(request.value)) as CollectionPlanResult });
      setMessage('');
    } catch (e) { setPlan(null); setMessage(errorText(e)); }
  };

  const request = buildCollectionRequest(form, ctx, true);
  const canCreate = planAllows(shown) && 'value' in request;

  const create = async () => {
    if (!('value' in request)) return;
    const body = request.value;
    const done = await edit(`create ${form.kind === 'scol' ? 'static collection' : 'pack-in'}`, selected?.formKey ?? null, async (c, patch, sessionId) => {
      if (!c.CreateCollection) throw new Error('Cell bridge not available.');
      const result = JSON.parse(await callCellMethod(c, 'CreateCollection', [patch, body], sessionId)) as CollectionCreateResult;
      appendLog(`• created ${result.record} from ${result.members} references`);
      for (const line of result.skipped) appendLog('! ' + line);
      setMessage(`Created ${result.record}${result.replacement ? ` and placed ${result.replacement}` : ''}.`);
      return result.replacement || (selected?.formKey ?? null);
    });
    if (done) { setPlan(null); setForm(f => ({ ...f, basket: [] })); }
  };

  return (
    <div className="cell-tools-section">
      <h4>Pack-In and static collection</h4>
      <div className="cell-tools-row" role="radiogroup" aria-label="Collection kind">
        {([['scol', 'Static collection'], ['pkin', 'Pack-In']] as [CollectionKind, string][]).map(([id, label]) => (
          <label key={id}><input type="radio" name="collection-kind" checked={form.kind === id} onChange={() => change({ kind: id })} /> {label}</label>
        ))}
      </div>
      <div className="cell-tools-row">
        <button className="papyrus-copy" disabled={!selected} onClick={() => selected && change({ basket: addToBasket(form.basket, selected.formKey) })}>
          Add selected reference
        </button>
        <button className="papyrus-copy" disabled={form.basket.length === 0} onClick={() => change({ basket: [] })}>Clear list</button>
        <span className="cell-tools-note">{form.basket.length} in the list</span>
      </div>
      <div className="cell-tools-row">
        <KeyField label="Gather base" value={form.gatherBase} refTypes="STAT,MSTT,ACTI,FURN,CONT,DOOR,MISC,LIGH,TREE,FLOR,TERM"
          onChange={gatherBase => change({ gatherBase })} />
        <span className="cell-tools-note">adds every reference of that base in this cell</span>
      </div>
      <label><input type="checkbox" checked={form.pivotAtSelected} onChange={e => change({ pivotAtSelected: e.target.checked })} /> Pivot at the selected reference</label>
      <label>Editor ID <input aria-label="Collection editor ID" value={form.editorId} onChange={e => change({ editorId: e.target.value })} /></label>
      <label><input type="checkbox" checked={form.replaceMembers} onChange={e => change({ replaceMembers: e.target.checked })} /> Replace the references with one placed reference</label>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void runPlan()}>Check members</button>
        <button className="papyrus-copy" disabled={!canCreate} onClick={() => void create()}>Create</button>
      </div>
      {shown && <div className="cell-tools-note">{planText(shown, form.kind)}</div>}
      {shown?.refused.map(line => <div key={line} className="cell-tools-warn">{line}</div>)}
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
