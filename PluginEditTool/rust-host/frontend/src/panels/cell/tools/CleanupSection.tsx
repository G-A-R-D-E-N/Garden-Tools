import { useState } from 'react';
import { getPrevis, type CellCleanupResult, type CellHost, type PrevisImpactResult } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import type { EditRunner } from './BatchSection';
import { callCellMethod } from '../patch/cellPatchTarget';
import { cleanupSummary, cleanupTotal, excessSummary, parseExcessPlan, previsWarning, type ExcessPlan } from './cleanupModel';

const SHOWN_EXCESS = 20;

function useScopedCleanup(scopeKey: string) {
  const [scoped, setScoped] = useState<{
    scope: string;
    report: CellCleanupResult | null;
    impact: PrevisImpactResult | null;
    message: string;
  }>({ scope: scopeKey, report: null, impact: null, message: '' });
  const report = scoped.scope === scopeKey ? scoped.report : null;
  const impact = scoped.scope === scopeKey ? scoped.impact : null;
  const message = scoped.scope === scopeKey ? scoped.message : '';

  const setReport = (next: CellCleanupResult | null) =>
    setScoped(prev => (prev.scope === scopeKey ? { ...prev, report: next } : { scope: scopeKey, report: next, impact: null, message: '' }));
  const setImpact = (next: PrevisImpactResult | null) =>
    setScoped(prev => (prev.scope === scopeKey ? { ...prev, impact: next } : { scope: scopeKey, report: null, impact: next, message: '' }));
  const setMessage = (next: string) =>
    setScoped(prev => (prev.scope === scopeKey ? { ...prev, message: next } : { scope: scopeKey, report: null, impact: null, message: next }));

  const refreshImpact = async (name: string, cell: string) => {
    const host = getPrevis();
    setImpact(host?.Impact ? await host.Impact(name, cell) : null);
  };

  return { report, impact, message, setReport, setImpact, setMessage, refreshImpact };
}

interface ExcessCleanupArgs {
  scopeKey: string;
  cellHost?: CellHost;
  plugin: string | undefined;
  cellKey: string | undefined;
  edit: EditRunner;
  appendLog: (line: string) => void;
  setMessage: (message: string) => void;
  refreshImpact: (name: string, cell: string) => Promise<void>;
}

function useExcessCleanup({ scopeKey, cellHost, plugin, cellKey, edit, appendLog, setMessage, refreshImpact }: ExcessCleanupArgs) {
  const [excess, setExcess] = useState<{ scope: string; keep: number; plan: ExcessPlan } | null>(null);
  const [keepText, setKeepText] = useState('500');
  const keep = Number.parseInt(keepText, 10);
  const keepValid = Number.isInteger(keep) && keep >= 0 && String(keep) === keepText.trim();
  const excessPlan = excess && excess.scope === scopeKey && excess.keep === keep ? excess.plan : null;

  const checkExcess = async () => {
    if (!plugin || !cellKey) { setMessage('Load a cell and choose the patch plugin first.'); return; }
    if (!cellHost?.PlanCellCleanup) { setMessage('Cell bridge not available.'); return; }
    if (!keepValid) { setMessage('Keep at most must be a whole number of 0 or more.'); return; }
    try {
      setExcess({ scope: scopeKey, keep, plan: parseExcessPlan(await cellHost.PlanCellCleanup(cellKey, plugin, 'excess', keep, false)) });
      await refreshImpact(plugin, cellKey);
      setMessage('');
    } catch (e) { setExcess(null); setMessage(errorText(e)); }
  };

  const removeExcess = async () => {
    if (!plugin || !cellKey || !excessPlan) return;
    const kept = keep;
    const done = await edit('excess cleanup', null, async (c, patch, sessionId) => {
      if (!c.ApplyCellCleanup) throw new Error('Cell bridge not available.');
      const result = parseExcessPlan(await callCellMethod(c, 'ApplyCellCleanup', [cellKey, patch, 'excess', kept, false], sessionId));
      appendLog(`• removed ${result.removed ?? result.counts.excess} references past the first ${kept}`);
      setExcess(null);
      await refreshImpact(plugin, cellKey).catch(e => appendLog('! previs check failed: ' + errorText(e)));
      return null;
    });
    if (!done) setMessage('Nothing was changed.');
  };

  return { keepText, setKeepText, keep, keepValid, excessPlan, checkExcess, removeExcess };
}

