import * as THREE from 'three';
import { describe, expect, it, vi } from 'vitest';
import { attachPaintStroke, groundHeightAt } from '../viewport/cellPaintStroke';
import {
  DEFAULT_PALETTE_SETTINGS, PALETTE_STORAGE_KEY, loadPalettes, planPlacements, scatterPoints, strokePoints, surfaceAt,
  validateSettings, withPalette,
} from './objectPalette';

const sequence = (...values: number[]) => {
  let i = 0;
  return () => values[i++ % values.length];
};

describe('object palette', () => {
  it('loads only well formed palettes and entries from storage', () => {
    const stored = [
      { name: 'Rocks', entries: [{ formKey: '000111:A.esm', weight: 2 }, { formKey: '', weight: 1 }, { formKey: '000222:A.esm', weight: 0 }] },
      { name: ' ', entries: [] }, { entries: [] }, 'junk',
    ];
    expect(loadPalettes({ getItem: key => (key === PALETTE_STORAGE_KEY ? JSON.stringify(stored) : null) }))
      .toEqual([{ name: 'Rocks', entries: [{ formKey: '000111:A.esm', weight: 2 }] }]);
    expect(loadPalettes({ getItem: () => '{not json' })).toEqual([]);
    expect(withPalette([{ name: 'A', entries: [] }], { name: 'A', entries: [{ formKey: 'k', weight: 1 }] }))
      .toEqual([{ name: 'A', entries: [{ formKey: 'k', weight: 1 }] }]);
  });

  it('checks the ranges before anything is placed', () => {
    expect(validateSettings(DEFAULT_PALETTE_SETTINGS)).toBeNull();
    expect(validateSettings({ ...DEFAULT_PALETTE_SETTINGS, count: 201 })).toBe('Count must be a whole number from 1 to 200.');
    expect(validateSettings({ ...DEFAULT_PALETTE_SETTINGS, slopeMax: 95 })).toBe('Slope runs from 0 to 90 degrees.');
    expect(validateSettings({ ...DEFAULT_PALETTE_SETTINGS, yawMin: 90, yawMax: 10 })).toBe('Each range needs a maximum at least as large as its minimum.');
    expect(validateSettings({ ...DEFAULT_PALETTE_SETTINGS, spacing: NaN })).toBe('Every palette setting must be a number.');
  });

  it('scatters inside the radius and keeps the spacing between objects', () => {
    const points = scatterPoints({ x: 100, y: 100, z: 7 }, { ...DEFAULT_PALETTE_SETTINGS, count: 30, radius: 400, spacing: 60 }, Math.random);
    expect(points.length).toBeGreaterThan(0);
    for (const [i, p] of points.entries()) {
      expect(Math.hypot(p.x - 100, p.y - 100)).toBeLessThanOrEqual(400);
      expect(p.z).toBe(7);
      for (const q of points.slice(i + 1)) expect(Math.hypot(p.x - q.x, p.y - q.y)).toBeGreaterThanOrEqual(60);
    }
  });

  it('spaces a stroke evenly along every segment and offsets it across the stroke', () => {
    const s = { ...DEFAULT_PALETTE_SETTINGS, spacing: 50, radius: 10 };
    const points = strokePoints([{ x: 0, y: 0, z: 0 }, { x: 70, y: 0, z: 0 }, { x: 70, y: 80, z: 0 }], s, () => 1);
    expect(points.map(p => [Math.round(p.x), Math.round(p.y)])).toEqual([[0, 10], [50, 10], [60, 30], [60, 80]]);
    expect(strokePoints([], s, Math.random)).toEqual([]);
    expect(strokePoints([{ x: 0, y: 0, z: 0 }, { x: 100000, y: 0, z: 0 }], s, Math.random)).toHaveLength(200);
  });

  it('reads slope from the ground and turns the up axis onto the surface normal', () => {
    const tilt = 20 * Math.PI / 180;
    const ground = (x: number) => 100 + Math.tan(tilt) * x;
    const surface = surfaceAt(ground, 0, 0)!;
    expect(surface.slope).toBeCloseTo(20, 5);
    const up = new THREE.Vector3(0, 0, 1).applyEuler(new THREE.Euler(-surface.rx, -surface.ry, 0, 'XYZ'));
    expect(up.x).toBeCloseTo(-Math.sin(tilt), 5);
    expect(up.z).toBeCloseTo(Math.cos(tilt), 5);
    expect(surfaceAt(() => null, 0, 0)).toBeNull();
  });

  it('skips spots outside the slope range, aligns when asked and picks objects by weight', () => {
    const palette = { name: 'P', entries: [{ formKey: 'light', weight: 1 }, { formKey: 'heavy', weight: 3 }] };
    const steep = (x: number, y: number) => (x >= 1000 ? x * 2 : 50 + 0 * y);
    const s = { ...DEFAULT_PALETTE_SETTINGS, slopeMax: 30, alignToSlope: true, sink: 2, yawMin: 90, yawMax: 90, scaleMin: 2, scaleMax: 2 };
    const plan = planPlacements(palette, [{ x: 0, y: 0, z: 0 }, { x: 2000, y: 0, z: 0 }], s, steep, sequence(0.2, 0.5));
    expect(plan.skipped).toBe(1);
    expect(plan.placements).toHaveLength(1);
    const [placed] = plan.placements;
    expect(placed).toMatchObject({ baseFormKey: 'light', transform: { x: 0, y: 0, z: 48 }, scale: 2 });
    expect([placed.transform.rx, placed.transform.ry, placed.transform.rz - Math.PI / 2].every(n => Math.abs(n) < 1e-9)).toBe(true);
    expect(planPlacements(palette, [{ x: 0, y: 0, z: 9 }], s, null, () => 0.9).placements[0])
      .toMatchObject({ baseFormKey: 'heavy', transform: { z: 7, rx: 0, ry: 0 } });
  });
});

