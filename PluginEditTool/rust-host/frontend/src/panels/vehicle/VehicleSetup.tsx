import { useEffect, useState } from 'react';
import { getNif } from '../../core/backend';
import { holdUnsaved } from '../../core/unsavedWork';
import NifFbxImport from '../nif/NifFbxImport';
import { OptionalNumber } from './VehicleParts';
import type { VehiclePanelModel } from './useVehiclePanel';
import { VEHICLE_TYPES, type VehicleInfo, type VehicleType } from './vehicleModel';

const point = (value: number[]) => value.map(n => n.toFixed(1)).join(', ');

export function VehicleModelSection({ p }: { p: VehiclePanelModel }) {
  const [fbx, setFbx] = useState('');
  const [outNif, setOutNif] = useState('');
  const [material, setMaterial] = useState('');
  const browse = (title: string, filter: string, set: (path: string) => void, save?: boolean) => async () => {
    const nif = getNif();
    if (!nif) return;
    const path = save ? await nif.BrowseForSave(title, filter) : await nif.BrowseForFile(title, filter);
    if (path) set(path);
  };
  return (
    <section>
      <h4>Model</h4>
      <div className="vehicle-path">{p.project.source || 'No model loaded'}</div>
      <div className="vehicle-row">
        <button className="sidebar-action-btn" onClick={() => void p.browseModel()} disabled={p.busy}>Load NIF…</button>
        <button className="sidebar-action-btn" onClick={() => void p.openProject()} disabled={p.busy}>Open project…</button>
        <button className="sidebar-action-btn" onClick={() => void p.saveProject()} disabled={p.busy || !p.project.source}>
          Save project
        </button>
        <button className="sidebar-action-btn" onClick={() => void p.findExisting()} disabled={p.busy || !p.project.source}>
          Open existing vehicle
        </button>
      </div>
      {p.matches && (p.matches.length === 0
        ? <p>No catalog under F4SE/Plugins/B21_Vehicles names this model.</p>
        : <ul>{p.matches.map(match => (
          <li key={`${match.path}|${match.key}`}>
            <button className="sidebar-action-btn" onClick={() => void p.openExisting(match)}>{match.editor_id || match.key}</button>
            <small> {match.path}</small>
          </li>
        ))}</ul>)}
      <details>
        <summary>Start from an FBX model</summary>
        <div className="vehicle-row">
          <button className="sidebar-action-btn" onClick={browse('Select an FBX model', 'FBX model (*.fbx)|*.fbx', setFbx)}>FBX…</button>
          <span className="vehicle-path">{fbx}</span>
        </div>
        <div className="vehicle-row">
          <button className="sidebar-action-btn" onClick={browse('Save NIF as', 'NIF mesh (*.nif)|*.nif', setOutNif, true)}>
            NIF to write…
          </button>
          <span className="vehicle-path">{outNif}</span>
        </div>
        <label className="papyrus-field">
          <span>Material (.bgsm)</span>
          <input type="text" value={material} onChange={e => setMaterial(e.target.value)} />
        </label>
        <NifFbxImport fbxPath={fbx} outNif={outNif} skeleton="" material={material} texDiffuse="" texNormal="" collision="none"
          appendLog={line => p.note([line])}
          onResult={text => {
            p.note([text]);
            if (/RESULT: import FBX OK/.test(text)) void p.loadModel(outNif);
          }} />
      </details>
    </section>
  );
}

export function VehicleInfoSection({ p }: { p: VehiclePanelModel }) {
  const info = p.project.vehicle;
  const set = (patch: Partial<VehicleInfo>) => p.setProject(current => ({ ...current, vehicle: { ...current.vehicle, ...patch } }));
  const [entry, setEntry] = useState<string | null>(null);
  const [entryError, setEntryError] = useState('');
  const hasDraft = entry !== null;
  useEffect(() => (hasDraft ? holdUnsaved('vehicle', 'vehicle catalog JSON draft') : undefined), [hasDraft]);
  const applyEntry = () => {
    if (entry === null) return;
    try {
      const parsed: unknown = JSON.parse(entry);
      if (!parsed || typeof parsed !== 'object' || Array.isArray(parsed)) throw new Error('The entry must be a JSON object');
      set({ entry: parsed as Record<string, unknown> });
      setEntry(null);
      setEntryError('');
    } catch (error) {
      setEntryError(error instanceof Error ? error.message : String(error));
    }
  };
  const field = (label: string, key: 'name' | 'id' | 'plugin', placeholder: string) => (
    <label className="papyrus-field">
      <span>{label}</span>
      <input type="text" value={info[key]} placeholder={placeholder} onChange={e => set({ [key]: e.target.value })} />
    </label>
  );
  return (
    <section>
      <h4>Vehicle</h4>
      {field('Name', 'name', 'Shown in game')}
      {field('ID', 'id', 'Letters, digits and _')}
      {field('Plugin', 'plugin', 'MyVehicle.esp')}
      <label className="papyrus-field">
        <span>Type</span>
        <select value={info.type} onChange={e => set({ type: e.target.value as VehicleType })}>
          {VEHICLE_TYPES.map(type => <option key={type} value={type}>{type}</option>)}
        </select>
      </label>
      <details>
        <summary>Catalog entry (advanced JSON)</summary>
        <textarea aria-label="Catalog entry JSON" rows={10} value={entry ?? JSON.stringify(info.entry, null, 2)}
          onChange={e => setEntry(e.target.value)} onBlur={applyEntry} />
        {entryError && <p className="vehicle-error">{entryError}</p>}
      </details>
    </section>
  );
}