function CleanupFindings({ report }: { report: CellCleanupResult }) {
  return (
    <>
      <div className="cell-tools-note">{cleanupSummary(report)}</div>
      {report.duplicates.flatMap(c => c.entries).map(e => (
        <div key={e.formKey} className="cell-tools-note">{e.formKey} duplicates {e.keptFormKey}</div>
      ))}
      {report.identicalOverrides.map(i => (
        <div key={i.formKey} className="cell-tools-note">{i.formKey} ({i.type}) matches {i.previousPlugin}</div>
      ))}
      {report.truncated && <div className="cell-tools-note">The list is cut short.</div>}
    </>
  );
}

function ExcessRows({ plan, keep }: { plan: ExcessPlan; keep: number }) {
  return (
    <>
      <div className="cell-tools-note">{excessSummary(plan, keep)}</div>
      {plan.entries.slice(0, SHOWN_EXCESS).map(e => <div key={e.formKey} className="cell-tools-note">{e.formKey}</div>)}
      {plan.entries.length > SHOWN_EXCESS && <div className="cell-tools-note">and {plan.entries.length - SHOWN_EXCESS} more</div>}
    </>
  );
}

function PrevisNotes({ warning, checked }: { warning: ReturnType<typeof previsWarning>; checked: boolean }) {
  return (
    <>
      {warning && <div className="cell-tools-warn">{warning}</div>}
      {checked && !warning && <div className="cell-tools-note">Previs: no previs impact found for this cell.</div>}
    </>
  );
}

export default function CleanupSection(
  { cellHost, plugin, cellKey, edit, appendLog }:
  { cellHost?: CellHost; plugin: string | undefined; cellKey: string | undefined; edit: EditRunner; appendLog: (line: string) => void }
) {
  const scopeKey = `${plugin ?? ''}\0${cellKey ?? ''}`;
  const { report, impact, message, setReport, setImpact, setMessage, refreshImpact } = useScopedCleanup(scopeKey);
  const { keepText, setKeepText, keep, keepValid, excessPlan, checkExcess, removeExcess } =
    useExcessCleanup({ scopeKey, cellHost, plugin, cellKey, edit, appendLog, setMessage, refreshImpact });

  const check = async () => {
    const host = getPrevis();
    if (!plugin || !cellKey) { setMessage('Load a cell and choose the patch plugin first.'); return; }
    if (!host?.CellCleanup) { setMessage('Previs bridge not available.'); return; }
    try {
      setReport(await host.CellCleanup(plugin, cellKey, false));
      await refreshImpact(plugin, cellKey);
      setMessage('');
    } catch (e) { setReport(null); setImpact(null); setMessage(errorText(e)); }
  };

  const apply = async () => {
    if (!plugin || !cellKey) return;
    const done = await edit('cell cleanup', null, async () => {
      const host = getPrevis();
      if (!host?.CellCleanup) throw new Error('Previs bridge not available.');
      const result = await host.CellCleanup(plugin, cellKey, true);
      appendLog(`• removed ${result.removed?.duplicates ?? 0} duplicate references and ${result.removed?.identicalOverrides ?? 0} identical overrides`);
      setReport(result);
      await refreshImpact(plugin, cellKey).catch(e => appendLog('! previs check failed: ' + errorText(e)));
      return null;
    });
    if (!done) setMessage('Nothing was changed.');
  };

  const warning = previsWarning(impact);

  return (
    <div className="cell-tools-section">
      <h4>Cell cleanup</h4>
      <span className="cell-tools-note">Finds duplicate references and overrides identical to their master in {plugin || 'the patch plugin'}; nothing changes until Remove.</span>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void check()}>Check this cell</button>
        <button className="papyrus-copy" disabled={cleanupTotal(report) === 0 || report?.apply === true} onClick={() => void apply()}>Remove findings</button>
      </div>
      {report && <CleanupFindings report={report} />}
      <span className="cell-tools-note">Excess references: non-persistent references past the first N in this cell, counted in the order the cell lists them.</span>
      <div className="cell-tools-row">
        <label className="cell-tools-note">Keep at most <input type="number" min={0} step={1} value={keepText} onChange={e => setKeepText(e.target.value)} /></label>
        <button className="papyrus-copy" disabled={!keepValid} onClick={() => void checkExcess()}>Check excess</button>
        <button className="papyrus-copy" disabled={!excessPlan || excessPlan.counts.excess === 0} onClick={() => void removeExcess()}>Remove excess</button>
      </div>
      {excessPlan && <ExcessRows plan={excessPlan} keep={keep} />}
      <PrevisNotes warning={warning} checked={Boolean(report || excessPlan)} />
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
