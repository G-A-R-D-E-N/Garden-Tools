import * as THREE from 'three';
import { describe, expect, it, vi } from 'vitest';
import type { CellPlacedReference, CellHost } from '../../../core/backend';
import {
  MARKER_RADIUS, PLACEHOLDER_COLOURS, ROOM_DEFAULT_SIZE, TRIGGER_DEFAULT_SIZE, buildPlaceholderGroups, defaultBoxOf,
  buildSplineMeshes, localBoundsOf, placeholderLocal, placeholderMatrix, splinePoints, splineSag, type PlaceholderItem,
} from './cellPlaceholders';
import { buildCellMeshes, groupCellReferences, growCullingSphere } from './cellSceneMeshes';
import type { NifGeo } from '../../nif/nifGeo';
import { isEditorMarkerRef, placeholderKindOf } from './cellPlaceholderKind';
import {
  isTriggerLikeBase, primitiveBoxSize, primitiveRole, primitiveTypeName, primitiveVolume,
} from './cellPrimitive';
import { fetchMissingGeometry, missingModelPaths, referenceModelPaths, type CellGeoMap } from './cellGeometry';
import { DEFAULT_LAYER_VISIBILITY, type LayerVisibility } from './cellLighting';
import {
  applyCellVisibility, cellLayerKindOf, hasRenderableShapes, layerEnabled, toggleLayerOf,
} from '../../../util/cellLayer';
import { applyHidden, type InstanceRef, refRotation, refScale } from '../../../util/cellInstances';

