import { useEffect, useState } from 'react';
import { getNif } from '../../core/backend';
import { errorText } from '../nif/nifPanelText';
import { NumberField } from './ClothFields';
import { parseNumber, readShapes, type NifShape } from './clothClient';
import type { ClothState } from './useCloth';

const NIF_FILTER = 'NIF mesh (*.nif)|*.nif|All files|*.*';

interface Props {
  state: ClothState;
  outNif: string;
  overwrite: boolean;
}

export default function ClothGenerateTools({ state, outNif, overwrite }: Props) {
  const { nif, path, busy, setError } = state;
  const [targetShapes, setTargetShapes] = useState<NifShape[]>([]);
  const [skipped, setSkipped] = useState<Set<number>>(new Set());
  const [donor, setDonor] = useState('');
  const [mesh, setMesh] = useState('');
  const [meshShapes, setMeshShapes] = useState<NifShape[]>([]);
  const [meshBlock, setMeshBlock] = useState(-1);
  const [anchor, setAnchor] = useState('');
  const [pin, setPin] = useState('');
  const [distance, setDistance] = useState('');

  useEffect(() => {
    let live = true;
    const host = getNif();
    if (host && path) {
      readShapes(host, path).then(
        found => { if (live) setTargetShapes(found); },
        e => { if (live) setError(errorText(e)); });
    }
    return () => { live = false; };
  }, [path, setError]);

  const browse = async (title: string, apply: (picked: string) => Promise<void>) => {
    if (!nif) return;
    try {
      const picked = await nif.BrowseForFile(title, NIF_FILTER);
      if (picked) await apply(picked);
    } catch (e) {
      setError(errorText(e));
    }
  };
  const chooseMesh = () => browse('Select the NIF holding the simulation mesh', async picked => {
    const found = await readShapes(nif!, picked);
    setMesh(picked);
    setMeshShapes(found);
    setMeshBlock(found[0]?.id ?? -1);
  });

  const pinFraction = parseNumber(pin);
  const maxDistance = distance.trim() ? parseNumber(distance) : undefined;
  const renderBlocks = targetShapes.map(s => s.id).filter(id => !skipped.has(id) && !(mesh === path && id === meshBlock));
  const ready = !!donor && !!mesh && meshBlock >= 0 && pinFraction !== null && maxDistance !== null && renderBlocks.length > 0;
  const toggle = (id: number) => setSkipped(current => {
    const next = new Set(current);
    if (!next.delete(id)) next.add(id);
    return next;
  });
  const generate = () => void state.generate(donor, mesh, {
    pinFraction: pinFraction!, meshBlock, renderBlocks,
    ...(anchor.trim() ? { anchor: anchor.trim() } : {}),
    ...(maxDistance !== undefined ? { maxDistance: maxDistance! } : {}),
  }, outNif, overwrite);

  return (
    <section className="cloth-section cloth-generate" aria-label="Generate cloth">
      <h4>Generate cloth from a mesh</h4>
      <div className="cloth-row">
        <button className="sidebar-action-btn" disabled={busy}
                onClick={() => void browse('Select a vanilla cloth NIF for the settings', async picked => setDonor(picked))}>Cloth settings NIF</button>
        <span>{donor}</span>
      </div>
      <div className="cloth-row">
        <button className="sidebar-action-btn" disabled={busy} onClick={() => void chooseMesh()}>Simulation mesh NIF</button>
        <span>{mesh}</span>
        {meshShapes.length > 0 ? (
          <select className="nif-in" aria-label="Simulation shape" value={meshBlock}
                  onChange={event => setMeshBlock(Number(event.target.value))}>
            {meshShapes.map(s => <option key={s.id} value={s.id}>{s.name || `Block ${s.id}`}</option>)}
          </select>
        ) : null}
      </div>
      <div className="cloth-row" aria-label="Shapes to bind" role="group">
        {targetShapes.map(s => (
          <label key={s.id} className="cloth-field">
            <input type="checkbox" checked={!skipped.has(s.id)} onChange={() => toggle(s.id)} />
            {s.name || `Block ${s.id}`}
          </label>
        ))}
      </div>
      <div className="cloth-grid">
        <NumberField label="Pinned fraction from the top (0 to 1)" value={pin} onChange={setPin} />
        <NumberField label="Max distance (optional)" value={distance} onChange={setDistance} />
        <label className="cloth-field">
          Anchor bone (optional)
          <input className="nif-in" value={anchor} onChange={event => setAnchor(event.target.value)} />
        </label>
      </div>
      <button className="sidebar-action-btn" disabled={busy || !ready} onClick={generate}>Generate cloth</button>
    </section>
  );
}
