import * as THREE from 'three';
import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { useEffect } from 'react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import useReferenceRelations, { type RelationsAttach } from './useReferenceRelations';
import { buildRelationLines, drawableRelations, parseRelations, relationColour } from './referenceRelations';
import type { CellHost, CellPlacedReference } from '../../../core/backend';
import type { CellSceneHost } from '../viewport/CellViewport';

const reply = {
  formKey: '000900:Base.esm',
  cell: '000800:Base.esm',
  position: { x: 1, y: 2, z: 3 },
  relations: [
    { kind: 'enableParent', formKey: '000901:Base.esm', editorId: 'ParentMarker', signature: 'REFR', keyword: null,
      cell: '000800:Base.esm', position: { x: 10, y: 0, z: 0 }, missing: false },
    { kind: 'linkedRef', formKey: '000902:Base.esm', editorId: null, signature: 'REFR',
      keyword: { formKey: '000820:Base.esm', editorId: 'LinkWire' }, cell: '000800:Base.esm', position: { x: 20, y: 0, z: 0 }, missing: false },
    { kind: 'teleportDoor', formKey: '000A00:Base.esm', editorId: 'OtherDoor', signature: 'REFR', keyword: null,
      cell: '000801:Base.esm', position: { x: 500, y: 600, z: 700 }, missing: false },
    { kind: 'bogus', formKey: '000903:Base.esm' },
  ],
};

const ref = (formKey: string): CellPlacedReference => ({ formKey, recordType: 'REFR', position: { x: 0, y: 0, z: 0 } } as CellPlacedReference);

afterEach(cleanup);

describe('referenceRelations', () => {
  it('parses a reply and drops unknown kinds', () => {
    const parsed = parseRelations(JSON.stringify(reply));
    expect(parsed?.relations.map(r => r.kind)).toEqual(['enableParent', 'linkedRef', 'teleportDoor']);
    expect(parseRelations('not json')).toBeNull();
    expect(parseRelations('{"relations":[]}')).toBeNull();
  });

  it('draws same-cell targets, and outside an interior only other-cell targets that are in the scene', () => {
    const parsed = parseRelations(JSON.stringify(reply))!;
    const sameCell = ['000901:Base.esm', '000902:Base.esm'];
    expect(drawableRelations(parsed, true, () => true).map(r => r.formKey)).toEqual(sameCell);
    expect(drawableRelations(parsed, false, () => false).map(r => r.formKey)).toEqual(sameCell);
    expect(drawableRelations(parsed, false, key => key === '000A00:Base.esm')).toHaveLength(3);
    expect(drawableRelations({ ...parsed, cell: null }, true, () => false)).toEqual([]);
  });

  it('builds one coloured segment per drawn relation, offset by the world centre', () => {
    const parsed = parseRelations(JSON.stringify(reply))!;
    const lines = buildRelationLines(parsed, true, new THREE.Vector3(1, 0, 0), () => false)!;
    const pos = lines.geometry.getAttribute('position');
    expect(pos.count).toBe(4);
    expect([pos.getX(0), pos.getY(0), pos.getZ(0)]).toEqual([0, 2, 3]);
    expect(pos.getX(1)).toBe(9);
    const colour = lines.geometry.getAttribute('color');
    expect(new THREE.Color(colour.getX(2), colour.getY(2), colour.getZ(2)).getHex()).toBe(relationColour('linkedRef'));
    expect(buildRelationLines({ ...parsed, position: null }, true, new THREE.Vector3(), () => true)).toBeNull();
  });
});