describe('cellPlaceholders', () => {
  const reference = (formKey: string, overrides: Partial<CellPlacedReference> = {}): CellPlacedReference => ({
    formKey,
    recordType: 'PlacedObject',
    baseType: 'STAT',
    baseFormKey: '000002:Fallout4.esm',
    modelPath: null,
    position: { x: 0, y: 0, z: 0 },
    rotation: { x: 0, y: 0, z: 0 },
    scale: 1,
    ...overrides,
  });

  const nifWithVerts = (...shapes: number[][]) => ({
    fo4: false,
    shapes: shapes.map((verts, i) => ({ name: `s${i}`, verts, tris: [], normals: [], uvs: [] })),
  }) as unknown as NifGeo;

  const nifWithMesh = (verts: number[]) => ({
    fo4: false,
    shapes: [{ name: 's0', verts, tris: [0, 1, 2], normals: [], uvs: [] }],
  }) as unknown as NifGeo;

  const scaleOf = (m: THREE.Matrix4) => [m.elements[0], m.elements[5], m.elements[10]];
  const translationOf = (m: THREE.Matrix4) => [m.elements[12], m.elements[13], m.elements[14]];

  describe('localBoundsOf', () => {
    it('returns null without a loaded mesh', () => {
      expect(localBoundsOf(undefined)).toBeNull();
      expect(localBoundsOf({ error: 'missing' })).toBeNull();
      expect(localBoundsOf(nifWithVerts([]))).toBeNull();
    });

    it('boxes every shape vertex, centre and size', () => {
      const box = localBoundsOf(nifWithVerts([0, 0, 0, 10, 20, 30], [-5, 0, 0]));
      expect(box).toEqual({ center: [2.5, 10, 15], size: [15, 20, 30] });
    });

    it('clamps a flat or single-point mesh to at least one unit on each axis', () => {
      expect(localBoundsOf(nifWithVerts([4, 4, 4]))).toEqual({ center: [4, 4, 4], size: [1, 1, 1] });
    });
  });

  describe('default placeholder sizes', () => {
    it('uses 64 for triggers and 256 for rooms when there are no bounds', () => {
      expect(TRIGGER_DEFAULT_SIZE).toBe(64);
      expect(ROOM_DEFAULT_SIZE).toBe(256);
      expect(defaultBoxOf('trigger').size).toEqual([64, 64, 64]);
      expect(defaultBoxOf('room').size).toEqual([256, 256, 256]);
    });
  });

  describe('placeholderLocal', () => {
    it('leaves point markers at identity', () => {
      const m = placeholderLocal(new THREE.Matrix4(), 'marker', { center: [1, 2, 3], size: [4, 5, 6] });
      expect(m.equals(new THREE.Matrix4())).toBe(true);
    });

    it('sizes a trigger to its default box when it has no bounds', () => {
      const m = placeholderLocal(new THREE.Matrix4(), 'trigger', null);
      expect(scaleOf(m)).toEqual([64, 64, 64]);
      expect(translationOf(m)).toEqual([0, 0, 0]);
    });

    it('fits a room box to the model bounds, offset to its centre', () => {
      const m = placeholderLocal(new THREE.Matrix4(), 'room', { center: [1, 2, 3], size: [4, 5, 6] });
      expect(scaleOf(m)).toEqual([4, 5, 6]);
      expect(translationOf(m)).toEqual([1, 2, 3]);
    });
  });

  describe('placeholderMatrix', () => {
    it('places the reference relative to the cell centre and applies its local box', () => {
      const local = new THREE.Matrix4().makeScale(2, 2, 2);
      const out = placeholderMatrix(
        new THREE.Matrix4(),
        reference('a', { position: { x: 10, y: 20, z: 30 } }),
        new THREE.Vector3(1, 2, 3),
        local,
      );
      expect(translationOf(out)).toEqual([9, 18, 27]);
      expect(scaleOf(out)).toEqual([2, 2, 2]);
    });

    it('treats a non-positive reference scale as 1', () => {
      const out = placeholderMatrix(
        new THREE.Matrix4(),
        reference('a', { scale: 0 }),
        new THREE.Vector3(),
        new THREE.Matrix4(),
      );
      expect(scaleOf(out)).toEqual([1, 1, 1]);
    });
  });

  describe('buildPlaceholderGroups', () => {
    const worldCenter = new THREE.Vector3(10, 0, 0);
    const r1 = reference('a', { position: { x: 10, y: 0, z: 0 } });
    const r2 = reference('b', { position: { x: 110, y: 0, z: 0 } });
    const r3 = reference('c');
    const trigger = reference('d', { modelPath: 'Triggers/TriggerBox.nif', recordType: 'PlacedTrap' });
    const effect = reference('e');
    const items: PlaceholderItem[] = [
      { ref: r1, kind: 'marker', recordType: 'STAT' },
      { ref: r2, kind: 'marker', recordType: 'STAT' },
      { ref: r3, kind: 'unresolved', recordType: 'STAT' },
      { ref: trigger, kind: 'trigger', recordType: 'TRAP' },
      { ref: effect, kind: 'effect', recordType: '(FX / mist)' },
    ];

    it('returns nothing for no items', () => {
      const build = buildPlaceholderGroups([], worldCenter, {});
      expect(build.groups).toEqual([]);
    });

    it('builds one group per kind and record type, with a trigger fill and wire pair', () => {
      const build = buildPlaceholderGroups(items, worldCenter, {});
      expect(build.groups).toHaveLength(5);
      const triggers = build.groups.filter(g => g.layer === 'trigger');
      expect(triggers).toHaveLength(2);
      expect(triggers.map(g => g.pickable)).toEqual([true, false]);
    });

    it('groups same-kind references that share a record type into one instanced mesh', () => {
      const [markers] = buildPlaceholderGroups(items, worldCenter, {}).groups.filter(
        g => g.layer === 'marker' && g.recordType === 'STAT' && g.refs.length === 2,
      );
      expect(markers.refs).toEqual([r1, r2]);
      expect(markers.mesh.count).toBe(2);
      expect(markers.pickable).toBe(true);
      expect((markers.mesh.geometry as THREE.OctahedronGeometry).parameters.radius).toBe(MARKER_RADIUS);
      expect((markers.mesh.material as THREE.MeshBasicMaterial).color.getHex()).toBe(PLACEHOLDER_COLOURS.marker);
    });

    it('places each instance at its reference position relative to the cell centre', () => {
      const [markers] = buildPlaceholderGroups(items, worldCenter, {}).groups.filter(
        g => g.layer === 'marker' && g.refs.length === 2,
      );
      const m = new THREE.Matrix4();
      markers.mesh.getMatrixAt(0, m);
      expect(translationOf(m)).toEqual([0, 0, 0]);
      markers.mesh.getMatrixAt(1, m);
      expect(translationOf(m)).toEqual([100, 0, 0]);
    });

    it('draws an unresolved marker in the orange colour on the marker layer', () => {
      const unresolved = buildPlaceholderGroups(items, worldCenter, {}).groups.find(g => g.refs[0] === r3);
      expect(unresolved?.layer).toBe('marker');
      const material = unresolved?.mesh.material as THREE.MeshBasicMaterial;
      expect(material.color.getHex()).toBe(PLACEHOLDER_COLOURS.unresolved);
      expect(material.opacity).toBe(0.75);
    });

    it('draws an effect placeholder in the purple colour on the effect layer', () => {
      const fx = buildPlaceholderGroups(items, worldCenter, {}).groups.find(g => g.refs[0] === effect);
      expect(fx?.layer).toBe('effect');
      expect(fx?.recordType).toBe('(FX / mist)');
      expect((fx?.mesh.material as THREE.MeshBasicMaterial).color.getHex()).toBe(PLACEHOLDER_COLOURS.effect);
    });

    it('gives a trigger a translucent pickable fill and a non-pickable wireframe at the default size', () => {
      const [fill, wire] = buildPlaceholderGroups(items, worldCenter, {}).groups.filter(g => g.layer === 'trigger');
      const fillMat = fill.mesh.material as THREE.MeshBasicMaterial;
      const wireMat = wire.mesh.material as THREE.MeshBasicMaterial;
      expect(fillMat.opacity).toBe(0.08);
      expect(fillMat.wireframe).toBe(false);
      expect(wireMat.wireframe).toBe(true);
      expect(fill.mesh.geometry).toBe(wire.mesh.geometry);
      expect(scaleOf(fill.locals[0])).toEqual([64, 64, 64]);
    });

    it('keeps a marker placeholder when its reference has no model in the geometry map', () => {
      const marker = reference('m', { modelPath: 'Clutter/Beacon.nif' });
      const build = buildPlaceholderGroups([{ ref: marker, kind: 'marker', recordType: 'STAT' }], worldCenter, {});
      expect(build.groups).toHaveLength(1);
      expect(build.groups[0].layer).toBe('marker');
    });

    it('keeps an unresolved placeholder when its model failed to load', () => {
      const marker = reference('m', { modelPath: 'Clutter/Beacon.nif' });
      const geometry = { 'Clutter/Beacon.nif': { error: 'unavailable' } };
      const [group] = buildPlaceholderGroups(
        [{ ref: marker, kind: 'unresolved', recordType: 'STAT' }], worldCenter, geometry,
      ).groups;
      expect((group.mesh.material as THREE.MeshBasicMaterial).color.getHex()).toBe(PLACEHOLDER_COLOURS.unresolved);
    });

    it('drops a marker whose model has usable geometry, so the model is drawn instead', () => {
      const marker = reference('m', { modelPath: 'Clutter/Beacon.nif' });
      const geometry = { 'Clutter/Beacon.nif': nifWithMesh([0, 0, 0, 1, 0, 0, 0, 1, 0]) };
      const build = buildPlaceholderGroups([{ ref: marker, kind: 'marker', recordType: 'STAT' }], worldCenter, geometry);
      expect(build.groups).toEqual([]);
    });

    it('drops a room or trigger whose model has usable geometry', () => {
      const room = reference('r', { modelPath: 'Architecture/RoomBounds.nif' });
      const trigger = reference('t', { modelPath: 'Triggers/TriggerBox.nif' });
      const geometry = {
        'Architecture/RoomBounds.nif': nifWithMesh([0, 0, 0, 1, 0, 0, 0, 1, 0]),
        'Triggers/TriggerBox.nif': nifWithMesh([0, 0, 0, 1, 0, 0, 0, 1, 0]),
      };
      const build = buildPlaceholderGroups([
        { ref: room, kind: 'room', recordType: 'STAT' },
        { ref: trigger, kind: 'trigger', recordType: 'TRAP' },
      ], worldCenter, geometry);
      expect(build.groups).toEqual([]);
    });

    it('sizes a room wireframe to the bounds of geometry with no triangles', () => {
      const room = reference('r', { modelPath: 'Architecture/RoomBounds.nif' });
      const geometry = { 'Architecture/RoomBounds.nif': nifWithVerts([0, 0, 0, 10, 20, 30]) };
      const build = buildPlaceholderGroups([{ ref: room, kind: 'room', recordType: 'STAT' }], worldCenter, geometry);
      expect(build.groups).toHaveLength(2);
      const [fill, wire] = build.groups;
      expect(fill.layer).toBe('room');
      expect(fill.pickable).toBe(true);
      expect(wire.pickable).toBe(false);
      expect((wire.mesh.material as THREE.MeshBasicMaterial).wireframe).toBe(true);
      expect((wire.mesh.material as THREE.MeshBasicMaterial).color.getHex()).toBe(0x00ffff);
      expect((fill.mesh.material as THREE.MeshBasicMaterial).opacity).toBe(0.08);
      expect(scaleOf(fill.locals[0])).toEqual([10, 20, 30]);
    });

    it('sizes a room box from its primitive half-extents, scaled and rotated with the reference', () => {
      const room = reference('r', {
        scale: 2,
        rotation: { x: 0, y: 90, z: 0 },
        primitive: { type: 1, bounds: { x: 512, y: 288, z: 192 } },
        baseEditorId: 'RoomMarker',
      });
      const geometry = { 'Architecture/RoomBounds.nif': nifWithVerts([0, 0, 0, 10, 20, 30]) };
      const build = buildPlaceholderGroups([{ ref: room, kind: 'room', recordType: 'STAT' }], worldCenter, geometry);
      expect(build.groups).toHaveLength(2);
      expect(scaleOf(build.groups[0].locals[0])).toEqual([1024, 576, 384]);
      const world = new THREE.Matrix4();
      build.groups[0].mesh.getMatrixAt(0, world);
      const worldScale = new THREE.Vector3().setFromMatrixScale(world);
      expect(worldScale.x).toBeCloseTo(2048, 3);
      expect(worldScale.y).toBeCloseTo(1152, 3);
      expect(worldScale.z).toBeCloseTo(768, 3);
    });

    it('keeps a primitive room box even when its model has renderable geometry', () => {
      const room = reference('r', {
        modelPath: 'Architecture/RoomBounds.nif',
        primitive: { type: 1, bounds: { x: 1, y: 2, z: 3 } },
        baseEditorId: 'RoomMarker',
      });
      const geometry = { 'Architecture/RoomBounds.nif': nifWithMesh([0, 0, 0, 1, 0, 0, 0, 1, 0]) };
      const build = buildPlaceholderGroups([{ ref: room, kind: 'room', recordType: 'STAT' }], worldCenter, geometry);
      expect(build.groups).toHaveLength(2);
      expect(scaleOf(build.groups[0].locals[0])).toEqual([2, 4, 6]);
    });

    it('ignores non-positive primitive bounds and falls back to the model bounds', () => {
      const trigger = reference('t', {
        modelPath: 'Triggers/TriggerBox.nif',
        primitive: { type: 1, bounds: { x: 0, y: 4, z: 4 } },
      });
      const geometry = { 'Triggers/TriggerBox.nif': nifWithVerts([0, 0, 0, 10, 20, 30]) };
      const [group] = buildPlaceholderGroups([{ ref: trigger, kind: 'trigger', recordType: 'TRAP' }], worldCenter, geometry).groups;
      expect(scaleOf(group.locals[0])).toEqual([10, 20, 30]);
    });

    it('draws an xmarker as an unlit red sphere on the marker layer', () => {
      const marker = reference('x', { modelPath: 'Markers/XMarkerHeading.nif', baseEditorId: 'XMarkerHeading' });
      const build = buildPlaceholderGroups([{ ref: marker, kind: 'xmarker', recordType: 'STAT' }], worldCenter, {});
      expect(build.groups).toHaveLength(1);
      const [group] = build.groups;
      expect(group.layer).toBe('marker');
      expect(group.pickable).toBe(true);
      const material = group.mesh.material as THREE.MeshBasicMaterial;
      expect(material).toBeInstanceOf(THREE.MeshBasicMaterial);
      expect(material.color.getHex()).toBe(0xff0000);
      expect(material.toneMapped).toBe(false);
      expect((group.mesh.geometry as THREE.SphereGeometry).parameters.radius).toBe(10);
    });

    it('keeps an xmarker placeholder even when its marker model has renderable geometry', () => {
      const marker = reference('x', { modelPath: 'Markers/XMarker.nif' });
      const geometry = { 'Markers/XMarker.nif': nifWithMesh([0, 0, 0, 1, 0, 0, 0, 1, 0]) };
      const build = buildPlaceholderGroups([{ ref: marker, kind: 'xmarker', recordType: 'STAT' }], worldCenter, geometry);
      expect(build.groups).toHaveLength(1);
      expect(build.groups[0].refs).toEqual([marker]);
    });

    it('falls back to the room default size when the model is not loaded', () => {
      const room = reference('r', { modelPath: 'Architecture/RoomBounds.nif' });
      const [group] = buildPlaceholderGroups([{ ref: room, kind: 'room', recordType: 'STAT' }], worldCenter, {}).groups;
      expect(scaleOf(group.locals[0])).toEqual([256, 256, 256]);
    });

    it('keeps disposables for every shared geometry and material it creates', () => {
      const build = buildPlaceholderGroups(items, worldCenter, {});
      expect(build.disposables.length).toBeGreaterThan(0);
      for (const d of build.disposables) expect(typeof d.dispose).toBe('function');
    });
  });

  describe('primitive shapes', () => {
    const worldCenter = new THREE.Vector3();
    const primitiveRef = (type: number, bounds: { x: number; y: number; z: number }, baseEditorId = 'TriggerBox') =>
      reference(`p${type}`, { primitive: { type, bounds }, baseEditorId });
    const groupsFor = (ref: CellPlacedReference, kind: 'trigger' | 'room' = 'trigger') =>
      buildPlaceholderGroups([{ ref, kind, recordType: 'STAT' }], worldCenter, {}).groups;

    it('draws a sphere primitive as a sphere sized by its largest half-extent', () => {
      const [fill, wire] = groupsFor(primitiveRef(2, { x: 50, y: 20, z: 10 }));
      expect(fill.mesh.geometry).toBeInstanceOf(THREE.SphereGeometry);
      expect(fill.mesh.geometry).toBe(wire.mesh.geometry);
      expect(scaleOf(fill.locals[0])).toEqual([100, 100, 100]);
      expect(fill.pickable).toBe(true);
    });

    it('draws an ellipsoid primitive as a sphere scaled by each half-extent', () => {
      const [fill] = groupsFor(primitiveRef(5, { x: 60, y: 20, z: 40 }));
      expect(fill.mesh.geometry).toBeInstanceOf(THREE.SphereGeometry);
      expect(scaleOf(fill.locals[0])).toEqual([120, 40, 80]);
    });

    it('draws a plane primitive as a flat rectangle even when bounds z is zero', () => {
      const [fill, wire] = groupsFor(primitiveRef(3, { x: 50, y: 30, z: 0 }), 'room');
      expect(fill.mesh.geometry).toBeInstanceOf(THREE.PlaneGeometry);
      expect(wire.mesh.geometry).toBe(fill.mesh.geometry);
      expect(scaleOf(fill.locals[0])).toEqual([100, 60, 1]);
    });

    it('draws a line primitive as one wire segment with nothing to pick', () => {
      const groups = groupsFor(primitiveRef(4, { x: 40, y: 0, z: 30 }));
      expect(groups).toHaveLength(1);
      const [wire] = groups;
      expect((wire.mesh.material as THREE.MeshBasicMaterial).wireframe).toBe(true);
      expect(wire.pickable).toBe(false);
      expect(wire.mesh.geometry).not.toBeInstanceOf(THREE.BoxGeometry);
      expect(scaleOf(wire.locals[0]).filter(v => v !== 0)).toEqual([80, 60]);
    });

    it('keeps a box primitive as a box and groups shapes of one kind separately', () => {
      const box = primitiveRef(1, { x: 32, y: 16, z: 8 });
      const sphere = primitiveRef(2, { x: 10, y: 10, z: 10 });
      const build = buildPlaceholderGroups([
        { ref: box, kind: 'trigger', recordType: 'STAT' },
        { ref: sphere, kind: 'trigger', recordType: 'STAT' },
      ], worldCenter, {});
      expect(build.groups).toHaveLength(4);
      expect(build.groups.find(g => g.refs[0] === box)?.mesh.geometry).toBeInstanceOf(THREE.BoxGeometry);
      expect(build.groups.find(g => g.refs[0] === sphere)?.mesh.geometry).toBeInstanceOf(THREE.SphereGeometry);
    });

    it('falls back to the default box when the bounds cannot describe the shape', () => {
      const [fill] = groupsFor(primitiveRef(2, { x: 0, y: 0, z: 0 }));
      expect(fill.mesh.geometry).toBeInstanceOf(THREE.BoxGeometry);
      expect(scaleOf(fill.locals[0])).toEqual([64, 64, 64]);
    });
  });
});

