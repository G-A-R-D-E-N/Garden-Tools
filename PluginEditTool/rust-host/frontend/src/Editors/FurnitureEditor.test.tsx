import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import FurnitureEditor from './FurnitureEditor';
import { FURNITURE_HINTS, FURNITURE_SECTIONS, markersOf, markersPayload, planOf, toggledBit } from './furniture/furnitureData';
import { LINK_TARGETS } from './record/linkTargets';
import { OTHER_SECTION, placeFields, snapshotOf } from './record/recordModel';
import { matrixJson, stubRecordBackend, type RowSpec } from './record/recordTestHarness';
import { loadSchema } from './record/schemaFixture';
import type { ConflictMatrix } from '../core/backend';
import { markerObjects, type PreviewMarker } from '../assetBrowser/preview/previewRenderer';
import * as THREE from 'three';

const previewed = vi.hoisted(() => ({ calls: [] as Array<{ modelPath: string; markers?: readonly unknown[] }> }));
vi.mock('../assetBrowser/preview/OrbitPreview', () => ({
  default: (props: { modelPath: string; markers?: readonly unknown[] }) => {
    previewed.calls.push(props);
    return <div>orbit {props.modelPath}</div>;
  },
}));

const CHAIR = '000D10:Patch.esp';
const KEYWORD = '000C00:Patch.esp';
const ACTIVE = 0xFFC00001;

const MARKERS: Record<string, string | RowSpec> = {
  ActiveMarkers: String(ACTIVE),
  'MarkerOffsetX\\Count': '2', 'MarkerOffsetX[0]': '10', 'MarkerOffsetX[1]': '-20',
  'MarkerOffsetY\\Count': '2', 'MarkerOffsetY[0]': '5', 'MarkerOffsetY[1]': '0',
  'MarkerOffsetZ\\Count': '2', 'MarkerOffsetZ[0]': '0', 'MarkerOffsetZ[1]': '30',
  'MarkerRotationZ\\Count': '2', 'MarkerRotationZ[0]': '0', 'MarkerRotationZ[1]': '3.1416',
  'MarkerEntryTypes\\Count': '2', 'MarkerEntryTypes[0]': '1', 'MarkerEntryTypes[1]': '3',
  'MarkerKeyword\\Count': '2', 'MarkerKeyword[0]': { value: KEYWORD, ref: true }, 'MarkerKeyword[1]': { value: '', ref: true },
  'MarkerIndex\\Count': '0', 'MarkerEntryType\\Count': '0',
};

function install(rows: Record<string, string | RowSpec>) {
  return stubRecordBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: CHAIR })),
    GetConflictMatrix: async () => matrixJson('FURN', CHAIR, 'Patch.esp', 'MyChair', rows),
    SetFurnitureMarkers: vi.fn(async () => 'ok'),
    AddElement: vi.fn(async () => 'ok'),
  });
}

