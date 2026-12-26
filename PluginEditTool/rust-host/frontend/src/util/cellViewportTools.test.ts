import { describe, expect, it, beforeEach } from 'vitest';
import * as THREE from 'three';
import { bottomOffsetOf, DROP_LIFT, dropPositionZ, dropToGroundZ } from './cellDropGround';
import { applyPivotDelta, poseKey, poseQuaternion, quaternionToRotation, uniformScaleFactor, type RefPose } from './cellGroupTransform';
import { isMarqueeDrag, marqueeRect, mergeSelection, pointsInRect, primaryOf, toggleSelection } from './cellMarquee';
import { angleSnapRadians, snapMove, snapPoint, snapValue } from './cellSnap';
import { CELL_TOOL_STORAGE_KEY, DEFAULT_CELL_TOOLS, parseCellToolSettings, withToolValue } from './cellToolSettings';
import { axisKeyOf, axisVisibility, CELL_VIEW_HOTKEYS, cellViewKey, cellVisibilityKey, type AxisKey } from './cellViewKeys';

describe('cellDropGround', () => {
  function floor(z: number, id: string) {
    const mesh = new THREE.Mesh(new THREE.PlaneGeometry(100, 100), new THREE.MeshBasicMaterial({ side: THREE.DoubleSide }));
    mesh.position.set(0, 0, z);
    mesh.userData.id = id;
    mesh.updateMatrixWorld(true);
    return mesh;
  }

  describe('dropToGroundZ', () => {
    it('returns the height of the first surface below the lifted pivot', () => {
      const near = floor(10, 'near');
      const far = floor(-50, 'far');
      expect(dropToGroundZ(new THREE.Vector3(0, 0, 30), [far, near], () => false)).toBeCloseTo(10);
    });
    it('skips hits the caller rejects and falls through to the next surface', () => {
      const own = floor(10, 'own');
      const ground = floor(-50, 'ground');
      const skip = (h: THREE.Intersection) => h.object.userData.id === 'own';
      expect(dropToGroundZ(new THREE.Vector3(0, 0, 30), [own, ground], skip)).toBeCloseTo(-50);
    });
    it('ignores a surface above the lifted pivot', () => {
      const ceiling = floor(30 + DROP_LIFT + 5, 'ceiling');
      expect(dropToGroundZ(new THREE.Vector3(0, 0, 30), [ceiling], () => false)).toBeNull();
    });
    it('returns null when nothing is below or the ray misses', () => {
      expect(dropToGroundZ(new THREE.Vector3(0, 0, 0), [], () => false)).toBeNull();
      expect(dropToGroundZ(new THREE.Vector3(500, 500, 0), [floor(-5, 'off')], () => false)).toBeNull();
    });
  });

  describe('bottomOffsetOf', () => {
    const box = new THREE.Box3(new THREE.Vector3(-1, -1, -4), new THREE.Vector3(1, 1, 6));
    it('is the lowest model corner scaled', () => {
      expect(bottomOffsetOf(box, new THREE.Quaternion(), 2)).toBeCloseTo(-8);
    });
    it('follows the rotation', () => {
      const flipped = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(1, 0, 0), Math.PI);
      expect(bottomOffsetOf(box, flipped, 1)).toBeCloseTo(-6);
    });
    it('is zero without bounds', () => {
      expect(bottomOffsetOf(undefined, new THREE.Quaternion(), 1)).toBe(0);
      expect(bottomOffsetOf(new THREE.Box3(), new THREE.Quaternion(), 1)).toBe(0);
    });
  });

  describe('dropPositionZ', () => {
    it('rests the lowest corner on the hit', () => {
      expect(dropPositionZ(10, -8)).toBe(18);
      expect(dropPositionZ(10, 3)).toBe(7);
    });
  });
});