describe('cellPlaceholderKind', () => {
  const reference = (overrides: Partial<CellPlacedReference> = {}): CellPlacedReference => ({
    formKey: 'a',
    recordType: 'PlacedObject',
    baseType: 'STAT',
    baseFormKey: '000002:Fallout4.esm',
    modelPath: null,
    position: { x: 0, y: 0, z: 0 },
    rotation: { x: 0, y: 0, z: 0 },
    scale: 1,
    ...overrides,
  });

  describe('placeholderKindOf', () => {
    it('draws a primitive room as a room box even when its model resolved', () => {
      const ref = reference({
        baseEditorId: 'RoomMarker', modelPath: 'Architecture/RoomMarker.nif', primitive: { type: 1, bounds: { x: 1, y: 1, z: 1 } },
      });
      expect(placeholderKindOf(ref, 'room', true)).toBe('room');
    });

    it('draws a primitive trigger as a trigger box even when its model resolved', () => {
      const ref = reference({ baseEditorId: 'TriggerBox', primitive: { type: 1, bounds: { x: 1, y: 1, z: 1 } } });
      expect(placeholderKindOf(ref, 'trigger', true)).toBe('trigger');
    });

    it('keeps an unresolved room or trigger reference as its own kind', () => {
      expect(placeholderKindOf(reference({ modelPath: 'Architecture/RoomBounds.nif' }), 'room', false)).toBe('room');
      expect(placeholderKindOf(reference({ modelPath: 'Triggers/TriggerBox.nif' }), 'trigger', false)).toBe('trigger');
    });

    it('draws a resolved non-primitive room or trigger with its model', () => {
      expect(placeholderKindOf(reference({ modelPath: 'Architecture/RoomBounds.nif' }), 'room', true)).toBeNull();
      expect(placeholderKindOf(reference({ modelPath: 'Triggers/TriggerBox.nif' }), 'trigger', true)).toBeNull();
    });

    it('draws an editor marker as an xmarker, even when its marker model resolved', () => {
      expect(placeholderKindOf(reference({ baseEditorId: 'XMarkerHeading' }), 'marker', false)).toBe('xmarker');
      expect(placeholderKindOf(reference({ baseEditorId: 'XMarkerHeading', modelPath: 'Markers/XMarker.nif' }), 'marker', true)).toBe('xmarker');
      expect(placeholderKindOf(reference({ modelPath: 'Markers/XMarker.nif' }), 'marker', true)).toBe('xmarker');
      expect(placeholderKindOf(reference({ baseEditorId: 'COCLocation' }), 'marker', false)).toBe('marker');
    });

    it('labels an unresolved non-editor marker by whether it names a model', () => {
      expect(placeholderKindOf(reference({ modelPath: 'Clutter/Beacon.nif' }), 'marker', false)).toBe('unresolved');
      expect(placeholderKindOf(reference({ modelPath: null }), 'marker', false)).toBe('marker');
    });

    it('leaves a resolved non-editor marker and a missing kind to the model path', () => {
      expect(placeholderKindOf(reference({ modelPath: 'Clutter/Beacon.nif' }), 'marker', true)).toBeNull();
      expect(placeholderKindOf(reference(), null, false)).toBeNull();
    });
  });

  describe('isEditorMarkerRef', () => {
    it('matches marker base ids and XMarker model paths', () => {
      expect(isEditorMarkerRef({ baseEditorId: 'XMarkerHeading', modelPath: null })).toBe(true);
      expect(isEditorMarkerRef({ modelPath: 'Markers/XMarker.nif' })).toBe(true);
      expect(isEditorMarkerRef({ baseEditorId: 'Chair', modelPath: 'Clutter/Chair.nif' })).toBe(false);
    });
  });
});

