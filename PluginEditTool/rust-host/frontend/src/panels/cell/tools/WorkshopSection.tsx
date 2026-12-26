import { useState } from 'react';
import type { CellHost, CellPlacedReference, WorkshopReportResult, WorkshopRequest } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import type { EditRunner } from './BatchSection';
import KeyField from './KeyField';
import { callCellMethod } from '../patch/cellPatchTarget';

function WorkshopReport({ report }: { report: WorkshopReportResult }) {
  return (
    <>
      {report.issues.length === 0 && <div className="cell-tools-note">The workshop setup is valid.</div>}
      {report.issues.map(issue => (
        <div key={issue.code} className="cell-tools-warn">{issue.message}{issue.fixed ? ' (fixed)' : issue.fixable ? ' (can be fixed)' : ''}</div>
      ))}
      {report.keywords.map(k => (
        <div key={k.name} className="cell-tools-note">{k.name}: {k.found ? 'found' : k.required ? 'MISSING' : 'not found'}</div>
      ))}
    </>
  );
}

export default function WorkshopSection(
  { host, selected, edit, appendLog }:
  { host: CellHost | undefined; selected: CellPlacedReference | null; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [workbench, setWorkbench] = useState('');
  const [primitive, setPrimitive] = useState('');
  const [location, setLocation] = useState('');
  const [primitiveBase, setPrimitiveBase] = useState('');
  const [report, setReport] = useState<WorkshopReportResult | null>(null);
  const [message, setMessage] = useState('');

  const request = (): WorkshopRequest => ({
    workbench,
    ...(primitive ? { primitive } : {}),
    ...(location ? { location } : {}),
    ...(primitiveBase ? { primitiveBase } : {}),
  });

  const validate = async () => {
    if (!workbench) { setMessage('Choose the workbench first.'); return; }
    if (!host?.ValidateWorkshopSetup) { setMessage('Cell bridge not available.'); return; }
    try {
      setReport(JSON.parse(await host.ValidateWorkshopSetup(request())) as WorkshopReportResult);
      setMessage('');
    } catch (e) { setReport(null); setMessage(errorText(e)); }
  };

  const fix = async () => {
    const body = request();
    const done = await edit('workshop setup', workbench, async (c, patch, sessionId) => {
      if (!c.ApplyWorkshopSetup) throw new Error('Cell bridge not available.');
      const result = JSON.parse(await callCellMethod(c, 'ApplyWorkshopSetup', [patch, body], sessionId)) as WorkshopReportResult;
      setReport(result);
      for (const issue of result.issues) appendLog(`${issue.fixed ? '• fixed' : '! left'} ${issue.message}`);
      return workbench;
    });
    if (!done) setMessage('Nothing was changed.');
  };

  const canFix = report?.issues.some(i => i.fixable && !i.fixed) ?? false;

  return (
    <div className="cell-tools-section">
      <h4>Workshop setup</h4>
      <div className="cell-tools-row">
        <button className="papyrus-copy" disabled={!selected} onClick={() => selected && setWorkbench(selected.formKey)}>Use selected as workbench</button>
        <code className="cell-tools-key-value">{workbench || 'none'}</code>
        <button className="papyrus-copy" disabled={!selected} onClick={() => selected && setPrimitive(selected.formKey)}>Use selected as build-area primitive</button>
        <code className="cell-tools-key-value">{primitive || 'none'}</code>
      </div>
      <KeyField label="Location (LCTN)" value={location} refTypes="LCTN" onChange={setLocation} />
      <KeyField label="Primitive base (ACTI)" value={primitiveBase} refTypes="ACTI" onChange={setPrimitiveBase} />
      <span className="cell-tools-note">the primitive base is used only when a primitive has to be created</span>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void validate()}>Validate</button>
        <button className="papyrus-copy" disabled={!canFix} onClick={() => void fix()}>Fix what can be fixed</button>
      </div>
      {report && <WorkshopReport report={report} />}
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