describe('useReferenceRelations', () => {
  const fixture = (references: CellPlacedReference[]) => {
    const cell = { GetReferenceRelations: vi.fn(async () => JSON.stringify(reply)) };
    const onSelect = vi.fn();
    const onLoadCell = vi.fn();
    const attachRef: { current: RelationsAttach | null } = { current: null };
    function Harness({ refs = references, selected = '000900:Base.esm' }: { refs?: CellPlacedReference[]; selected?: string }) {
      const r = useReferenceRelations({
        cell: cell as unknown as CellHost, selectedKey: selected, revision: 0, interior: true,
        references: refs, onSelect, onLoadCell, log: vi.fn(),
      });
      useEffect(() => { attachRef.current = r.attach; });
      return <>{r.element}</>;
    }
    const scene = new THREE.Scene();
    const focus = vi.fn();
    const host = { scene, worldCenter: new THREE.Vector3(), focus } as unknown as CellSceneHost;
    return { cell, onSelect, onLoadCell, attachRef, Harness, scene, focus, host };
  };

  it('lists the relations, draws their lines and selects a same-cell target with the camera on it', async () => {
    const f = fixture([ref('000900:Base.esm'), ref('000901:Base.esm'), ref('000902:Base.esm')]);
    render(<f.Harness />);
    await screen.findByText('ParentMarker');
    expect(screen.getByText('Linked ref (LinkWire)')).toBeTruthy();
    act(() => { f.attachRef.current!(f.host); });
    expect(f.scene.children.some(c => c instanceof THREE.LineSegments)).toBe(true);

    fireEvent.click(screen.getAllByText('Go to')[0]);
    expect(f.onSelect).toHaveBeenCalledWith('000901:Base.esm');
    expect(f.focus).toHaveBeenCalledWith('000901:Base.esm');
    expect(f.onLoadCell).not.toHaveBeenCalled();
  });

  it('loads the other cell for a target outside it and focuses the target once that cell is in the scene', async () => {
    const f = fixture([ref('000900:Base.esm')]);
    const view = render(<f.Harness />);
    await screen.findByText('OtherDoor');
    fireEvent.click(screen.getAllByText('Go to')[2]);
    expect(f.onLoadCell).toHaveBeenCalledWith('000801:Base.esm', '000A00:Base.esm');
    expect(f.focus).not.toHaveBeenCalled();

    act(() => { f.attachRef.current!(f.host); });
    expect(f.focus).not.toHaveBeenCalled();

    view.rerender(<f.Harness refs={[ref('000A00:Base.esm')]} />);
    let detach = () => {};
    act(() => { detach = f.attachRef.current!(f.host); });
    expect(f.focus).toHaveBeenCalledWith('000A00:Base.esm');
    detach();
    act(() => { detach = f.attachRef.current!(f.host); });
    expect(f.focus).toHaveBeenCalledTimes(1);
    detach();
    await waitFor(() => expect(f.scene.children.some(c => c instanceof THREE.LineSegments)).toBe(false));
  });

  it('drops a pending focus once a different set of references loads without the target', async () => {
    const f = fixture([ref('000900:Base.esm')]);
    const view = render(<f.Harness />);
    await screen.findByText('OtherDoor');
    fireEvent.click(screen.getAllByText('Go to')[2]);

    view.rerender(<f.Harness refs={[ref('000B00:Base.esm')]} />);
    act(() => { f.attachRef.current!(f.host); });
    view.rerender(<f.Harness refs={[ref('000A00:Base.esm')]} />);
    act(() => { f.attachRef.current!(f.host); });
    expect(f.focus).not.toHaveBeenCalled();
  });

  it('drops a pending focus when another reference is picked before the target cell loads', async () => {
    const f = fixture([ref('000900:Base.esm'), ref('000B00:Base.esm')]);
    const view = render(<f.Harness />);
    await screen.findByText('OtherDoor');
    fireEvent.click(screen.getAllByText('Go to')[2]);
    view.rerender(<f.Harness selected="000B00:Base.esm" />);
    view.rerender(<f.Harness refs={[ref('000A00:Base.esm')]} selected="000B00:Base.esm" />);
    act(() => { f.attachRef.current!(f.host); });
    expect(f.focus).not.toHaveBeenCalled();
  });
});
