import { useState } from 'react';
import type {
  BlueprintImportResult, BlueprintSkipReason, BlueprintSkippedItem, CellHost,
} from '../../../core/backend';
import { errorText } from '../../../core/errors';
import { callCellMethod } from '../patch/cellPatchTarget';
import type { EditRunner } from './BatchSection';

const BLUEPRINT_FILTER = 'Settlement blueprint|*.json|All files|*.*';
const SKIPPED_ROWS_SHOWN = 20;

const REASONS: Record<BlueprintSkipReason, string> = {
  plugin_missing: 'plugin is not in the load order',
  record_missing: 'record not found',
  not_placeable: 'not a placeable object',
  unsupported_id: 'unsupported FormID',
  bad_value: 'missing or invalid value',
  no_cell: 'no cell at its position',
};

const reasonText = (reason: BlueprintSkipReason): string => REASONS[reason] ?? reason;

const skippedText = (row: BlueprintSkippedItem): string =>
  `${row.name || 'item'} (${row.formId || '?'}:${row.pluginName || '?'}) ${reasonText(row.reason)}`;

const blueprintKey = (path: string, patch: string, cellId: string): string => JSON.stringify([path, patch, cellId]);

const summaryText = (r: BlueprintImportResult): string =>
  `${r.settlementName || 'Blueprint'}: ${r.placeCount} of ${r.itemCount} items can be placed in ${r.cellFormKey}.`;

const droppedDataText = (r: BlueprintImportResult): string | null => {
  const parts: string[] = [];
  if (r.connectedObjectsSkipped > 0) parts.push(`${r.connectedObjectsSkipped} with connected objects`);
  if (r.extraDataSkipped > 0) parts.push(`${r.extraDataSkipped} with extra data`);
  return parts.length ? `Not imported: ${parts.join(', ')}.` : null;
};

const settingsHost = () => window.chrome?.webview?.hostObjects?.settings;

const placedText = (r: BlueprintImportResult): string =>
  `Placed ${r.created ?? 0} references${r.skippedCount ? `, skipped ${r.skippedCount} (see the log)` : ''}.`;

function DryRunReport({ dry }: { dry: BlueprintImportResult }) {
  const dropped = droppedDataText(dry);
  return (
    <>
      <div className="cell-tools-note">{summaryText(dry)}</div>
      {(Object.entries(dry.skippedByReason) as [BlueprintSkipReason, number][]).map(([reason, count]) => (
        <div key={reason} className="cell-tools-warn">{count} skipped: {reasonText(reason)}</div>
      ))}
      {dry.skipped.slice(0, SKIPPED_ROWS_SHOWN).map(row => (
        <div key={row.index} className="cell-tools-note">{skippedText(row)}</div>
      ))}
      {dry.skippedCount > SKIPPED_ROWS_SHOWN && <div className="cell-tools-note">and {dry.skippedCount - SKIPPED_ROWS_SHOWN} more</div>}
      {dropped && <div className="cell-tools-note">{dropped}</div>}
    </>
  );
}

export default function BlueprintImportSection(
  { host, cellKey, patchPlugin, edit, appendLog }:
  { host: CellHost | undefined; cellKey: string | undefined; patchPlugin: string; edit: EditRunner; appendLog: (line: string) => void }
) {
  const [path, setPath] = useState('');
  const [openCell, setOpenCell] = useState(false);
  const [stored, setStored] = useState<{ key: string; data: BlueprintImportResult } | null>(null);
  const [message, setMessage] = useState('');
  const file = path.trim();
  const cellId = openCell ? cellKey ?? '' : '';
  const key = blueprintKey(file, patchPlugin, cellId);
  const dry = stored?.key === key ? stored.data : null;

  const pick = async () => {
    const chosen = await settingsHost()?.BrowseFile('Choose a settlement blueprint', BLUEPRINT_FILTER, file);
    if (chosen) setPath(chosen);
  };

  const dryRun = async () => {
    if (!file) { setMessage('Choose a blueprint file first.'); return; }
    if (openCell && !cellKey) { setMessage('No cell is open.'); return; }
    if (!host?.ImportSettlementBlueprint) { setMessage('Cell bridge not available.'); return; }
    try {
      setStored({ key, data: JSON.parse(await host.ImportSettlementBlueprint(file, patchPlugin, cellId, true)) as BlueprintImportResult });
      setMessage('');
    } catch (e) { setStored(null); setMessage(errorText(e)); }
  };

  const place = async () => {
    const done = await edit('settlement blueprint', null, async (c, patch, sessionId) => {
      if (!c.ImportSettlementBlueprint) throw new Error('Cell bridge not available.');
      const args = [file, patch, cellId, false];
      const result = JSON.parse(await callCellMethod(c, 'ImportSettlementBlueprint', args, sessionId)) as BlueprintImportResult;
      appendLog(`• blueprint placed ${result.created ?? 0} references, skipped ${result.skippedCount}`);
      for (const row of result.skipped) appendLog('! skipped ' + skippedText(row));
      setMessage(placedText(result));
      return null;
    });
    if (done) setStored(null);
  };

  return (
    <div className="cell-tools-section">
      <h4>Import a settlement blueprint</h4>
      <div className="cell-tools-row">
        <input aria-label="Blueprint file" size={48} value={path} placeholder="Path to a blueprint .json file"
          onChange={e => { setPath(e.target.value); setMessage(''); }} />
        {settingsHost()?.BrowseFile && <button className="papyrus-copy" onClick={() => void pick()}>Browse…</button>}
      </div>
      <div className="cell-tools-row">
        <span className="cell-tools-note">Patch plugin:</span>
        <code className="cell-tools-key-value">{patchPlugin || 'none chosen yet (asked when placing)'}</code>
        <label>
          <input type="checkbox" checked={openCell} onChange={e => setOpenCell(e.target.checked)} /> Place in the open cell instead of the blueprint's cell
        </label>
      </div>
      <div className="cell-tools-row">
        <button className="papyrus-copy" onClick={() => void dryRun()}>Dry run</button>
        <button className="papyrus-copy" disabled={!dry || dry.placeCount === 0} onClick={() => void place()}>Place</button>
      </div>
      {dry && <DryRunReport dry={dry} />}
      {message && <div className="cell-tools-note">{message}</div>}
    </div>
  );
}