describe('cellPrimitive', () => {
  describe('primitiveBoxSize', () => {
    it('doubles the stored half-extents into the full box size', () => {
      expect(primitiveBoxSize({ x: 512, y: 288, z: 192 })).toEqual([1024, 576, 384]);
    });

    it('returns null when there are no bounds', () => {
      expect(primitiveBoxSize(null)).toBeNull();
      expect(primitiveBoxSize(undefined)).toBeNull();
    });
  });

  describe('primitiveTypeName', () => {
    it('names the five XPRM shape types', () => {
      expect([1, 2, 3, 4, 5].map(primitiveTypeName)).toEqual(['Box', 'Sphere', 'Plane', 'Line', 'Ellipsoid']);
    });

    it('reports an unknown type with its number', () => {
      expect(primitiveTypeName(9)).toBe('Unknown (9)');
    });
  });

  describe('primitiveRole', () => {
    it('marks room and portal markers as rooms', () => {
      expect(primitiveRole('RoomMarker')).toBe('room');
      expect(primitiveRole('PortalMarker')).toBe('room');
    });

    it('marks any trigger name as a trigger, whatever its case', () => {
      expect(primitiveRole('TriggerBox')).toBe('trigger');
      expect(primitiveRole('DialogueTrigger01')).toBe('trigger');
      expect(primitiveRole('triggerVolume')).toBe('trigger');
    });

    it('leaves other bases as other', () => {
      expect(primitiveRole('LightBox')).toBe('other');
      expect(primitiveRole('CollisionMarker')).toBe('other');
      expect(primitiveRole('')).toBe('other');
    });
  });

  describe('isTriggerLikeBase', () => {
    it('is true for room and trigger bases only', () => {
      expect(isTriggerLikeBase('RoomMarker')).toBe(true);
      expect(isTriggerLikeBase('TriggerBox')).toBe(true);
      expect(isTriggerLikeBase('LightBox')).toBe(false);
      expect(isTriggerLikeBase('PackageLocationPrimitive')).toBe(false);
    });
  });

  describe('primitiveVolume', () => {
    it('sizes each primitive type from its half-extents', () => {
      const bounds = { x: 5, y: 3, z: 2 };
      expect(primitiveVolume(bounds, 1)).toEqual({ shape: 'box', size: [10, 6, 4] });
      expect(primitiveVolume(bounds, 2)).toEqual({ shape: 'sphere', size: [10, 10, 10] });
      expect(primitiveVolume(bounds, 5)).toEqual({ shape: 'ellipsoid', size: [10, 6, 4] });
      expect(primitiveVolume({ x: 5, y: 3, z: 0 }, 3)).toEqual({ shape: 'plane', size: [10, 6, 1] });
      expect(primitiveVolume({ x: 5, y: 0, z: 2 }, 4)).toEqual({ shape: 'line', size: [10, 0, 4] });
      expect(primitiveVolume(bounds, 9)).toEqual({ shape: 'box', size: [10, 6, 4] });
    });

    it('returns null when the bounds cannot describe the shape', () => {
      expect(primitiveVolume(null, 1)).toBeNull();
      expect(primitiveVolume({ x: 0, y: 3, z: 2 }, 1)).toBeNull();
      expect(primitiveVolume({ x: 0, y: 0, z: 0 }, 2)).toBeNull();
      expect(primitiveVolume({ x: 5, y: 0, z: 2 }, 3)).toBeNull();
      expect(primitiveVolume({ x: 0, y: 0, z: 0 }, 4)).toBeNull();
    });
  });
});