export function VehicleSeatsSection({ p }: { p: VehiclePanelModel }) {
  const { driver_seat: driver, passenger_seats: passengers, lamps, seat_drop, lamp_radius, collision_shapes } = p.project;
  const set = p.setProject;
  const chosen = new Set(collision_shapes);
  return (
    <section>
      <h4>Seats and lamps</h4>
      <ul className="vehicle-points">
        {driver && (
          <li>Driver {point(driver)}
            <button onClick={() => set(c => ({ ...c, driver_seat: c.passenger_seats[0], passenger_seats: c.passenger_seats.slice(1) }))}>✕</button>
          </li>
        )}
        {passengers.map((seat, i) => (
          <li key={i}>Passenger {point(seat)}
            <button onClick={() => set(c => ({ ...c, passenger_seats: c.passenger_seats.filter((_, n) => n !== i) }))}>✕</button>
          </li>
        ))}
        {lamps.map((lamp, i) => (
          <li key={`lamp${i}`}>Lamp {point(lamp)}
            <button onClick={() => set(c => ({ ...c, lamps: c.lamps.filter((_, n) => n !== i) }))}>✕</button>
          </li>
        ))}
      </ul>
      <OptionalNumber label="Seat drop to the marker" value={seat_drop} onChange={value => set(c => ({ ...c, seat_drop: value }))} />
      <OptionalNumber label="Lamp radius" value={lamp_radius} onChange={value => set(c => ({ ...c, lamp_radius: value }))} />
      {!!p.cut?.surfaces.length && (
        <details>
          <summary>Collision shapes ({chosen.size || 'all'})</summary>
          {p.cut.surfaces.map(surface => (
            <label key={surface.block}>
              <input type="checkbox" checked={chosen.has(surface.block)} onChange={e => set(c => ({
                ...c,
                collision_shapes: e.target.checked
                  ? [...c.collision_shapes, surface.block] : c.collision_shapes.filter(block => block !== surface.block),
              }))} /> {surface.name}
            </label>
          ))}
        </details>
      )}
    </section>
  );
}

export function VehicleOutputSection({ p }: { p: VehiclePanelModel }) {
  const opened = p.project.vehicle.opened && !!p.project.vehicle.catalog_path;
  return (
    <section>
      <h4>Export</h4>
      <div className="vehicle-row">
        <button className="sidebar-action-btn" onClick={() => void p.browseFolder()}>Output folder…</button>
        <span className="vehicle-path">{p.outputFolder}</span>
      </div>
      <div className="vehicle-row">
        <button className="sidebar-action-btn" onClick={() => void p.browseChairs()}>Chair plugin…</button>
        <span className="vehicle-path">{p.chairPlugin}</span>
      </div>
      <label className="papyrus-field">
        <span>Single-seat chair to copy (EditorID)</span>
        <input type="text" value={p.chairId} onChange={e => p.setChairId(e.target.value)} />
      </label>
      <div className="vehicle-row">
        <button className="papyrus-run" onClick={() => void p.exportVehicle()} disabled={p.busy || !p.project.source}>
          Export vehicle
        </button>
        <button className="sidebar-action-btn" onClick={() => void p.exportFbx()} disabled={p.busy || !p.project.source}>
          Export FBX…
        </button>
        {opened && (
          <button className="sidebar-action-btn" onClick={() => void p.saveEntry()} disabled={p.busy}>Save catalog entry</button>
        )}
      </div>
    </section>
  );
}