describe('cellGroupTransform', () => {
  const pose = (x: number, y: number, z: number, rz = 0, scale = 1): RefPose => ({
    position: { x, y, z }, rotation: { x: 0, y: 0, z: rz }, scale,
  });

  describe('rotation conversion', () => {
    it('round trips the FO4 rotation convention', () => {
      const r = { x: 0.3, y: -0.5, z: 1.1 };
      const back = quaternionToRotation(poseQuaternion(r));
      expect(back.x).toBeCloseTo(r.x);
      expect(back.y).toBeCloseTo(r.y);
      expect(back.z).toBeCloseTo(r.z);
    });
  });

  describe('applyPivotDelta', () => {
    const identity = new THREE.Quaternion();
    it('a pure move shifts every member by the same offset and keeps rotation exactly', () => {
      const member: RefPose = { position: { x: 100, y: 0, z: 0 }, rotation: { x: 0.3, y: -0.5, z: 1.1 }, scale: 1 };
      const out = applyPivotDelta(
        member, { position: { x: 0, y: 0, z: 0 }, quaternion: identity },
        { position: { x: 10, y: 20, z: 30 }, quaternion: identity }, 1);
      expect(out.position).toEqual({ x: 110, y: 20, z: 30 });
      expect(out.rotation).toEqual(member.rotation);
      expect(out.scale).toBe(1);
    });
    it('a rotation turns members about the pivot', () => {
      const quarter = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 0, 1), Math.PI / 2);
      const out = applyPivotDelta(
        pose(10, 0, 0), { position: { x: 0, y: 0, z: 0 }, quaternion: identity },
        { position: { x: 0, y: 0, z: 0 }, quaternion: quarter }, 1);
      expect(out.position.x).toBeCloseTo(0);
      expect(out.position.y).toBeCloseTo(10);
      expect(out.rotation.z).toBeCloseTo(-Math.PI / 2);
    });
    it('the pivot reference itself lands exactly on the new pivot', () => {
      const q = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 0, 1), 0.4);
      const turned = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 0, 1), 1.2);
      const out = applyPivotDelta(
        { position: { x: 5, y: 6, z: 7 }, rotation: quaternionToRotation(q), scale: 1 },
        { position: { x: 5, y: 6, z: 7 }, quaternion: q }, { position: { x: 50, y: 60, z: 70 }, quaternion: turned }, 1);
      expect(out.position).toEqual({ x: 50, y: 60, z: 70 });
      expect(out.rotation.z).toBeCloseTo(-1.2);
    });
    it('a scale ratio scales each member in place without moving it', () => {
      const out = applyPivotDelta(
        pose(10, 20, 30, 0, 2), { position: { x: 0, y: 0, z: 0 }, quaternion: identity },
        { position: { x: 0, y: 0, z: 0 }, quaternion: identity }, 1.5);
      expect(out.position).toEqual({ x: 10, y: 20, z: 30 });
      expect(out.scale).toBeCloseTo(3);
    });
    it('treats a stored scale of zero as one when scaling', () => {
      const out = applyPivotDelta(
        pose(0, 0, 0, 0, 0), { position: { x: 0, y: 0, z: 0 }, quaternion: identity },
        { position: { x: 0, y: 0, z: 0 }, quaternion: identity }, 2);
      expect(out.scale).toBe(2);
    });
  });

  describe('uniformScaleFactor', () => {
    it('uses the axis that changed most', () => {
      expect(uniformScaleFactor({ x: 1, y: 1.4, z: 1.1 })).toBe(1.4);
      expect(uniformScaleFactor({ x: 0.5, y: 1, z: 1 })).toBe(0.5);
      expect(uniformScaleFactor({ x: 1, y: 1, z: 1 })).toBe(1);
    });
    it('falls back to 1 for a collapsed or invalid scale', () => {
      expect(uniformScaleFactor({ x: 0, y: 1, z: 1 })).toBe(1);
      expect(uniformScaleFactor({ x: -2, y: 1, z: 1 })).toBe(1);
      expect(uniformScaleFactor({ x: Number.NaN, y: 1, z: 1 })).toBe(1);
    });
  });

  describe('poseKey', () => {
    it('changes when only the scale changes', () => {
      expect(poseKey(pose(1, 2, 3, 0, 1))).not.toBe(poseKey(pose(1, 2, 3, 0, 1.5)));
      expect(poseKey(pose(1, 2, 3))).toBe(poseKey(pose(1, 2, 3)));
    });
  });
});

