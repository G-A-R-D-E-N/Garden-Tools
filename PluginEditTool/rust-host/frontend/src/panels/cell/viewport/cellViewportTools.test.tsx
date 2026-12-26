import { afterEach, describe, expect, it, vi, beforeEach } from 'vitest';
import { cleanup, fireEvent, render, screen, renderHook } from '@testing-library/react';
import CellViewportToolbar from './CellViewportToolbar';
import { DEFAULT_CELL_TOOLS } from '../../../util/cellToolSettings';
import * as THREE from 'three';
import { type CellPlacedReference, type CellReferencesResult } from '../../../core/backend';
import { type CollisionGeo } from '../../../util/collisionGeometry';
import { collisionShapeGeometries, createCollisionOverlay } from './cellCollisionOverlay';
import { buildCellBorders, buildLightRadii, buildWaterPlane, CELL_SIZE, disposeOverlay, validWaterHeight, waterBounds } from './cellOverlays';
import useCellTransformCommit, { scaleChange, transformOf, type TransformCommitDeps } from '../patch/useCellTransformCommit';
import { envRefreshWarning, replyFailed } from '../patch/cellPatchTarget';

describe('CellViewportToolbar', () => {
  afterEach(cleanup);

  function setup(overrides: Partial<Parameters<typeof CellViewportToolbar>[0]> = {}) {
    const onMode = vi.fn();
    const onTools = vi.fn();
    render(<CellViewportToolbar mode="translate" onMode={onMode} tools={DEFAULT_CELL_TOOLS} onTools={onTools} selectionCount={0} exterior {...overrides} />);
    return { onMode, onTools };
  }

  describe('CellViewportToolbar', () => {
    it('shows the active mode and switches to scale', () => {
      const { onMode } = setup();
      expect(screen.getByRole('button', { name: 'Move' }).getAttribute('aria-pressed')).toBe('true');
      fireEvent.click(screen.getByRole('button', { name: 'Scale' }));
      expect(onMode).toHaveBeenCalledWith('scale');
    });
    it('toggles grid snap, space and the overlays through onTools', () => {
      const { onTools } = setup();
      fireEvent.click(screen.getByRole('button', { name: 'Grid' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ snapGrid: true }));
      fireEvent.click(screen.getByRole('button', { name: 'World' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ space: 'local' }));
      fireEvent.click(screen.getByRole('button', { name: 'Collision' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ collision: true }));
      fireEvent.click(screen.getByRole('button', { name: 'Light radius' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ lightRadius: true }));
      fireEvent.click(screen.getByRole('button', { name: 'Water' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ water: false }));
      fireEvent.click(screen.getByRole('button', { name: 'Borders' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ borders: false }));
    });
    it('sets how many cells load around the camera and turns distant land off', () => {
      const { onTools } = setup();
      const range = screen.getByLabelText('Cells loaded around the camera') as HTMLSelectElement;
      expect(range.value).toBe('1');
      expect([...range.options].map(o => o.text)).toEqual(
        ['This cell only', '1 cell around', '2 cells around', '3 cells around', '4 cells around']);
      fireEvent.change(range, { target: { value: '3' } });
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ worldRange: 3 }));
      fireEvent.click(screen.getByRole('button', { name: 'Distant land' }));
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ distantLand: false }));
    });
    it('leaves out the range picker and distant land in an interior cell', () => {
      setup({ exterior: false });
      expect(screen.queryByLabelText('Cells loaded around the camera')).toBeNull();
      expect(screen.queryByRole('button', { name: 'Distant land' })).toBeNull();
      expect(screen.getByRole('button', { name: 'Borders' })).toBeTruthy();
    });
    it('commits a grid size on blur and rejects text', () => {
      const { onTools } = setup();
      const input = screen.getByLabelText('Grid size') as HTMLInputElement;
      fireEvent.change(input, { target: { value: '32' } });
      fireEvent.blur(input);
      expect(onTools).toHaveBeenLastCalledWith(expect.objectContaining({ gridSize: 32 }));
      onTools.mockClear();
      fireEvent.change(input, { target: { value: '' } });
      fireEvent.blur(input);
      expect(onTools).not.toHaveBeenCalled();
    });
    it('opens the hotkey cheat sheet', () => {
      setup();
      expect(screen.queryByRole('table', { name: 'Cell viewport hotkeys' })).toBeNull();
      fireEvent.click(screen.getByRole('button', { name: 'Hotkeys' }));
      expect(screen.getByRole('table', { name: 'Cell viewport hotkeys' }).textContent).toContain('Ctrl+Q');
    });
    it('shows the selection count only for a multi selection', () => {
      setup({ selectionCount: 3 });
      expect(screen.getByText('3 selected')).toBeTruthy();
    });
  });
});

