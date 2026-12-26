import { useState } from 'react';
import { getNif } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';

const FBX_FILTER = 'FBX model (*.fbx)|*.fbx';
const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

export default function NifFbxExport({ nifPath, onResult, appendLog }: {
  nifPath: string;
  onResult: (text: string) => void;
  appendLog: (line: string) => void;
}) {
  const [busy, setBusy] = useState(false);
  const { confirm: askConfirm } = useDialogs();
  const nif = getNif();

  const exportFbx = async () => {
    if (!nif || !nifPath.trim()) return;
    setBusy(true);
    try {
      const out = await nif.BrowseForSave('Export FBX as', FBX_FILTER);
      if (!out) return;
      let text = await nif.ExportFbx(nifPath, out, false);
      if (text.startsWith('EXISTS:')) {
        const replace = await askConfirm({
          title: 'Replace existing FBX?',
          message: `${baseName(out)} already exists. Overwrite it with the export of ${baseName(nifPath)}?`,
          confirmLabel: 'Overwrite',
          danger: true,
        });
        if (!replace) {
          onResult(`Export cancelled -- ${baseName(out)} was left unchanged.`);
          return;
        }
        text = await nif.ExportFbx(nifPath, out, true);
      }
      onResult(text);
      appendLog(`${/RESULT: fbx export OK/.test(text) ? '✓' : '✗'} export ${baseName(nifPath)} → ${baseName(out)}`);
    } catch (e) {
      const msg = 'Error: ' + (e instanceof Error ? e.message : String(e));
      onResult(msg);
      appendLog(`✗ export FBX -- ${msg}`);
    } finally { setBusy(false); }
  };

  return (
    <button className="sidebar-action-btn" onClick={exportFbx} disabled={!nif || busy || !nifPath.trim()}>
      Export FBX…
    </button>
  );
}