describe('cellMarquee', () => {
  const points = [
    { key: 'a', x: 10, y: 10 }, { key: 'b', x: 50, y: 50 }, { key: 'c', x: 100, y: 20 }, { key: 'd', x: 50, y: 120 },
  ];

  describe('marqueeRect', () => {
    it('normalises a drag in any direction', () => {
      expect(marqueeRect(80, 90, 20, 30)).toEqual({ x0: 20, y0: 30, x1: 80, y1: 90 });
    });
  });

  describe('isMarqueeDrag', () => {
    it('ignores a click-sized wobble and accepts a real drag', () => {
      expect(isMarqueeDrag(0, 0, 3, 3)).toBe(false);
      expect(isMarqueeDrag(0, 0, 30, 0)).toBe(true);
    });
  });

  describe('pointsInRect', () => {
    it('returns the keys whose point is inside the box, edges included', () => {
      expect(pointsInRect(points, marqueeRect(0, 0, 60, 60))).toEqual(['a', 'b']);
      expect(pointsInRect(points, marqueeRect(10, 10, 50, 50))).toEqual(['a', 'b']);
    });
    it('returns nothing for an empty area', () => {
      expect(pointsInRect(points, marqueeRect(200, 200, 300, 300))).toEqual([]);
      expect(pointsInRect([], marqueeRect(0, 0, 10, 10))).toEqual([]);
    });
  });

  describe('mergeSelection', () => {
    it('replace swaps the selection', () => {
      expect(mergeSelection(['x', 'y'], ['a', 'a', 'b'], 'replace')).toEqual(['a', 'b']);
    });
    it('add extends without duplicates', () => {
      expect(mergeSelection(['x', 'a'], ['a', 'b'], 'add')).toEqual(['x', 'a', 'b']);
    });
  });

  describe('toggleSelection', () => {
    it('adds a missing key and removes a present one', () => {
      expect(toggleSelection(['a'], 'b')).toEqual(['a', 'b']);
      expect(toggleSelection(['a', 'b'], 'a')).toEqual(['b']);
      expect(toggleSelection(['a'], 'a')).toEqual([]);
    });
  });

  describe('primaryOf', () => {
    it('prefers the given key when selected, else the last key, else null', () => {
      expect(primaryOf(['a', 'b'], 'a')).toBe('a');
      expect(primaryOf(['a', 'b'], 'z')).toBe('b');
      expect(primaryOf(['a', 'b'], null)).toBe('b');
      expect(primaryOf([], 'a')).toBeNull();
    });
  });
});

describe('cellSnap', () => {
  describe('snapValue', () => {
    it('rounds to the nearest step and keeps negatives on the grid', () => {
      expect(snapValue(23, 16)).toBe(16);
      expect(snapValue(25, 16)).toBe(32);
      expect(snapValue(-23, 16)).toBe(-16);
      expect(Object.is(snapValue(-1, 16), 0)).toBe(true);
    });
    it('leaves the value alone for a zero, negative or non-finite step', () => {
      expect(snapValue(7.3, 0)).toBe(7.3);
      expect(snapValue(7.3, -4)).toBe(7.3);
      expect(snapValue(Number.NaN, 16)).toBeNaN();
    });
    it('snaps a fractional grid', () => {
      expect(snapValue(0.37, 0.25)).toBeCloseTo(0.25);
    });
  });

  describe('snapPoint', () => {
    it('snaps every axis', () => {
      expect(snapPoint({ x: 17, y: -9, z: 31 }, 16)).toEqual({ x: 16, y: -16, z: 32 });
    });
  });

  describe('snapMove', () => {
    it('world space lands on absolute multiples of the step', () => {
      const p = snapMove({ x: 5, y: 5, z: 5 }, { x: 4101, y: 70, z: 12 }, 'world', null, 16);
      expect(p).toEqual({ x: 4096, y: 64, z: 16 });
    });
    it('world space keeps an axis that did not move even when it is off the grid', () => {
      const p = snapMove({ x: 5, y: 7, z: 9 }, { x: 105, y: 7, z: 9 }, 'world', null, 16);
      expect(p).toEqual({ x: 112, y: 7, z: 9 });
    });
    it('local space snaps the displacement along the reference axes', () => {
      const quat = new THREE.Quaternion().setFromAxisAngle(new THREE.Vector3(0, 0, 1), Math.PI / 2);
      const start = { x: 100, y: 100, z: 0 };
      const p = snapMove(start, { x: 100, y: 120, z: 0 }, 'local', quat, 16);
      expect(p.x).toBeCloseTo(100);
      expect(p.y).toBeCloseTo(116);
      expect(p.z).toBeCloseTo(0);
    });
    it('a step of zero returns the current point', () => {
      expect(snapMove({ x: 0, y: 0, z: 0 }, { x: 3, y: 4, z: 5 }, 'world', null, 0)).toEqual({ x: 3, y: 4, z: 5 });
    });
  });

  describe('angleSnapRadians', () => {
    it('is null when off and the step in radians when on', () => {
      expect(angleSnapRadians(false, 15)).toBeNull();
      expect(angleSnapRadians(true, 0)).toBeNull();
      expect(angleSnapRadians(true, 15)).toBeCloseTo(Math.PI / 12);
    });
  });
});

