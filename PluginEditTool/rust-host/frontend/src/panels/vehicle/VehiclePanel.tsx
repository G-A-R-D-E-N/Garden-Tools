import { Car, X } from 'lucide-react';
import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import './VehiclePanel.css';
import { getNif } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import NifViewport from '../nif/NifViewport';
import VehicleParts from './VehicleParts';
import { VehicleInfoSection, VehicleModelSection, VehicleOutputSection, VehicleSeatsSection } from './VehicleSetup';
import { useVehiclePanel, type Combine, type Tool } from './useVehiclePanel';

const TOOLS: [Tool, string, string][] = [
  ['piece', 'Piece', 'Click to pick a connected piece'],
  ['paint', 'Paint', 'Drag over triangles; right-drag turns the view'],
  ['box', 'Box', 'Drag a rectangle; right-drag turns the view'],
  ['lasso', 'Lasso', 'Drag around triangles; right-drag turns the view'],
  ['seat', 'Seat', 'Click where the driver sits, then each passenger'],
  ['lamp', 'Lamp', 'Click each head lamp'],
];

export default function VehiclePanel({ onClose }: { onClose: () => void }) {
  const p = useVehiclePanel();
  const { confirm } = useDialogs();

  const requestClose = async () => {
    if (p.dirty && !await confirm({
      title: 'Discard unsaved vehicle project?', message: 'The parts and settings not saved to a project file will be lost.',
      confirmLabel: 'Discard', danger: true,
    })) return;
    onClose();
  };

  return (
    <div className="papyrus-overlay" onClick={() => void requestClose()}>
      <div className="papyrus-modal glass-panel nif-modal nif-modal-wide" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Car size={16} /> Vehicle Maker</span>
          <div className="papyrus-modes">
            {TOOLS.map(([id, label, title]) => (
              <button key={id} className={`papyrus-mode ${p.tool === id ? 'active' : ''}`} title={title}
                onClick={() => p.setTool(id)}>{label}</button>
            ))}
            <label>Picks
              <select aria-label="How picks combine" value={p.combine} onChange={e => p.setCombine(e.target.value as Combine)}>
                <option value="add">add</option>
                <option value="remove">remove</option>
                <option value="toggle">toggle</option>
                <option value="replace">replace</option>
              </select>
            </label>
            <label title="Box and lasso also take covered triangles">
              <input type="checkbox" checked={p.through} onChange={e => p.setThrough(e.target.checked)} /> Through
            </label>
            <button className="papyrus-mode" onClick={() => void p.mirrorSelection()} disabled={p.busy || !p.selection.middles.length}>
              Mirror
            </button>
            <button className="papyrus-mode" onClick={p.clearSelection} disabled={!p.selection.middles.length}>
              Clear ({p.selection.triangles.length})
            </button>
          </div>
          <button className="papyrus-close" onClick={() => void requestClose()} title="Close"><X size={16} /></button>
        </div>

        {!getNif() && <div className="papyrus-warn">NIF bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="papyrus-body nif-edit-body">
          <div className="papyrus-form nif-edit-sidebar vehicle-sidebar">
            <VehicleModelSection p={p} />
            <VehicleInfoSection p={p} />
            <VehicleParts p={p} />
            <VehicleSeatsSection p={p} />
            <VehicleOutputSection p={p} />
            <pre className="vehicle-log" role="log">{p.log.join('\n')}</pre>
          </div>
          <div className="papyrus-output nif-view-output">
            {p.geometry
              ? <NifViewport data={p.geometry} wireframe={false} textured={false} keepView
                  onPickVertex={p.onPickVertex} stroke={p.stroke} />
              : <div className="nif-view-empty">{p.busy ? 'Cutting the model…' : 'Load a vehicle model to start.'}</div>}
          </div>
        </div>
      </div>
    </div>
  );
}
