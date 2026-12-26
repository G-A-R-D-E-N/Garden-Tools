import { useMemo, useState } from 'react';
import { FolderOpen, PackageCheck, X, XCircle } from 'lucide-react';
import { getArchive } from '../../core/backend';
import { useModChanges, type ModChangeEntry } from '../../core/modChangeLedger';
import ExportChangeList from './ExportChangeList';
import { ExportOptions, ExportReport, FormatPicker } from './ExportConfigParts';
import { groupChanges } from './exportModel';
import { useExportChanges } from './useExportChanges';
import { useExportSettings } from './useExportSettings';
import { useModExport } from './useModExport';
import '../papyrus/PapyrusPanel.css';
import './ModExportPanel.css';

function ExportHeader({ changes, selectedCount, onClose }: {
  changes: readonly ModChangeEntry[];
  selectedCount: number;
  onClose: () => void;
}) {
  const unsavedCount = useMemo(() => changes.filter(c => c.included && c.needsSave).length, [changes]);
  const uncompiledCount = useMemo(() => changes.filter(c => c.included && c.needsCompile).length, [changes]);
  return (
    <div className="papyrus-header mod-export-header">
      <div className="mod-export-title-wrap">
        <span className="papyrus-title"><PackageCheck size={16} /> Export Mod</span>
        <span className="mod-export-subtitle">
          {selectedCount} of {changes.length} tracked change{changes.length === 1 ? '' : 's'} selected
          {unsavedCount > 0 ? ` · ${unsavedCount} unsaved` : ''}
          {uncompiledCount > 0 ? ` · ${uncompiledCount} script(s) to compile` : ''}
        </span>
      </div>
      <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
    </div>
  );
}

export default function ModExportPanel({ onClose }: { onClose: () => void }) {
  const changes = useModChanges();
  const settings = useExportSettings();
  const { modName, setModName, outputDir, setOutputDir } = settings;
  const [error, setError] = useState('');
  const actions = useExportChanges(changes, modName, setModName, setError);
  const exporter = useModExport(changes, settings, actions.pluginPathMap, setError);
  const { busy, stepText, report } = exporter;

  const archive = getArchive();
  const unavailable = !archive || typeof archive.ExportMod !== 'function';

  const groupedChanges = useMemo(() => groupChanges(changes), [changes]);
  const selectedCount = useMemo(() => changes.filter(c => c.included).length, [changes]);

  const browseOutput = async () => {
    if (!archive) return;
    const dir = await archive.BrowseForFolder('Choose Mod Export output folder');
    if (dir) setOutputDir(dir);
  };

  return (
    <div className="papyrus-overlay mod-export-overlay">
      <div className="papyrus-modal glass-panel mod-export-modal">
        <ExportHeader changes={changes} selectedCount={selectedCount} onClose={onClose} />

        {unavailable && (
          <div className="papyrus-warn">
            Native Mod Export bridge not available -- run the desktop app to compile and export mods.
          </div>
        )}

        <div className="mod-export-body">
          <ExportChangeList
            actions={actions}
            groups={groupedChanges}
            total={changes.length}
            selectedCount={selectedCount}
            hasArchive={Boolean(archive)}
          />

          <div className="mod-export-config">
            <label className="mod-export-field">
              <span>Mod name</span>
              <input
                value={modName}
                onChange={e => setModName(e.target.value)}
                placeholder="e.g. MyAwesomeMod"
              />
            </label>

            <label className="mod-export-field">
              <span>Output folder</span>
              <div className="mod-export-path-row">
                <input
                  value={outputDir}
                  onChange={e => setOutputDir(e.target.value)}
                  placeholder="Choose folder for exported mod…"
                />
                <button type="button" className="papyrus-copy" onClick={() => void browseOutput()} disabled={!archive}>
                  <FolderOpen size={13} /> Browse
                </button>
              </div>
            </label>

            <FormatPicker format={settings.format} onChange={settings.setFormat} />
            <ExportOptions settings={settings} busy={busy} />

            <button
              type="button"
              className="papyrus-run mod-export-run"
              onClick={() => void exporter.run()}
              disabled={busy || unavailable || selectedCount === 0 || !modName.trim() || !outputDir.trim()}
            >
              <PackageCheck size={15} /> {busy ? (stepText || 'Exporting…') : 'Compile & Export Mod'}
            </button>

            {error && (
              <div className="mod-export-status error">
                <XCircle size={14} /> <span>{error}</span>
              </div>
            )}

            {report && <ExportReport report={report} onOpen={() => void exporter.openOutput()} />}
          </div>
        </div>
      </div>
    </div>
  );
}