describe('cellCollisionOverlay', () => {
  const geo: CollisionGeo = {
    skipped: [],
    bodies: [{
      node: 'n', motion: 'static', transform: { t: [0, 0, 0], r: [1, 0, 0, 0, 1, 0, 0, 0, 1], s: 1 },
      shapes: [{ vertices: [0, 0, 0, 1, 0, 0, 0, 1, 0], triangles: [0, 1, 2] }, { vertices: [], triangles: [] }],
    }],
  };

  const ref = (x: number): CellPlacedReference => ({
    formKey: `${x}:T.esp`, recordType: 'REFR', baseFormKey: '1:T.esp', modelPath: 'm.nif',
    position: { x, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1,
  });

  const flush = () => new Promise(r => setTimeout(r, 0));

  describe('collisionShapeGeometries', () => {
    it('builds one geometry per non-empty shape', () => {
      expect(collisionShapeGeometries(geo)).toHaveLength(1);
    });
  });

  describe('createCollisionOverlay', () => {
    it('does not fetch until shown, then fetches each model path once', async () => {
      const load = vi.fn().mockResolvedValue(geo);
      const scene = new THREE.Scene();
      const overlay = createCollisionOverlay(scene, new THREE.Vector3(), load);
      overlay.setModels(new Map([['m.nif', [ref(1), ref(2)]]]));
      await flush();
      expect(load).not.toHaveBeenCalled();
      overlay.setVisible(true);
      overlay.setVisible(false);
      overlay.setVisible(true);
      await flush();
      expect(load).toHaveBeenCalledTimes(1);
      const group = scene.children[0];
      expect(group.visible).toBe(true);
      const inst = group.children[0] as THREE.InstancedMesh;
      expect(inst.count).toBe(2);
    });
    it('survives a loader failure and a missing model', async () => {
      const load = vi.fn().mockRejectedValue(new Error('no collision'));
      const scene = new THREE.Scene();
      const overlay = createCollisionOverlay(scene, new THREE.Vector3(), load);
      overlay.setVisible(true);
      overlay.setModels(new Map([['x.nif', [ref(1)]]]));
      await flush();
      expect(scene.children[0].children).toHaveLength(0);
    });
    it('removes itself from the scene on dispose and ignores late loads', async () => {
      let resolve!: (g: CollisionGeo) => void;
      const load = vi.fn(() => new Promise<CollisionGeo>(r => { resolve = r; }));
      const scene = new THREE.Scene();
      const overlay = createCollisionOverlay(scene, new THREE.Vector3(), load);
      overlay.setVisible(true);
      overlay.setModels(new Map([['m.nif', [ref(1)]]]));
      const group = scene.children[0];
      overlay.dispose();
      resolve(geo);
      await flush();
      expect(scene.children).toHaveLength(0);
      expect(group.children).toHaveLength(0);
    });
  });
});

describe('cellOverlays', () => {
  const ref = (x: number, radius: number | null): CellPlacedReference => ({
    formKey: `0001${x}:Test.esp`, recordType: 'REFR', baseFormKey: '000001:Test.esp', modelPath: null,
    position: { x, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale: 1,
    light: radius === null ? null : { radius, color: { r: 1, g: 1, b: 1 } },
  });

  describe('validWaterHeight', () => {
    it('rejects the no-water sentinel and bad values', () => {
      expect(validWaterHeight(-2147483648)).toBeNull();
      expect(validWaterHeight(3.4e38)).toBeNull();
      expect(validWaterHeight(Number.NaN)).toBeNull();
      expect(validWaterHeight(undefined)).toBeNull();
      expect(validWaterHeight(-128)).toBe(-128);
      expect(validWaterHeight(0)).toBe(0);
    });
  });

  describe('buildLightRadii', () => {
    it('makes one sphere per lit reference at its radius and offsets by the world centre', () => {
      const group = buildLightRadii([ref(100, 64), ref(200, null), ref(300, 0), ref(400, 32)], new THREE.Vector3(50, 0, 0))!;
      expect(group.children).toHaveLength(2);
      expect(group.children[0].position.x).toBe(50);
      expect(group.children[0].scale.x).toBe(64);
      expect(group.children[1].scale.x).toBe(32);
    });
    it('is null when no reference carries a light', () => {
      expect(buildLightRadii([ref(1, null)], new THREE.Vector3())).toBeNull();
    });
  });

  describe('buildCellBorders', () => {
    it('spans exactly one cell in world space, shifted by the world centre', () => {
      const lines = buildCellBorders(2, -1, new THREE.Vector3(100, 200, 0), -500, 500)!;
      const box = new THREE.Box3().setFromBufferAttribute(lines.geometry.getAttribute('position') as THREE.BufferAttribute);
      expect(box.min.x).toBe(2 * CELL_SIZE - 100);
      expect(box.max.x).toBe(3 * CELL_SIZE - 100);
      expect(box.min.y).toBe(-CELL_SIZE - 200);
      expect(box.max.y).toBe(-200);
      expect(box.min.z).toBe(-500);
      expect(box.max.z).toBe(500);
    });
    it('is null for an interior cell without a grid', () => {
      expect(buildCellBorders(null, null, new THREE.Vector3(), 0, 1)).toBeNull();
      expect(buildCellBorders(undefined, 3, new THREE.Vector3(), 0, 1)).toBeNull();
    });
  });

  describe('water', () => {
    it('buildWaterPlane sits at the height and covers the bounds', () => {
      const plane = buildWaterPlane(-64, { minX: 0, minY: 0, maxX: 4096, maxY: 4096 }, new THREE.Vector3(1000, 1000, 100))!;
      expect(plane.position.toArray()).toEqual([1048, 1048, -164]);
      expect((plane.geometry as THREE.PlaneGeometry).parameters.width).toBe(4096);
    });
    it('buildWaterPlane is null without a height', () => {
      expect(buildWaterPlane(null, { minX: 0, minY: 0, maxX: 1, maxY: 1 }, new THREE.Vector3())).toBeNull();
    });
    it('waterBounds is the grid cell for exteriors and a padded extent otherwise', () => {
      expect(waterBounds(1, 2, { minX: 0, minY: 0, maxX: 1, maxY: 1 })).toEqual({
        minX: CELL_SIZE, minY: 2 * CELL_SIZE, maxX: 2 * CELL_SIZE, maxY: 3 * CELL_SIZE,
      });
      expect(waterBounds(null, null, { minX: 0, minY: 0, maxX: 4000, maxY: 400 })).toEqual({
        minX: -1000, minY: -256, maxX: 5000, maxY: 656,
      });
    });
  });

  describe('disposeOverlay', () => {
    it('runs the dispose hook and detaches from the parent, and tolerates null', () => {
      const parent = new THREE.Group();
      const child = new THREE.Group();
      const dispose = vi.fn();
      child.userData.dispose = dispose;
      parent.add(child);
      disposeOverlay(child);
      expect(dispose).toHaveBeenCalledOnce();
      expect(parent.children).toHaveLength(0);
      expect(() => disposeOverlay(null)).not.toThrow();
    });
  });
});

describe('useCellTransformCommit', () => {
  const make = (key: string, x: number, scale = 1): CellPlacedReference => ({
    formKey: key, recordType: 'REFR', baseFormKey: '1:T.esp', modelPath: null,
    position: { x, y: 0, z: 0 }, rotation: { x: 0, y: 0, z: 0 }, scale,
  });

  function setup(opts: { failWrite?: boolean; failSave?: boolean; spline?: boolean; session?: boolean } = {}) {
    const originals = [make('A', 0), make('B', 10)];
    if (opts.spline) {
      originals[0] = { ...originals[0], splineConnections: ['S'] };
      originals[1] = { ...originals[1], splineConnections: ['W'] };
      originals.push({ ...make('S', 5), splineConnections: ['A'], spline: { slack: 0.1, thickness: 4, halfExtents: { x: 5, y: 0, z: 0 }, windDetachedEnd: false } } as CellPlacedReference);
    }
    const result = { cellFormKey: 'C', references: originals } as unknown as CellReferencesResult;
    const calls: string[] = [];
    let setCalls = 0;
    type Edit = { formKey: string; changes: { transform: { x: number }; scale?: number | null } };
    const cell = {
      EditPlacedReferences: vi.fn<(patch: string, edits: Edit[], session?: number) => Promise<string>>(async (_p, edits) => {
        calls.push(edits.map(e => `${e.formKey} ${e.changes.transform.x} ${e.changes.scale}`).join(', '));
        return opts.failWrite ? 'Error: could not write' : '{"ok":true,"editStamp":"7:2"}';
      }),
      UndoCellEdit: vi.fn<(patch: string, session?: number, stamp?: string) => Promise<string>>(async () => { calls.push('undo'); return '{"undoCount":0}'; }),
    };
    const backend = {
      SavePlugin: vi.fn(async () => { calls.push('save'); return opts.failSave ? 'Error: disk full' : 'saved'; }),
      OpenPlugin: opts.session ? vi.fn(async () => '{"sessionId":7}') : undefined,
    };
    const deps = {
      getCell: () => cell, getBackend: () => backend,
      activeCellKey: { current: 'C' }, loadSeq: { current: 1 }, activeResult: { current: result }, busyRef: { current: false },
      appendLog: vi.fn(), exclusive: vi.fn((run: () => Promise<boolean>) => run()),
      ensurePatch: vi.fn(async () => 'Patch.esp'), refreshEditCounts: vi.fn(async () => undefined),
      setResult: vi.fn(() => { setCalls++; }), setSelected: vi.fn(), setRefRevision: vi.fn(),
      reloadReferences: vi.fn(async () => undefined),
    } as unknown as TransformCommitDeps;
    const { result: hook } = renderHook(() => useCellTransformCommit(deps));
    return { commit: hook.current, cell, backend, deps, calls, originals, setCalls: () => setCalls };
  }

  beforeEach(() => vi.clearAllMocks());

  describe('scaleChange', () => {
    it('reports only real changes and maps 1 to a cleared scale', () => {
      expect(scaleChange(1, 1)).toBeNull();
      expect(scaleChange(1.5, 1)).toEqual({ scale: 1.5 });
      expect(scaleChange(1, 2)).toEqual({ scale: null });
    });
    it('transformOf copies position and rotation', () => {
      expect(transformOf(make('A', 5))).toEqual({ x: 5, y: 0, z: 0, rx: 0, ry: 0, rz: 0 });
    });
  });

  describe('replyFailed', () => {
    it('reads the error fields of a JSON reply, not the text of its paths', () => {
      expect(replyFailed('{"ok":true,"path":"C:/Mods/FailSafe/Error.esp","plugin":"Choose.esp"}')).toBe(false);
      expect(replyFailed('{"ok":false}')).toBe(true);
      expect(replyFailed('{"error":"PluginNotOpen"}')).toBe(true);
      expect(replyFailed('{"status":"error"}')).toBe(true);
    });
    it('keeps the text test for plain replies', () => {
      expect(replyFailed('Error: could not write')).toBe(true);
      expect(replyFailed('saved')).toBe(false);
    });
    it('picks out the data reload warning of a successful save', () => {
      expect(envRefreshWarning('{"ok":true,"envRefreshWarning":"reload failed"}')).toBe('reload failed');
      expect(envRefreshWarning('{"ok":true}')).toBeNull();
      expect(envRefreshWarning('saved')).toBeNull();
    });
  });

  describe('useCellTransformCommit', () => {
    it('sends the transform each move was made from', async () => {
      const t = setup();
      await t.commit([make('A', 100)]);
      expect(t.cell.EditPlacedReferences.mock.calls[0][1][0].changes).toEqual({
        transform: transformOf(make('A', 100)), shownTransform: transformOf(make('A', 0)),
      });
    });
    it('writes a batch in one exclusive section with one plugin save', async () => {
      const t = setup();
      await t.commit([make('A', 100), make('B', 110)]);
      expect(t.deps.exclusive).toHaveBeenCalledTimes(1);
      expect(t.calls).toEqual(['A 100 undefined, B 110 undefined', 'save']);
      expect(t.deps.setRefRevision).toHaveBeenCalled();
      expect(t.setCalls()).toBe(1);
    });
    it('writes a scale change with the move', async () => {
      const t = setup();
      await t.commit([make('A', 0, 2)]);
      expect(t.calls).toEqual(['A 0 2', 'save']);
    });
    it('clears XSCL when the scale returns to one', async () => {
      const t = setup();
      t.originals[0].scale = 2;
      await t.commit([make('A', 0, 1)]);
      expect(t.calls).toEqual(['A 0 null', 'save']);
    });
    it('has nothing to undo and reads the cell again when the batch is refused', async () => {
      const t = setup({ failWrite: true });
      await t.commit([make('A', 100), make('B', 110)]);
      expect(t.calls).toEqual(['A 100 undefined, B 110 undefined']);
      expect(t.backend.SavePlugin).not.toHaveBeenCalled();
      expect(t.deps.reloadReferences).toHaveBeenCalledTimes(1);
      expect(t.deps.setRefRevision).not.toHaveBeenCalled();
    });
    it('leaves another loaded cell alone when the batch is refused', async () => {
      const t = setup();
      t.cell.EditPlacedReferences.mockImplementation(async () => {
        (t.deps.loadSeq as { current: number }).current = 2;
        return 'Error: could not write';
      });
      await t.commit([make('A', 100), make('B', 110)]);
      expect(t.deps.reloadReferences).not.toHaveBeenCalled();
    });
    it('undoes the one batch entry in its session, named by its stamp, when the save fails', async () => {
      const t = setup({ failSave: true, session: true });
      await t.commit([make('A', 100), make('B', 110)]);
      expect(t.backend.OpenPlugin).toHaveBeenCalledExactlyOnceWith('Patch.esp');
      expect(t.cell.EditPlacedReferences.mock.calls[0][2]).toBe(7);
      expect(t.cell.UndoCellEdit).toHaveBeenCalledExactlyOnceWith('Patch.esp', 7, '7:2');
      expect(t.deps.reloadReferences).toHaveBeenCalledTimes(1);
      expect(t.deps.setRefRevision).not.toHaveBeenCalled();
    });
    it('does nothing for references that are not in the loaded cell', async () => {
      const t = setup();
      await t.commit([make('Z', 5)]);
      expect(t.deps.exclusive).not.toHaveBeenCalled();
    });
    it('refuses while another edit is running', async () => {
      const t = setup();
      (t.deps.busyRef as { current: boolean }).current = true;
      await t.commit([make('A', 100)]);
      expect(t.cell.EditPlacedReferences).not.toHaveBeenCalled();
      expect(t.deps.appendLog).toHaveBeenCalled();
    });
    it('reloads the cell after a move when a spline may follow the moved end', async () => {
      const plain = setup();
      await plain.commit([make('A', 100)]);
      expect(plain.deps.reloadReferences).not.toHaveBeenCalled();
      const wired = setup({ spline: true });
      await wired.commit([make('A', 100)]);
      expect(wired.deps.reloadReferences).toHaveBeenCalledTimes(1);
      const outside = setup({ spline: true });
      await outside.commit([make('B', 100)]);
      expect(outside.deps.reloadReferences).toHaveBeenCalledTimes(1);
      const self = setup({ spline: true });
      await self.commit([make('S', 50)]);
      expect(self.deps.reloadReferences).not.toHaveBeenCalled();
    });
    it('stops when no patch plugin is chosen', async () => {
      const t = setup();
      (t.deps.ensurePatch as ReturnType<typeof vi.fn>).mockResolvedValue(null);
      await t.commit([make('A', 100)]);
      expect(t.cell.EditPlacedReferences).not.toHaveBeenCalled();
      expect(t.deps.setRefRevision).not.toHaveBeenCalled();
    });
  });
});