describe('cellGeometry', () => {
  function ref(formKey: string, modelPath: string | null, scol: string[] = []): CellPlacedReference {
    return {
      formKey,
      recordType: 'REFR',
      baseFormKey: 'BASE',
      modelPath,
      scolParts: scol.length > 0 ? scol.map(p => ({ modelPath: p, placements: [] })) : null,
      position: { x: 0, y: 0, z: 0 },
      rotation: { x: 0, y: 0, z: 0 },
      scale: 1,
    } as CellPlacedReference;
  }

  function cellWith(reply: string) {
    return { GetGeometryBatch: vi.fn(async () => reply) } as unknown as Pick<CellHost, 'GetGeometryBatch'>;
  }

  describe('cell geometry refresh', () => {
    it('lists each model and static part path once', () => {
      const refs = [ref('A', 'a.nif'), ref('B', 'a.nif', ['b.nif', 'c.nif']), ref('C', null)];
      expect(referenceModelPaths(refs)).toEqual(['a.nif', 'b.nif', 'c.nif']);
    });

    it('draws an actor from its parts at the reference, and boxes it only when no part loads', () => {
      const actor = { ...ref('ACTOR', null), recordType: 'ACHR', actorParts: ['meshes/body.nif', 'meshes/head.nif'] };
      expect(referenceModelPaths([actor])).toEqual(['meshes/body.nif', 'meshes/head.nif']);
      const mesh = { fo4: true, shapes: [{ name: 's', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [] }] };
      const drawn = groupCellReferences([actor], { 'meshes/body.nif': mesh as unknown as NifGeo, 'meshes/head.nif': { error: 'missing' } });
      expect(drawn.placeholders).toEqual([]);
      expect(drawn.byScolModel.get('meshes/body.nif')).toEqual([
        { parent: actor, placement: { x: 0, y: 0, z: 0, rx: 0, ry: 0, rz: 0, scale: 1 } },
      ]);
      const missing = groupCellReferences([actor], { 'meshes/body.nif': { error: 'missing' } });
      expect(missing.placeholders.map(p => p.kind)).toEqual(['unresolved']);
    });

    // Detects a marker-only model (nothing left to draw) showing as an unresolved gem instead of a toggleable marker.
    it('shows a model made only of editor-marker shapes as a marker', () => {
      const geometry: CellGeoMap = { 'meshes/dummy.nif': { fo4: true, shapes: [], editorOnly: true } };
      const drawn = groupCellReferences([ref('A', 'meshes/dummy.nif')], geometry);
      expect(drawn.placeholders.map(p => [p.kind, p.recordType])).toEqual([['marker', '(markers)']]);
      const lamp = { ...ref('B', 'meshes/dummy.nif'), baseType: 'LIGH', light: {} } as unknown as CellPlacedReference;
      expect(groupCellReferences([lamp], geometry).placeholders).toEqual([]);
    });

    // Detects solid meshes under Effects\ vanishing with the Effects toggle, or flagged markers there ignoring Markers.
    it('leaves a loaded model under Effects\\ to be hidden by material, not as a whole', () => {
      const mesh = { fo4: true, shapes: [{ name: 's0', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [] }] };
      const geometry = { 'Effects/Molten.nif': mesh as unknown as NifGeo };
      const layersOf = (placed: CellPlacedReference) =>
        [...groupCellReferences([placed], geometry).byModel.values()].map(group => group.layer);
      expect(layersOf(ref('A', 'Effects/Molten.nif'))).toEqual([undefined]);
      expect(layersOf({ ...ref('B', 'Effects/Molten.nif'), isMarker: true })).toEqual(['marker']);
    });

    it('keeps only the model paths the geometry map does not hold yet', () => {
      const geometry: CellGeoMap = { 'a.nif': { error: 'unavailable' } };
      expect(missingModelPaths([ref('A', 'a.nif'), ref('B', 'd.nif')], geometry)).toEqual(['d.nif']);
    });

    it('requests only the missing paths and merges the reply', async () => {
      const cell = cellWith(JSON.stringify({ geometry: { 'd.nif': { error: 'nope' } } }));
      const log = vi.fn<(line: string) => void>();
      const geometry: CellGeoMap = { 'a.nif': { error: 'unavailable' } };
      const result = await fetchMissingGeometry(cell, [ref('A', 'a.nif'), ref('B', 'd.nif')], geometry, () => true, log);
      expect(cell.GetGeometryBatch).toHaveBeenCalledTimes(1);
      expect(cell.GetGeometryBatch).toHaveBeenCalledWith(JSON.stringify(['d.nif']));
      expect(result).toEqual({ 'd.nif': { error: 'nope' } });
      expect(log).toHaveBeenCalledWith('• geometry: 0/1 new mesh(es) resolved, 1 failed');
    });

    it('does not call the host when every model is already known', async () => {
      const cell = cellWith('{}');
      const geometry: CellGeoMap = { 'a.nif': { error: 'unavailable' } };
      const result = await fetchMissingGeometry(cell, [ref('A', 'a.nif')], geometry, () => true, vi.fn());
      expect(result).toBeNull();
      expect(cell.GetGeometryBatch).not.toHaveBeenCalled();
    });

    it('marks a path the reply omits as failed so it is not requested forever', async () => {
      const cell = cellWith('{"geometry":{}}');
      const result = await fetchMissingGeometry(cell, [ref('B', 'd.nif')], {}, () => true, vi.fn());
      expect(result).toEqual({ 'd.nif': { error: 'no geometry returned' } });
    });

    it('logs a batch error reply and merges nothing', async () => {
      const cell = cellWith('{"error":"archive missing"}');
      const log = vi.fn<(line: string) => void>();
      const result = await fetchMissingGeometry(cell, [ref('B', 'd.nif')], {}, () => true, log);
      expect(result).toBeNull();
      expect(log).toHaveBeenCalledWith('✗ geometry batch: archive missing');
    });

    it('turns a rejected batch RPC into a logged failure instead of an unhandled rejection', async () => {
      const cell = {
        GetGeometryBatch: vi.fn(async () => {
          throw new Error('cell.GetGeometryBatch: CellBatchFailed: archive index is rebuilding');
        }),
      } as unknown as Pick<CellHost, 'GetGeometryBatch'>;
      const log = vi.fn<(line: string) => void>();
      const result = await fetchMissingGeometry(cell, [ref('B', 'd.nif')], {}, () => true, log);
      expect(result).toBeNull();
      expect(log).toHaveBeenCalledWith(
        '✗ geometry batch: cell.GetGeometryBatch: CellBatchFailed: archive index is rebuilding');
    });

    it('drops a result from a superseded load', async () => {
      const cell = cellWith('{"geometry":{"d.nif":{"error":"nope"}}}');
      const result = await fetchMissingGeometry(cell, [ref('B', 'd.nif')], {}, () => false, vi.fn());
      expect(result).toBeNull();
    });
  });
});

