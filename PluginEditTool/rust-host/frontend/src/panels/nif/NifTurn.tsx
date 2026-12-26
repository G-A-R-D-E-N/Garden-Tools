import { useState } from 'react';
import { getNif } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';

const NIF_FILTER = 'NIF model (*.nif)|*.nif';
const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

export default function NifTurn({ nifPath, onResult, appendLog }: {
  nifPath: string;
  onResult: (text: string) => void;
  appendLog: (line: string) => void;
}) {
  const [busy, setBusy] = useState(false);
  const [yaw, setYaw] = useState(0);
  const [yUp, setYUp] = useState(false);
  const [drop, setDrop] = useState(false);
  const { confirm: askConfirm } = useDialogs();
  const nif = getNif();

  const turn = async () => {
    if (!nif || !nifPath.trim()) return;
    setBusy(true);
    try {
      const out = await nif.BrowseForSave('Save turned model as', NIF_FILTER);
      if (!out) return;
      let text = await nif.TurnModel(nifPath, out, false, yaw, yUp, drop);
      if (text.startsWith('EXISTS:')) {
        const replace = await askConfirm({
          title: 'Replace existing NIF?',
          message: `${baseName(out)} already exists. Overwrite it with the turned ${baseName(nifPath)}?`,
          confirmLabel: 'Overwrite',
          danger: true,
        });
        if (!replace) {
          onResult(`Turn cancelled -- ${baseName(out)} was left unchanged.`);
          return;
        }
        text = await nif.TurnModel(nifPath, out, true, yaw, yUp, drop);
      }
      onResult(text);
      appendLog(`${/RESULT: turn model OK/.test(text) ? '✓' : '✗'} turn ${baseName(nifPath)} → ${baseName(out)}`);
    } catch (e) {
      const msg = 'Error: ' + (e instanceof Error ? e.message : String(e));
      onResult(msg);
      appendLog(`✗ turn model -- ${msg}`);
    } finally { setBusy(false); }
  };

  const unchanged = yaw === 0 && !yUp && !drop;
  return (
    <>
      <select aria-label="Turn about the up axis" value={yaw} onChange={e => setYaw(Number(e.target.value))}>
        {[0, 90, 180, 270].map(degrees => <option key={degrees} value={degrees}>Turn {degrees}°</option>)}
      </select>
      <label><input type="checkbox" checked={yUp} onChange={e => setYUp(e.target.checked)} />Model is drawn Y-up</label>
      <label><input type="checkbox" checked={drop} onChange={e => setDrop(e.target.checked)} />Rest the model on the ground</label>
      <button className="sidebar-action-btn" onClick={turn} disabled={!nif || busy || !nifPath.trim() || unchanged}>
        Save turned model…
      </button>
    </>
  );
}
