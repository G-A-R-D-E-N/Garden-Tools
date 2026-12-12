export type GizmoMode = 'translate' | 'rotate' | 'scale';
export type CellViewAction =
  | { kind: 'mode'; mode: GizmoMode }
  | { kind: 'snapGrid' }
  | { kind: 'snapAngle' }
  | { kind: 'snapOrientation' }
  | { kind: 'dropGround' }
  | { kind: 'settle' }
  | { kind: 'center' }
  | { kind: 'borders' }
  | { kind: 'space' };

export type CellViewKeyEvent = Pick<KeyboardEvent, 'key' | 'ctrlKey' | 'altKey' | 'shiftKey' | 'metaKey'>;

export type CellVisibilityKeyEvent = CellViewKeyEvent & Pick<KeyboardEvent, 'code'>;

export function cellVisibilityKey(e: CellVisibilityKeyEvent): 'hide' | 'unhide' | null {
  if (e.ctrlKey || e.metaKey) return null;
  if (e.altKey) return e.shiftKey && e.code === 'Digit1' ? 'unhide' : null;
  return e.key === '1' ? 'hide' : null;
}

export const AXIS_KEYS = ['x', 'y', 'z'] as const;
export type AxisKey = typeof AXIS_KEYS[number];

export function cellViewKey(e: CellViewKeyEvent): CellViewAction | null {
  const k = e.key.toLowerCase();
  if (e.metaKey) return null;
  if (k === 'z' && e.altKey && !e.ctrlKey && !e.shiftKey) return { kind: 'space' };
  if (k === 'q' && e.ctrlKey && !e.altKey && !e.shiftKey) return { kind: 'snapAngle' };
  if (k === 'q' && e.shiftKey && !e.ctrlKey && !e.altKey) return { kind: 'snapOrientation' };
  if (k === 'f' && e.altKey && !e.ctrlKey && !e.shiftKey) return { kind: 'settle' };
  if (e.ctrlKey || e.altKey || e.shiftKey) return null;
  switch (k) {
    case 'q': return { kind: 'snapGrid' };
    case 'f': return { kind: 'dropGround' };
    case 'c': return { kind: 'center' };
    case 'b': return { kind: 'borders' };
    case 'w': return { kind: 'mode', mode: 'rotate' };
    case 'e': return { kind: 'mode', mode: 'scale' };
    case 's': return { kind: 'mode', mode: 'scale' };
    default: return null;
  }
}

export function axisKeyOf(e: CellViewKeyEvent): AxisKey | null {
  if (e.ctrlKey || e.altKey || e.metaKey || e.shiftKey) return null;
  const k = e.key.toLowerCase();
  return k === 'x' || k === 'y' || k === 'z' ? k : null;
}

export function axisVisibility(held: ReadonlySet<AxisKey>): { x: boolean; y: boolean; z: boolean } {
  const any = held.size > 0;
  return { x: !any || held.has('x'), y: !any || held.has('y'), z: !any || held.has('z') };
}

export const CELL_VIEW_HOTKEYS: { keys: string; action: string }[] = [
  { keys: 'Click', action: 'Select a reference' },
  { keys: 'Ctrl+Click', action: 'Add or remove a reference from the selection' },
  { keys: 'Shift+Drag', action: 'Box select (add Ctrl to extend the selection)' },
  { keys: 'G', action: 'Move gizmo' },
  { keys: 'R or W', action: 'Rotate gizmo' },
  { keys: 'E or S', action: 'Scale gizmo (uniform)' },
  { keys: 'Hold X / Y / Z', action: 'Constrain the gizmo to one axis' },
  { keys: 'Alt+Z', action: 'Gizmo space: world or local' },
  { keys: 'Q', action: 'Snap to grid on or off' },
  { keys: 'Ctrl+Q', action: 'Snap to angle on or off' },
  { keys: 'Shift+Q', action: 'Snap the selection to the orientation of the reference under the cursor' },
  { keys: 'F', action: 'Drop the selection to the ground' },
  { keys: 'Alt+F', action: 'Settle the selection: let each object fall and tip until it rests on what is below it' },
  { keys: 'C', action: 'Centre the view on the selection' },
  { keys: 'Shift+F', action: 'Focus the view on the selection' },
  { keys: 'T', action: 'Top-down view' },
  { keys: 'Space+Drag', action: 'Pan the view' },
  { keys: 'B', action: 'Cell borders on or off' },
  { keys: '1 / Alt+Shift+1', action: 'Hide the selection / unhide all' },
  { keys: 'M', action: 'Markers on or off' },
  { keys: 'D', action: 'Clear the selection' },
  { keys: 'Delete / Ctrl+D', action: 'Delete / duplicate the whole selection' },
  { keys: 'Ctrl+C / Ctrl+V / Ctrl+Shift+V', action: 'Copy the selection / paste under the mouse (or at the view centre) / paste in place' },
  { keys: 'Ctrl+Z / Ctrl+Y', action: 'Undo / redo the last reference edit' },
  { keys: 'Ctrl+E', action: 'Navmesh edit mode on or off' },
];
