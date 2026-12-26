import { useState } from 'react';
import {
  ANGLE_STEP_MAX, ANGLE_STEP_MIN, GRID_SIZE_MAX, GRID_SIZE_MIN,
} from '../../../util/cellSnap';
import {
  WORLD_RANGE_MAX, WORLD_RANGE_MIN, withToolValue, type CellToolFlag, type CellToolSettings,
} from '../../../util/cellToolSettings';
import { CELL_VIEW_HOTKEYS, type GizmoMode } from '../../../util/cellViewKeys';
import './CellViewportToolbar.css';

const MODES: { mode: GizmoMode; label: string; hint: string }[] = [
  { mode: 'translate', label: 'Move', hint: 'Move gizmo (G)' },
  { mode: 'rotate', label: 'Rotate', hint: 'Rotate gizmo (R or W)' },
  { mode: 'scale', label: 'Scale', hint: 'Uniform scale gizmo (E or S)' },
];

const TOGGLES: { key: CellToolFlag; label: string; hint: string }[] = [
  { key: 'collision', label: 'Collision', hint: 'Show collision shapes' },
  { key: 'lightRadius', label: 'Light radius', hint: 'Show light radius spheres' },
  { key: 'water', label: 'Water', hint: 'Show the water plane' },
  { key: 'borders', label: 'Borders', hint: 'Show cell borders (B)' },
  { key: 'distantLand', label: 'Distant land', hint: 'Show the land beyond the loaded cells' },
  { key: 'navmesh', label: 'Navmesh', hint: 'Show the cell navmesh (Ctrl+E edits it)' },
];

const WORLD_ONLY = new Set<CellToolFlag>(['distantLand']);

const WORLD_RANGES = Array.from({ length: WORLD_RANGE_MAX - WORLD_RANGE_MIN + 1 }, (_, i) => WORLD_RANGE_MIN + i);

const worldRangeLabel = (range: number): string =>
  range === 0 ? 'This cell only' : `${range} cell${range === 1 ? '' : 's'} around`;

function NumberField({ label, value, min, max, onCommit }: {
  label: string; value: number; min: number; max: number; onCommit: (value: number) => void;
}) {
  return (
    <input
      key={value}
      className="cell-tool-number"
      type="number"
      aria-label={label}
      title={label}
      min={min}
      max={max}
      step="any"
      defaultValue={value}
      onBlur={e => {
        const next = Number(e.currentTarget.value);
        if (e.currentTarget.value.trim() !== '' && Number.isFinite(next)) onCommit(next);
        else e.currentTarget.value = String(value);
      }}
      onKeyDown={e => { if (e.key === 'Enter') e.currentTarget.blur(); }}
    />
  );
}

export function CellHotkeySheet() {
  return (
    <table className="cell-tool-sheet" aria-label="Cell viewport hotkeys">
      <tbody>
        {CELL_VIEW_HOTKEYS.map(h => (
          <tr key={h.keys}><td><kbd>{h.keys}</kbd></td><td>{h.action}</td></tr>
        ))}
      </tbody>
    </table>
  );
}

export default function CellViewportToolbar({ mode, onMode, tools, onTools, selectionCount, exterior }: {
  mode: GizmoMode;
  onMode: (mode: GizmoMode) => void;
  tools: CellToolSettings;
  onTools: (next: CellToolSettings) => void;
  selectionCount: number;
  exterior: boolean;
}) {
  const [sheet, setSheet] = useState(false);
  const flag = (key: CellToolFlag, value: boolean) => onTools(withToolValue(tools, key, value));
  return (
    <div className="cell-tool-bar">
      <div className="cell-tool-row">
        {MODES.map(m => (
          <button key={m.mode} type="button" className="papyrus-copy" aria-pressed={mode === m.mode} title={m.hint} onClick={() => onMode(m.mode)}>
            {m.label}
          </button>
        ))}
        <button
          type="button"
          className="papyrus-copy"
          aria-pressed={tools.space === 'local'}
          title="Gizmo space (Alt+Z)"
          onClick={() => onTools(withToolValue(tools, 'space', tools.space === 'local' ? 'world' : 'local'))}
        >
          {tools.space === 'local' ? 'Local' : 'World'}
        </button>
        <button type="button" className="papyrus-copy" aria-pressed={tools.snapGrid} title="Snap to grid (Q)" onClick={() => flag('snapGrid', !tools.snapGrid)}>
          Grid
        </button>
        <NumberField label="Grid size" value={tools.gridSize} min={GRID_SIZE_MIN} max={GRID_SIZE_MAX} onCommit={v => onTools(withToolValue(tools, 'gridSize', v))} />
        <button type="button" className="papyrus-copy" aria-pressed={tools.snapAngle} title="Snap to angle (Ctrl+Q)" onClick={() => flag('snapAngle', !tools.snapAngle)}>
          Angle
        </button>
        <NumberField label="Angle step in degrees" value={tools.angleStep} min={ANGLE_STEP_MIN} max={ANGLE_STEP_MAX} onCommit={v => onTools(withToolValue(tools, 'angleStep', v))} />
      </div>
      <div className="cell-tool-row">
        {TOGGLES.filter(t => exterior || !WORLD_ONLY.has(t.key)).map(t => (
          <button key={t.key} type="button" className="papyrus-copy" aria-pressed={tools[t.key]} title={t.hint} onClick={() => flag(t.key, !tools[t.key])}>
            {t.label}
          </button>
        ))}
        {exterior && <select
          className="cell-tool-number cell-tool-range"
          aria-label="Cells loaded around the camera"
          title="How many cells of objects and ground load around the camera"
          value={tools.worldRange}
          onChange={e => onTools(withToolValue(tools, 'worldRange', Number(e.currentTarget.value)))}
        >
          {WORLD_RANGES.map(range => <option key={range} value={range}>{worldRangeLabel(range)}</option>)}
        </select>}
        <button type="button" className="papyrus-copy" aria-pressed={sheet} title="Hotkey cheat sheet" onClick={() => setSheet(s => !s)}>
          Hotkeys
        </button>
        {selectionCount > 1 && <span className="cell-tool-count">{selectionCount} selected</span>}
      </div>
      {sheet && <div className="cell-tool-sheet-wrap"><CellHotkeySheet /></div>}
    </div>
  );
}