describe('cellLayer', () => {
  const reference = (overrides: Partial<CellPlacedReference>): CellPlacedReference => ({
    formKey: '000001:Fallout4.esm',
    recordType: 'PlacedObject',
    baseType: 'STAT',
    baseFormKey: '000002:Fallout4.esm',
    modelPath: 'Clutter/Lamp.nif',
    position: { x: 0, y: 0, z: 0 },
    rotation: { x: 0, y: 0, z: 0 },
    scale: 1,
    ...overrides,
  });

  describe('cellLayerKindOf', () => {
    it('leaves an ordinary modelled reference unclassified', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Clutter/Lamp.nif' }))).toBeNull();
    });

    it('never classifies a ground decal', () => {
      expect(cellLayerKindOf(reference({ decalDiffuse: 'Decals/Blood.dds', modelPath: null, isMarker: true }))).toBeNull();
    });

    it('classifies a light by its light record or its LIGH base', () => {
      expect(cellLayerKindOf(reference({
        light: { radius: 256, color: { r: 1, g: 1, b: 1 } }, modelPath: 'Lights/Lamp.nif',
      }))).toBe('light');
      expect(cellLayerKindOf(reference({ baseType: 'LIGH', modelPath: null }))).toBe('light');
    });

    it('classifies effect meshes by an effects directory in the path, either slash', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Effects\\Mist\\Fog.nif' }))).toBe('effect');
      expect(cellLayerKindOf(reference({ modelPath: 'effects/Mist/Fog.nif' }))).toBe('effect');
    });

    it('does not treat a name that merely starts with effects as an effects directory', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Clutter/effectsTable.nif' }))).toBeNull();
    });

    it('classifies room bounds and room markers as room', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Architecture/RoomMarker.nif' }))).toBe('room');
      expect(cellLayerKindOf(reference({ modelPath: 'Architecture/RoomBounds.nif' }))).toBe('room');
      expect(cellLayerKindOf(reference({ modelPath: 'Architecture/roombound.nif' }))).toBe('room');
    });

    it('classifies triggers and primitives as trigger, with PrimitiveBox included', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Triggers/TriggerBox.nif' }))).toBe('trigger');
      expect(cellLayerKindOf(reference({ modelPath: 'Primitives/PrimitiveBox.nif' }))).toBe('trigger');
    });

    it('classifies a backend-flagged marker whatever its model name', () => {
      expect(cellLayerKindOf(reference({ isMarker: true, modelPath: 'Clutter/Beacon.nif' }))).toBe('marker');
    });

    it('classifies a reference with no model and no scol parts as a marker', () => {
      expect(cellLayerKindOf(reference({ modelPath: '', scolParts: null }))).toBe('marker');
      expect(cellLayerKindOf(reference({ modelPath: null, scolParts: [] }))).toBe('marker');
    });

    it('does not classify a scol-only reference with no model path as a marker', () => {
      expect(cellLayerKindOf(reference({
        modelPath: '',
        scolParts: [{ modelPath: 'Scol/Wall.nif', placements: [] }],
      }))).toBeNull();
    });

    it('classifies XMarker paths and marker base types as marker', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Markers/XMarker.nif' }))).toBe('marker');
      for (const baseType of ['SOUN', 'IDLM', 'NAVM', 'XMRK']) {
        expect(cellLayerKindOf(reference({ baseType, modelPath: 'Clutter/Thing.nif' }))).toBe('marker');
      }
    });

    it('classifies cell-of-cell markers by base type, model path or editor id', () => {
      expect(cellLayerKindOf(reference({ baseType: 'COCM', modelPath: 'Clutter/Thing.nif' }))).toBe('marker');
      expect(cellLayerKindOf(reference({ modelPath: 'Markers/COCMarker.nif' }))).toBe('marker');
      expect(cellLayerKindOf(reference({ editorId: 'COC_Start', modelPath: 'Clutter/Thing.nif' }))).toBe('marker');
      expect(cellLayerKindOf(reference({ baseEditorId: 'COCLocation', modelPath: 'Clutter/Thing.nif' }))).toBe('marker');
    });

    it('classifies sound, map and player start markers as marker', () => {
      expect(cellLayerKindOf(reference({ modelPath: 'Markers/SoundMarker.nif' }))).toBe('marker');
      expect(cellLayerKindOf(reference({ modelPath: 'Markers/MapMarker.nif' }))).toBe('marker');
      expect(cellLayerKindOf(reference({ modelPath: 'Markers/PlayerStart.nif' }))).toBe('marker');
      expect(cellLayerKindOf(reference({ baseType: 'MRKR', modelPath: 'Clutter/Thing.nif' }))).toBe('marker');
    });

    it('gives the room and trigger paths precedence over the marker flag', () => {
      expect(cellLayerKindOf(reference({ isMarker: true, modelPath: 'Architecture/RoomMarker.nif' }))).toBe('room');
    });

    it('gives the light base precedence over the effect path', () => {
      expect(cellLayerKindOf(reference({ baseType: 'LIGH', modelPath: 'Effects/Glow.nif' }))).toBe('light');
    });
  });

  describe('toggleLayerOf', () => {
    it('maps a classified kind to its toggle and leaves lights and plain references ungated', () => {
      expect(toggleLayerOf('marker')).toBe('marker');
      expect(toggleLayerOf('effect')).toBe('effect');
      expect(toggleLayerOf('light')).toBeUndefined();
      expect(toggleLayerOf(null)).toBeUndefined();
    });
  });

  describe('hasRenderableShapes', () => {
    const shape = (verts: number[], tris: number[]) => ({ verts, tris });

    it('is false without a loaded mesh or without a triangle', () => {
      expect(hasRenderableShapes(undefined)).toBe(false);
      expect(hasRenderableShapes({ error: 'missing' })).toBe(false);
      expect(hasRenderableShapes({ shapes: [shape([0, 0, 0], [])] } as unknown as CellGeoMap[string])).toBe(false);
    });

    it('is true when one shape has vertices and triangles', () => {
      expect(hasRenderableShapes({ shapes: [shape([], []), shape([0, 0, 0], [0, 1, 2])] } as unknown as CellGeoMap[string])).toBe(true);
    });
  });

  describe('layerEnabled', () => {
    it('shows unclassified references whatever the layer flags say', () => {
      const allOff: LayerVisibility = { room: false, trigger: false, marker: false, effect: false };
      expect(layerEnabled(undefined, allOff)).toBe(true);
    });

    it('follows the flag of a classified layer', () => {
      expect(layerEnabled('room', DEFAULT_LAYER_VISIBILITY)).toBe(true);
      expect(layerEnabled('room', { ...DEFAULT_LAYER_VISIBILITY, room: false })).toBe(false);
    });
  });

  describe('applyCellVisibility', () => {
    const entry = (recordType: string, layer?: 'room' | 'trigger' | 'marker' | 'effect') => ({
      mesh: { visible: true }, recordType, layer,
    });

    it('hides a record type that is in the hidden set', () => {
      const stat = entry('STAT');
      const door = entry('DOOR');
      applyCellVisibility([stat, door], new Set(['STAT']), DEFAULT_LAYER_VISIBILITY);
      expect(stat.mesh.visible).toBe(false);
      expect(door.mesh.visible).toBe(true);
    });

    it('hides a classified entry when its layer is off, even if its record type is not hidden', () => {
      const room = entry('STAT', 'room');
      const trigger = entry('STAT', 'trigger');
      applyCellVisibility([room, trigger], undefined, { ...DEFAULT_LAYER_VISIBILITY, room: false });
      expect(room.mesh.visible).toBe(false);
      expect(trigger.mesh.visible).toBe(true);
    });

    it('keeps unclassified entries visible when every layer is off', () => {
      const plain = entry('STAT');
      const effect = entry('STAT', 'effect');
      const allOff: LayerVisibility = { room: false, trigger: false, marker: false, effect: false };
      applyCellVisibility([plain, effect], undefined, allOff);
      expect(plain.mesh.visible).toBe(true);
      expect(effect.mesh.visible).toBe(false);
    });

    it('re-shows an entry when its layer is turned back on', () => {
      const marker = entry('(markers)', 'marker');
      applyCellVisibility([marker], undefined, { ...DEFAULT_LAYER_VISIBILITY, marker: false });
      expect(marker.mesh.visible).toBe(false);
      applyCellVisibility([marker], undefined, DEFAULT_LAYER_VISIBILITY);
      expect(marker.mesh.visible).toBe(true);
    });

    it('hides a marker model and its placeholder together when the marker layer is off', () => {
      const model = entry('(markers)', 'marker');
      const placeholder = entry('(markers)', 'marker');
      applyCellVisibility([model, placeholder], undefined, { ...DEFAULT_LAYER_VISIBILITY, marker: false });
      expect(model.mesh.visible).toBe(false);
      expect(placeholder.mesh.visible).toBe(false);
    });
  });
});