describe('cellToolSettings', () => {
  beforeEach(() => localStorage.clear());

  describe('parseCellToolSettings', () => {
    it('uses the defaults for nothing or garbage', () => {
      expect(parseCellToolSettings(null)).toEqual(DEFAULT_CELL_TOOLS);
      expect(parseCellToolSettings('not json')).toEqual(DEFAULT_CELL_TOOLS);
      expect(parseCellToolSettings('7')).toEqual(DEFAULT_CELL_TOOLS);
    });
    it('keeps valid values and clamps numbers into range', () => {
      const parsed = parseCellToolSettings(JSON.stringify({
        snapGrid: true, gridSize: 99999, snapAngle: true, angleStep: 0, space: 'local', collision: true, water: false,
      }));
      expect(parsed.snapGrid).toBe(true);
      expect(parsed.gridSize).toBe(4096);
      expect(parsed.angleStep).toBe(0.1);
      expect(parsed.space).toBe('local');
      expect(parsed.collision).toBe(true);
      expect(parsed.water).toBe(false);
      expect(parsed.borders).toBe(true);
    });
    it('ignores values of the wrong type', () => {
      const parsed = parseCellToolSettings(JSON.stringify({ snapGrid: 'yes', gridSize: 'big', space: 'sideways' }));
      expect(parsed.snapGrid).toBe(false);
      expect(parsed.gridSize).toBe(16);
      expect(parsed.space).toBe('world');
    });
    it('ships the display toggles that cost nothing on', () => {
      expect(DEFAULT_CELL_TOOLS.borders).toBe(true);
      expect(DEFAULT_CELL_TOOLS.water).toBe(true);
      expect(DEFAULT_CELL_TOOLS.navmesh).toBe(true);
      expect(parseCellToolSettings(JSON.stringify({ navmesh: false })).navmesh).toBe(false);
    });
    it('keeps the world range a whole number of cells between none and four, and shows distant land by default', () => {
      expect(DEFAULT_CELL_TOOLS.worldRange).toBe(1);
      expect(DEFAULT_CELL_TOOLS.distantLand).toBe(true);
      expect(parseCellToolSettings(JSON.stringify({ worldRange: 9 })).worldRange).toBe(4);
      expect(parseCellToolSettings(JSON.stringify({ worldRange: -2 })).worldRange).toBe(0);
      expect(parseCellToolSettings(JSON.stringify({ worldRange: 2.6 })).worldRange).toBe(3);
      expect(parseCellToolSettings(JSON.stringify({ worldRange: 'far', distantLand: false }))).toMatchObject({ worldRange: 1, distantLand: false });
    });
  });

  describe('withToolValue', () => {
    it('sets one value and clamps it', () => {
      expect(withToolValue(DEFAULT_CELL_TOOLS, 'snapGrid', true).snapGrid).toBe(true);
      expect(withToolValue(DEFAULT_CELL_TOOLS, 'gridSize', -5).gridSize).toBe(0.01);
    });
    it('uses a stable storage key', () => {
      expect(CELL_TOOL_STORAGE_KEY).toBe('fo4ide.cell.tools.v1');
    });
  });
});

