import { useState } from 'react';
import { getNif, type CellHost } from '../../../core/backend';
import type { ConfirmRequest } from '../../../core/useDialogs';
import { errorText } from '../../../core/errors';
import { markWorldTerrainChanged } from '../viewport/cellTerrain';
import {
  EMPTY_HEIGHTMAP_FIELDS, HEIGHTMAP_FILTER, exportSummary, heightmapOptions, importPreviewMessage, importResultMessage,
  type HeightmapExportReport, type HeightmapFields, type HeightmapImportReport,
} from './worldHeightmap';
import { callCellMethod } from '../patch/cellPatchTarget';

type Props = {
  worldspace: string;
  cell: CellHost;
  confirm: (req: ConfirmRequest) => Promise<boolean>;
  ensurePatch: () => Promise<string | null>;
  applyEdit: (label: string, act: (c: CellHost, patch: string, sessionId?: number | null) => Promise<unknown>, reloadView?: boolean) => Promise<string | null>;
  appendLog: (line: string) => void;
};

const FIELDS: { key: keyof HeightmapFields; label: string; hint: string }[] = [
  { key: 'minX', label: 'Min X', hint: 'West cell column. Empty uses the worldspace bounds.' },
  { key: 'minY', label: 'Min Y', hint: 'South cell row. Empty uses the worldspace bounds.' },
  { key: 'maxX', label: 'Max X', hint: 'East cell column, for export.' },
  { key: 'maxY', label: 'Max Y', hint: 'North cell row, for export.' },
  { key: 'offset', label: 'Offset', hint: 'World height of value 0. Empty picks the lowest point on export and reads the settings file on import.' },
  { key: 'scale', label: 'Step', hint: 'World units per value. Empty is 8, the terrain step.' },
];

const required = (reply: Promise<string> | undefined): Promise<string> =>
  reply ?? Promise.reject(new Error('Heightmaps need the desktop app.'));

export default function WorldHeightmapPanel({ worldspace, cell, confirm, ensurePatch, applyEdit, appendLog }: Props) {
  const [fields, setFields] = useState<HeightmapFields>(EMPTY_HEIGHTMAP_FIELDS);
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState<{ text: string; error: boolean } | null>(null);
  const nif = getNif();

  const run = async (work: () => Promise<void>) => {
    setBusy(true);
    setMessage(null);
    try {
      await work();
    } catch (e) {
      setMessage({ text: errorText(e), error: true });
    } finally {
      setBusy(false);
    }
  };

  if (!nif || !cell.ExportWorldHeightmap || !cell.ImportWorldHeightmap) return null;

  const exportImage = () => run(async () => {
    const parsed = heightmapOptions(fields, 'export');
    if (parsed.error !== null) { setMessage({ text: parsed.error, error: true }); return; }
    const path = await nif.BrowseForSave('Export heightmap', HEIGHTMAP_FILTER);
    if (!path) return;
    const report = JSON.parse(await required(cell.ExportWorldHeightmap?.(worldspace, path, parsed.options))) as HeightmapExportReport;
    const text = exportSummary(report);
    appendLog('• ' + text);
    setMessage({ text, error: false });
  });

  const importImage = () => run(async () => {
    const parsed = heightmapOptions(fields, 'import');
    if (parsed.error !== null) { setMessage({ text: parsed.error, error: true }); return; }
    const path = await nif.BrowseForFile('Import heightmap', HEIGHTMAP_FILTER);
    if (!path) return;
    const patch = await ensurePatch();
    if (!patch) { setMessage({ text: 'No patch plugin chosen.', error: true }); return; }
    const preview = JSON.parse(
      await required(cell.ImportWorldHeightmap?.(worldspace, patch, path, parsed.options, false))) as HeightmapImportReport;
    if (preview.changedCells === 0) { setMessage({ text: importResultMessage(preview), error: false }); return; }
    const ok = await confirm({
      title: 'Import heightmap',
      message: importPreviewMessage(preview),
      confirmLabel: 'Set terrain',
    });
    if (!ok) { setMessage({ text: 'Terrain left as it was.', error: false }); return; }
    const outcome: { report: HeightmapImportReport | null } = { report: null };
    const failure = await applyEdit(`import heightmap ${path}`, async (c, target, sessionId) => {
      const reply = await callCellMethod(c, 'ImportWorldHeightmap', [worldspace, target, path, parsed.options, true], sessionId);
      outcome.report = JSON.parse(reply) as HeightmapImportReport;
      markWorldTerrainChanged();
    }, true);
    if (failure !== null) { setMessage({ text: failure, error: true }); return; }
    if (outcome.report) setMessage({ text: importResultMessage(outcome.report), error: false });
  });

  return (
    <div className="cell-edit cell-edit-stacked world-heightmap">
      <div className="cell-layers-head"><span>Heightmap</span></div>
      <div className="cell-edit-fields cell-edit-fields-wide">
        {FIELDS.map(f => (
          <label className="cell-edit-field" key={f.key} title={f.hint}>
            <span>{f.label}</span>
            <input
              type="number"
              step={f.key === 'offset' || f.key === 'scale' ? 'any' : 1}
              value={fields[f.key]}
              placeholder="auto"
              aria-label={`Heightmap ${f.label}`}
              onChange={e => { const value = e.currentTarget.value; setFields(prev => ({ ...prev, [f.key]: value })); }}
            />
          </label>
        ))}
      </div>
      <div className="cell-edit-actions">
        <button type="button" disabled={busy} onClick={() => void exportImage()}
          title="Write the terrain heights to a 16-bit greyscale PNG or raw file, north up">Export heightmap…</button>
        <button type="button" disabled={busy} onClick={() => void importImage()}
          title="Read a greyscale heightmap and set the terrain of the cells it covers, after a preview">Import heightmap…</button>
      </div>
      {message && <div className={message.error ? 'papyrus-warn' : 'cell-edit-note'}>{message.text}</div>}
    </div>
  );
}