describe('cellInstances', () => {
  const placed = (formKey: string, x: number): CellPlacedReference => ({
    formKey,
    recordType: 'PlacedObject',
    baseType: 'STAT',
    baseFormKey: '000002:Fallout4.esm',
    modelPath: 'Clutter/Lamp.nif',
    position: { x, y: 0, z: 0 },
    rotation: { x: 0, y: 0, z: 0 },
    scale: 1,
  });

  describe('applyHidden', () => {
    const instanceFor = (ref: CellPlacedReference, local?: THREE.Matrix4, billboard = false) => {
      const mesh = new THREE.InstancedMesh(new THREE.BoxGeometry(1, 1, 1), new THREE.MeshBasicMaterial(), 1);
      const entry: InstanceRef = { mesh, id: 0, ref, billboard, local };
      return { mesh, keyToInstances: new Map([[ref.formKey, [entry]]]) };
    };
    const matrixOf = (mesh: THREE.InstancedMesh) => {
      const m = new THREE.Matrix4();
      mesh.getMatrixAt(0, m);
      return m.elements;
    };

    it('applies the local matrix after the reference transform', () => {
      const local = new THREE.Matrix4().makeScale(2, 3, 4);
      const { mesh, keyToInstances } = instanceFor(placed('a', 10), local);
      applyHidden(keyToInstances, undefined, new THREE.Vector3());
      const e = matrixOf(mesh);
      expect([e[0], e[5], e[10]]).toEqual([2, 3, 4]);
      expect([e[12], e[13], e[14]]).toEqual([10, 0, 0]);
    });

    it('subtracts the cell centre from the reference position', () => {
      const { mesh, keyToInstances } = instanceFor(placed('a', 10));
      applyHidden(keyToInstances, undefined, new THREE.Vector3(10, 0, 0));
      expect(matrixOf(mesh)[12]).toBe(0);
    });

    it('collapses a hidden reference to zero scale and keeps the local matrix out of it', () => {
      const { mesh, keyToInstances } = instanceFor(placed('a', 10), new THREE.Matrix4().makeScale(2, 2, 2));
      applyHidden(keyToInstances, new Set(['a']), new THREE.Vector3());
      expect([matrixOf(mesh)[0], matrixOf(mesh)[5], matrixOf(mesh)[10]]).toEqual([0, 0, 0]);
    });

    it('leaves billboard entries alone', () => {
      const { mesh, keyToInstances } = instanceFor(placed('a', 10), undefined, true);
      applyHidden(keyToInstances, new Set(['a']), new THREE.Vector3());
      expect(matrixOf(mesh)[0]).toBe(1);
      expect(matrixOf(mesh)[12]).toBe(0);
    });
  });

  describe('refRotation', () => {
    it('builds a negated XYZ-ordered euler from the reference angles', () => {
      const euler = refRotation(0.1, 0.2, 0.3);
      expect(euler.order).toBe('XYZ');
      expect([euler.x, euler.y, euler.z]).toEqual([-0.1, -0.2, -0.3]);
      const quat = new THREE.Quaternion().setFromEuler(euler);
      const expected = new THREE.Quaternion().setFromEuler(new THREE.Euler(-0.1, -0.2, -0.3, 'XYZ'));
      expect(quat.angleTo(expected)).toBeLessThan(1e-6);
    });

    it('keeps XYZ order rather than the ZYX order a Rz*Ry*Rx product would use', () => {
      const xyz = new THREE.Quaternion().setFromEuler(refRotation(0.7, 0.4, 0.2));
      const zyx = new THREE.Quaternion().setFromEuler(new THREE.Euler(-0.7, -0.4, -0.2, 'ZYX'));
      expect(xyz.angleTo(zyx)).toBeGreaterThan(0.01);
    });

    it('writes into the supplied euler when one is given', () => {
      const target = new THREE.Euler();
      expect(refRotation(1, 2, 3, target)).toBe(target);
      expect([target.x, target.y, target.z, target.order]).toEqual([-1, -2, -3, 'XYZ']);
    });
  });

  describe('refScale', () => {
    it('keeps a positive scale', () => {
      expect(refScale(2.5)).toBe(2.5);
      expect(refScale(0.001)).toBe(0.001);
    });

    it('falls back to 1 for zero, negative and non-numeric scales', () => {
      expect(refScale(0)).toBe(1);
      expect(refScale(-3)).toBe(1);
      expect(refScale(Number.NaN)).toBe(1);
    });
  });
});

const splineData = { slack: 0.375, thickness: 4, halfExtents: { x: 100, y: 0, z: 0 }, windDetachedEnd: null };