describe('cellViewKeys', () => {
  const key = (k: string, mods: Partial<{ ctrlKey: boolean; altKey: boolean; shiftKey: boolean; metaKey: boolean }> = {}) =>
    ({ key: k, ctrlKey: false, altKey: false, shiftKey: false, metaKey: false, ...mods });

  describe('cellViewKey', () => {
    it('maps the placement keys', () => {
      expect(cellViewKey(key('q'))).toEqual({ kind: 'snapGrid' });
      expect(cellViewKey(key('Q', { ctrlKey: true }))).toEqual({ kind: 'snapAngle' });
      expect(cellViewKey(key('Q', { shiftKey: true }))).toEqual({ kind: 'snapOrientation' });
      expect(cellViewKey(key('f'))).toEqual({ kind: 'dropGround' });
      expect(cellViewKey(key('f', { altKey: true }))).toEqual({ kind: 'settle' });
      expect(cellViewKey(key('c'))).toEqual({ kind: 'center' });
      expect(cellViewKey(key('b'))).toEqual({ kind: 'borders' });
      expect(cellViewKey(key('z', { altKey: true }))).toEqual({ kind: 'space' });
    });
    it('maps the gizmo mode keys', () => {
      expect(cellViewKey(key('e'))).toEqual({ kind: 'mode', mode: 'scale' });
      expect(cellViewKey(key('s'))).toEqual({ kind: 'mode', mode: 'scale' });
      expect(cellViewKey(key('w'))).toEqual({ kind: 'mode', mode: 'rotate' });
    });
    it('leaves Shift+F and the existing keys to the viewport', () => {
      expect(cellViewKey(key('f', { shiftKey: true }))).toBeNull();
      expect(cellViewKey(key('g'))).toBeNull();
      expect(cellViewKey(key('r'))).toBeNull();
      expect(cellViewKey(key('d'))).toBeNull();
    });
    it('does not steal browser and edit chords', () => {
      expect(cellViewKey(key('c', { ctrlKey: true }))).toBeNull();
      expect(cellViewKey(key('s', { ctrlKey: true }))).toBeNull();
      expect(cellViewKey(key('f', { metaKey: true }))).toBeNull();
      expect(cellViewKey(key('b', { altKey: true }))).toBeNull();
      expect(cellViewKey(key('z', { ctrlKey: true }))).toBeNull();
    });
  });

  describe('cellVisibilityKey', () => {
    const vis = (k: string, code: string, mods: Partial<{ ctrlKey: boolean; altKey: boolean; shiftKey: boolean; metaKey: boolean }> = {}) =>
      ({ ...key(k, mods), code });

    it('hides on a bare 1 and unhides on Alt+Shift+1', () => {
      expect(cellVisibilityKey(vis('1', 'Digit1'))).toBe('hide');
      expect(cellVisibilityKey(vis('!', 'Digit1', { altKey: true, shiftKey: true }))).toBe('unhide');
      expect(cellVisibilityKey(vis('1', 'Digit1', { altKey: true, shiftKey: true }))).toBe('unhide');
    });
    it('leaves the Ctrl+1 and Alt+1 bookmark keys alone (regression: they also hid or unhid references)', () => {
      expect(cellVisibilityKey(vis('1', 'Digit1', { ctrlKey: true }))).toBeNull();
      expect(cellVisibilityKey(vis('1', 'Digit1', { altKey: true }))).toBeNull();
      expect(cellVisibilityKey(vis('1', 'Digit1', { ctrlKey: true, altKey: true }))).toBeNull();
      expect(cellVisibilityKey(vis('1', 'Digit1', { metaKey: true }))).toBeNull();
    });
    it('ignores other digits and other Alt+Shift keys', () => {
      expect(cellVisibilityKey(vis('2', 'Digit2'))).toBeNull();
      expect(cellVisibilityKey(vis('@', 'Digit2', { altKey: true, shiftKey: true }))).toBeNull();
      expect(cellVisibilityKey(vis('1', 'Digit1', { ctrlKey: true, altKey: true, shiftKey: true }))).toBeNull();
    });
  });

  describe('axisKeyOf', () => {
    it('reads plain X, Y and Z and ignores chords', () => {
      expect(axisKeyOf(key('x'))).toBe('x');
      expect(axisKeyOf(key('Y'))).toBe('y');
      expect(axisKeyOf(key('z'))).toBe('z');
      expect(axisKeyOf(key('z', { ctrlKey: true }))).toBeNull();
      expect(axisKeyOf(key('z', { altKey: true }))).toBeNull();
      expect(axisKeyOf(key('q'))).toBeNull();
    });
  });

  describe('axisVisibility', () => {
    it('shows all axes with nothing held and only the held ones otherwise', () => {
      expect(axisVisibility(new Set<AxisKey>())).toEqual({ x: true, y: true, z: true });
      expect(axisVisibility(new Set<AxisKey>(['y']))).toEqual({ x: false, y: true, z: false });
      expect(axisVisibility(new Set<AxisKey>(['x', 'z']))).toEqual({ x: true, y: false, z: true });
    });
  });

  describe('CELL_VIEW_HOTKEYS', () => {
    it('lists every new placement key once', () => {
      const keys = CELL_VIEW_HOTKEYS.map(h => h.keys);
      expect(new Set(keys).size).toBe(keys.length);
      for (const k of ['Q', 'Ctrl+Q', 'Shift+Q', 'F', 'Alt+F', 'C', 'B', 'Alt+Z', 'Space+Drag', 'Shift+Drag', '1 / Alt+Shift+1']) expect(keys).toContain(k);
    });
  });
});