async function openChair() {
  render(<FurnitureEditor onBack={() => undefined} />);
  fireEvent.change(screen.getByLabelText('New furniture editor ID'), { target: { value: 'MyChair' } });
  await waitFor(() => expect((screen.getByLabelText('Create furniture in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
  fireEvent.click(screen.getByRole('button', { name: 'New furniture' }));
  await screen.findByText(/Editing MyChair/);
}

const sentMarkers = (backend: ReturnType<typeof install>) => JSON.parse((backend.SetFurnitureMarkers.mock.calls[0] as string[])[2]);

afterEach(() => {
  cleanup();
});

describe('FurnitureEditor', () => {
  it('reads the markers into rows and a plan, and turns a marker on through the interaction bits', async () => {
    const backend = install(MARKERS);
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    expect(await screen.findByRole('img', { name: 'Markers seen from above: 2 markers, 1 turned on' })).toBeTruthy();
    const second = within(screen.getByRole('group', { name: 'Marker 2' }));
    expect((second.getByLabelText('Marker 2 x') as HTMLInputElement).value).toBe('-20');
    fireEvent.click(second.getByRole('checkbox', { name: 'On' }));
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\ActiveMarkers', String(toggledBit(ACTIVE, 1))));
  });

  it('moves a marker by rewriting the list and puts its keyword back on its new row', async () => {
    const backend = install(MARKERS);
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Move marker 1 down' }));
    await waitFor(() => expect(backend.SetFurnitureMarkers).toHaveBeenCalled());
    expect(sentMarkers(backend)).toEqual([
      { enabled: false, offsetX: -20, offsetY: 0, offsetZ: 30, rotationZ: 3.1416, entryTypes: 3 },
      { enabled: true, offsetX: 10, offsetY: 5, offsetZ: 0, rotationZ: 0, entryTypes: 1 },
    ]);
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\MarkerKeyword[1]', KEYWORD));
    expect(backend.SetField.mock.invocationCallOrder[0]).toBeGreaterThan(backend.SetFurnitureMarkers.mock.invocationCallOrder[0]);
  });

  it('drops the entry rows of a removed marker and renumbers the rest', async () => {
    const backend = install({ ...MARKERS, 'MarkerIndex\\Count': '3', 'MarkerIndex[0]': '0', 'MarkerIndex[1]': '1', 'MarkerIndex[2]': '1' });
    backend.RemoveElement = vi.fn(async () => 'ok');
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Remove marker 1' }));
    await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\Markers[0]'));
    expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\MarkerIndex[1]', '0');
    expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\MarkerIndex[2]', '0');
    expect(backend.RemoveElement.mock.invocationCallOrder[0]).toBeGreaterThan(
      Math.max(...backend.SetField.mock.invocationCallOrder.slice(0, 2)));
  });

  it('still puts the keywords back and says so when an entry row cannot be moved', async () => {
    const backend = install({ ...MARKERS, 'MarkerKeyword[0]': { value: '', ref: true }, 'MarkerKeyword[1]': { value: KEYWORD, ref: true },
      'MarkerIndex\\Count': '1', 'MarkerIndex[0]': '0' });
    backend.RemoveElement = vi.fn(async () => { throw new Error('locked'); });
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Remove marker 1' }));
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\MarkerKeyword[0]', KEYWORD));
    expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\Markers[0]');
    expect(await screen.findByText(/disabled entry point rows could not all be moved/)).toBeTruthy();
  });

  it('adds a marker next to the last one and refuses a 23rd', async () => {
    const backend = install(MARKERS);
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Add marker' }));
    await waitFor(() => expect(backend.SetFurnitureMarkers).toHaveBeenCalled());
    const sent = sentMarkers(backend);
    expect(sent).toHaveLength(3);
    expect(sent[2]).toEqual({ enabled: true, offsetX: 30, offsetY: 0, offsetZ: 30, rotationZ: 3.1416, entryTypes: 1 });

    cleanup();
    const full: Record<string, string> = { 'MarkerOffsetX\\Count': '22' };
    for (let i = 0; i < 22; i++) full[`MarkerOffsetX[${i}]`] = String(i);
    install(full);
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    expect((await screen.findByRole('button', { name: 'Add marker' }) as HTMLButtonElement).disabled).toBe(true);
    expect(screen.getByText('A furniture record holds at most 22 markers.')).toBeTruthy();
  });

  it('adds the first entry row straight to the marker list of a record without one', async () => {
    const backend = install(MARKERS);
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Entry points' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Add entry row' }));
    await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', CHAIR, 'FURN\\Markers', 'Element'));
  });

  it('reads an old form version record from the short marker rows and sends no entry types', () => {
    const matrix = JSON.parse(matrixJson('FURN', CHAIR, 'Patch.esp', 'Old', {
      ActiveMarkers: '1', 'MarkerOffsetXBelow125\\Count': '1', 'MarkerOffsetXBelow125[0]': '4', 'MarkerRotationZBelow125[0]': '1.5',
      'MarkerKeywordBelow125[0]': { value: KEYWORD, ref: true },
    })) as ConflictMatrix;
    const set = markersOf(snapshotOf(matrix, 'Patch.esp')!);
    expect(set.suffix).toBe('Below125');
    expect(set.markers).toEqual([{ enabled: true, offsetX: 4, offsetY: 0, offsetZ: 0, rotationZ: 1.5, entryTypes: 0, keyword: KEYWORD }]);
    expect(JSON.parse(markersPayload(set, set.markers))).toEqual([{ enabled: true, offsetX: 4, offsetY: 0, offsetZ: 0, rotationZ: 1.5 }]);
  });

  it('draws a marker turned a quarter right as facing right on the plan', () => {
    const { points } = planOf([{ enabled: true, offsetX: 0, offsetY: 0, offsetZ: 0, rotationZ: Math.PI / 2, entryTypes: 1, keyword: '' }], 200);
    expect(points[0].tipX).toBeGreaterThan(points[0].x);
    expect(Math.abs(points[0].tipY - points[0].y)).toBeLessThan(0.001);
  });

  it('shows the markers as pins on the furniture model, and no model view without a model', async () => {
    install({ ...MARKERS, Model: 'Furniture\\Chair.nif' });
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    expect(await screen.findByText('orbit Furniture\\Chair.nif')).toBeTruthy();
    expect(previewed.calls.at(-1)?.markers).toEqual([
      { x: 10, y: 5, z: 0, rotation: 0, on: true },
      { x: -20, y: 0, z: 30, rotation: 3.1416, on: false },
    ]);

    cleanup();
    install(MARKERS);
    await openChair();
    fireEvent.click(screen.getByRole('tab', { name: 'Markers' }));
    await screen.findByRole('img', { name: 'Markers seen from above: 2 markers, 1 turned on' });
    expect(screen.queryByText(/^orbit/)).toBeNull();
  });

  it('builds a pin at each marker offset whose cone points the way the plan draws it', () => {
    const quarter: PreviewMarker = { x: 40, y: -8, z: 12, rotation: Math.PI / 2, on: true };
    const { group, owned } = markerObjects([quarter, { ...quarter, rotation: 0, on: false }], 10);
    expect(group.children).toHaveLength(2);
    const pin = group.children[0];
    expect(pin.position.toArray()).toEqual([40, -8, 12]);
    group.updateMatrixWorld(true);
    const cone = (pin.children[1] as THREE.Mesh).geometry;
    cone.computeBoundingBox();
    const tip = cone.boundingBox!.getCenter(new THREE.Vector3()).applyMatrix4(pin.matrixWorld);
    expect(tip.x).toBeGreaterThan(40);
    expect(Math.abs(tip.y + 8)).toBeLessThan(0.001);
    const off = (group.children[1].children[0] as THREE.Mesh).material as THREE.MeshBasicMaterial;
    expect(off.transparent).toBe(true);
    expect(owned).toHaveLength(4);
  });

  it('places every schema field and agrees with the schema link targets', async () => {
    const schema = (await loadSchema(['FURN'])).get('FURN')!;
    expect(placeFields(schema.bases, FURNITURE_SECTIONS).get(OTHER_SECTION)).toEqual([]);
    expect(Object.keys(FURNITURE_HINTS).filter(base => !schema.bases.includes(base) && base !== 'Full' && base !== 'Keywords')).toEqual([]);
    for (const [base, targets] of schema.targets) expect(LINK_TARGETS.FURN?.[base], base).toBe(targets.join(','));
  });
});