describe('cellSpline', () => {
  it('sags by the slack and keeps a taut spline straight', () => {
    expect(splineSag(200, 0)).toBe(0);
    expect(splineSag(200, 0.375)).toBeCloseTo(75);
    expect(splineSag(200, -1)).toBe(0);
  });

  it('runs between the two ends and dips lowest in the middle', () => {
    const points = splinePoints(splineData, 4);
    expect(points).toHaveLength(5);
    expect(points[0].distanceTo(new THREE.Vector3(-100, 0, 0))).toBeCloseTo(0);
    expect(points[4].distanceTo(new THREE.Vector3(100, 0, 0))).toBeCloseTo(0);
    expect(points[2].x).toBe(0);
    expect(points[2].z).toBeCloseTo(-75);
    expect(points[1].z).toBeGreaterThan(points[2].z);
  });

  it('draws each spline reference as its own tube at its placement and skips it as a placeholder', () => {
    const ref = {
      formKey: '000901:P.esp', recordType: 'REFR', baseFormKey: '000500:A.esm', modelPath: null,
      position: { x: 110, y: 20, z: 30 }, rotation: { x: 0, y: 0, z: Math.PI / 2 }, scale: 2, spline: splineData,
    } as CellPlacedReference;
    const groups = groupCellReferences([ref], {});
    expect(groups.splines).toEqual([ref]);
    expect(groups.placeholders).toEqual([]);
    const disposables: { dispose: () => void }[] = [];
    const [built] = buildSplineMeshes(groups.splines, new THREE.Vector3(10, 20, 30), disposables);
    const matrix = new THREE.Matrix4();
    built.mesh.getMatrixAt(0, matrix);
    expect(new THREE.Vector3().setFromMatrixPosition(matrix).toArray()).toEqual([100, 0, 0]);
    const end = new THREE.Vector3(1, 0, 0).applyMatrix4(matrix);
    expect(end.x).toBeCloseTo(100);
    expect(end.y).toBeCloseTo(-2);
    expect(built.mesh.userData.refs).toEqual([ref]);
    expect(built.mesh.geometry).toBeInstanceOf(THREE.TubeGeometry);
    expect(disposables).toHaveLength(2);
  });
});

function placed(index: number, x: number, y: number, modelPath: string): CellPlacedReference {
  return {
    formKey: `${index.toString(16).padStart(6, '0')}:Test.esm`,
    recordType: 'REFR',
    baseFormKey: '000800:Test.esm',
    modelPath,
    position: { x, y, z: 0 },
    rotation: { x: 0, y: 0, z: 0 },
    scale: 1,
  };
}

function square(billboard = false): CellGeoMap[string] {
  return {
    fo4: true,
    shapes: [{
      name: 'shape', verts: [0, 0, 0, 64, 0, 0, 0, 64, 0], tris: [0, 1, 2], normals: [], uvs: [],
      ...(billboard ? { billboard: true, world: new THREE.Matrix4().toArray() } : {}),
    }],
  } as CellGeoMap[string];
}

function drawnFrom(scene: THREE.Scene, camera: THREE.PerspectiveCamera): THREE.InstancedMesh[] {
  camera.updateMatrixWorld();
  const frustum = new THREE.Frustum().setFromProjectionMatrix(
    new THREE.Matrix4().multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse));
  const drawn: THREE.InstancedMesh[] = [];
  scene.traverse(object => {
    if (object instanceof THREE.InstancedMesh && (!object.frustumCulled || frustum.intersectsObject(object))) drawn.push(object);
  });
  return drawn;
}

// Regression: every cell mesh was drawn every frame wherever the camera looked, so moving around a large cell lagged.
describe('buildCellMeshes', () => {
  it('lets the renderer skip models behind the camera but keeps billboards drawn, and a moved instance stays drawn', () => {
    const geometry: CellGeoMap = { 'meshes\\tree.nif': square(true) };
    const references: CellPlacedReference[] = [];
    for (let model = 0; model < 20; model++) {
      const path = `meshes\\rock${model}.nif`;
      geometry[path] = square();
      const x = model < 10 ? -20000 : 20000;
      for (let i = 0; i < 5; i++) references.push(placed(model * 10 + i, x + i * 100, 0, path));
    }
    references.push(placed(999, -20000, 0, 'meshes\\tree.nif'));
    const scene = new THREE.Scene();
    const groups = groupCellReferences(references, geometry);
    const build = buildCellMeshes(scene, groups, geometry, new THREE.Vector3(), new Map(), null);

    const camera = new THREE.PerspectiveCamera(55, 1, 1, 100000);
    camera.up.set(0, 0, 1);
    camera.position.set(15000, 0, 2000);
    camera.lookAt(20000, 0, 0);
    const drawn = drawnFrom(scene, camera);
    const tree = build.billboardGroups[0].inst;
    expect(build.pickables.filter(mesh => mesh instanceof THREE.InstancedMesh)).toHaveLength(21);
    expect(drawn).toHaveLength(11);
    expect(drawn).toContain(tree);
    expect(tree.frustumCulled).toBe(false);

    const far = drawn.find(mesh => mesh !== tree) as THREE.InstancedMesh;
    const hidden = scene.children.find(child => child instanceof THREE.InstancedMesh && child !== tree && !drawn.includes(child)) as THREE.InstancedMesh;
    hidden.setMatrixAt(0, new THREE.Matrix4().makeTranslation(20200, 0, 0));
    growCullingSphere(hidden, 0);
    expect(drawnFrom(scene, camera)).toContain(hidden);
    expect(drawnFrom(scene, camera)).toContain(far);
  });

  // Regression: drop to ground rests an object on the light shaft that shares a model with solid shapes.
  it('leaves a hideable effect shape out of the solid meshes of its model', () => {
    const plain = (square() as NifGeo).shapes[0];
    const geometry: CellGeoMap = { 'meshes\\lamp.nif': { fo4: true, shapes: [plain, { ...plain, effectShader: true }] } };
    const groups = groupCellReferences([placed(1, 0, 0, 'meshes\\lamp.nif')], geometry);
    const build = buildCellMeshes(new THREE.Scene(), groups, geometry, new THREE.Vector3(), new Map(), null);
    expect(build.pickables).toHaveLength(2);
    expect(build.solidMeshes).toHaveLength(1);
  });

  // Regression: drop to ground rests an object on the light shaft inside a static collection part.
  it('leaves a hideable effect shape out of the solid meshes of a static collection part', () => {
    const plain = (square() as NifGeo).shapes[0];
    const geometry: CellGeoMap = { 'meshes\\lamp.nif': { fo4: true, shapes: [plain, { ...plain, effectShader: true }] } };
    const collection = {
      ...placed(1, 0, 0, ''),
      scolParts: [{ modelPath: 'meshes\\lamp.nif', placements: [{ x: 0, y: 0, z: 0, rx: 0, ry: 0, rz: 0, scale: 1 }] }],
    };
    const groups = groupCellReferences([collection], geometry);
    const build = buildCellMeshes(new THREE.Scene(), groups, geometry, new THREE.Vector3(), new Map(), null);
    expect(build.pickables).toHaveLength(2);
    expect(build.solidMeshes).toHaveLength(1);
  });
});