describe('paint stroke', () => {
  it('collects the points of a drag, turns orbit off while held and sends them once on release', () => {
    const dom = document.createElement('div');
    const controls = { enabled: true };
    const paint = vi.fn();
    let armed: typeof paint | null = paint;
    const detach = attachPaintStroke({
      dom, controls, pointAt: (x, y) => ({ x, y, z: 0 }), handler: () => armed, blocked: () => false,
    });
    dom.dispatchEvent(new MouseEvent('pointerdown', { button: 0, clientX: 1, clientY: 2 }));
    expect(controls.enabled).toBe(false);
    window.dispatchEvent(new MouseEvent('pointermove', { clientX: 3, clientY: 4 }));
    window.dispatchEvent(new MouseEvent('pointerup'));
    expect(controls.enabled).toBe(true);
    expect(paint).toHaveBeenCalledWith([{ x: 1, y: 2, z: 0 }, { x: 3, y: 4, z: 0 }]);
    window.dispatchEvent(new MouseEvent('pointermove', { clientX: 5, clientY: 6 }));
    window.dispatchEvent(new MouseEvent('pointerup'));
    expect(paint).toHaveBeenCalledTimes(1);
    dom.dispatchEvent(new MouseEvent('pointerdown', { button: 0, shiftKey: true }));
    armed = null;
    dom.dispatchEvent(new MouseEvent('pointerdown', { button: 0 }));
    expect(controls.enabled).toBe(true);
    detach();
  });

  it('finds the highest terrain below a point and ignores other meshes', () => {
    const plane = (z: number, terrain: boolean) => {
      const mesh = new THREE.Mesh(new THREE.PlaneGeometry(100, 100), new THREE.MeshBasicMaterial({ side: THREE.DoubleSide }));
      mesh.position.z = z;
      mesh.userData.terrainCell = terrain ? 'cell' : undefined;
      mesh.updateMatrixWorld();
      return mesh;
    };
    const raycaster = new THREE.Raycaster();
    expect(groundHeightAt(raycaster, [plane(30, false), plane(10, true)], 0, 0)).toBeCloseTo(10);
    expect(groundHeightAt(raycaster, [plane(10, true)], 500, 0)).toBeNull();
  });
});
