import { useState } from 'react';
import { getNif, type NifCollisionShape, type NifFbxUpAxis } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';

const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

export default function NifFbxImport({ fbxPath, outNif, skeleton, material, texDiffuse, texNormal, collision, onResult, appendLog, importBusy = false, onBusyChange }: {
  fbxPath: string;
  outNif: string;
  skeleton: string;
  material: string;
  texDiffuse: string;
  texNormal: string;
  collision: NifCollisionShape;
  onResult: (text: string) => void;
  appendLog: (line: string) => void;
  importBusy?: boolean;
  onBusyChange?: (busy: boolean) => void;
}) {
  const [busy, setBusy] = useState(false);
  const anyBusy = busy || importBusy;
  const [upAxis, setUpAxis] = useState<NifFbxUpAxis>('file');
  const [yaw, setYaw] = useState(0);
  const [dropToGround, setDropToGround] = useState(false);
  const { confirm: askConfirm } = useDialogs();
  const nif = getNif();

  const run = async () => {
    if (!nif || anyBusy || !fbxPath.trim() || !outNif.trim()) return;
    const importFbx = (overwrite: boolean) =>
      nif.ImportFbx(fbxPath, outNif, material, texDiffuse, texNormal, collision, skeleton, overwrite, upAxis, yaw, dropToGround);
    setBusy(true);
    onBusyChange?.(true);
    try {
      let text = await importFbx(false);
      if (text.startsWith('EXISTS:')) {
        const replace = await askConfirm({
          title: 'Replace existing NIF?',
          message: `${baseName(outNif)} already exists. Overwrite it with the import of ${baseName(fbxPath)}?`,
          confirmLabel: 'Overwrite',
          danger: true,
        });
        if (!replace) {
          onResult(`Import cancelled -- ${baseName(outNif)} was left unchanged.`);
          return;
        }
        text = await importFbx(true);
      }
      onResult(text);
      appendLog(`${/RESULT: import FBX OK/.test(text) ? '✓' : '✗'} import ${baseName(fbxPath)} → ${baseName(outNif)}`);
    } catch (e) {
      const msg = 'Error: ' + (e instanceof Error ? e.message : String(e));
      onResult(msg);
      appendLog(`✗ import FBX -- ${msg}`);
    } finally { setBusy(false); onBusyChange?.(false); }
  };

  return (
    <>
      <label className="papyrus-field">
        <span>FBX up axis</span>
        <select value={upAxis} onChange={e => setUpAxis(e.target.value as NifFbxUpAxis)}>
          <option value="file">As the file says</option>
          <option value="y">Model was drawn Y-up</option>
          <option value="z">Model was drawn Z-up</option>
        </select>
      </label>
      <label className="papyrus-field">
        <span>FBX turn about the up axis</span>
        <select value={yaw} onChange={e => setYaw(Number(e.target.value))}>
          <option value={0}>None</option>
          <option value={90}>90 degrees</option>
          <option value={180}>180 degrees</option>
          <option value={270}>270 degrees</option>
        </select>
      </label>
      <div className="papyrus-opts">
        <label><input type="checkbox" checked={dropToGround} onChange={e => setDropToGround(e.target.checked)} /> Rest the FBX model on the ground</label>
      </div>
      <button className="sidebar-action-btn" onClick={run} disabled={!nif || anyBusy || !fbxPath.trim() || !outNif.trim()}>
        Import FBX
      </button>
    </>
  );
}
