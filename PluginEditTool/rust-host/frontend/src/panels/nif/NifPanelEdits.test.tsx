import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { RefObject } from 'react';
import type { NifHost } from '../../core/backend';
import { unsavedLabels } from '../../core/unsavedWork';
import type { ConfirmRequest } from '../../core/useDialogs';
import type { SegmentTable } from '../../nifmodes/segmentsModel';
import type { NifShapeGeo } from './nifGeo';
import NifPanel from './NifPanel';
import {
  DEFAULT_SETTINGS, cornerColours, extendStroke, segmentColour, shiftTool, strokeRequest, type PaintPoint,
} from './paint/paintModel';
import type { PaintHandlers } from './paint/paintScene';
import WeightPaint from './paint/WeightPaint';

const dialogs = vi.hoisted(() => ({ confirm: vi.fn<(req: ConfirmRequest) => Promise<boolean>>() }));
type ViewportProps = {
  connectPoints?: { world: number[]; active: boolean }[];
  highlight?: unknown;
  onPickVertex?: (block: number, vertex: number) => void;
};
const viewport = vi.hoisted(() => ({
  render: vi.fn<(props: ViewportProps) => null>(),
}));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: dialogs.confirm }) }));
vi.mock('./NifViewport', () => ({
  default: (props: ViewportProps) => {
    viewport.render(props);
    return null;
  },
}));

const paintStage = vi.hoisted(() => ({ handlers: null as unknown }));
vi.mock('./paint/paintScene', () => ({
  mountPaintScene: (_mount: unknown, _geo: unknown, _reference: unknown, handlers: unknown) => {
    paintStage.handlers = handlers;
    return {
      setActive: () => {}, setColours: () => {}, setBrush: () => {}, setTrail: () => {}, setWireframe: () => {},
      setRunning: () => {}, dispose: () => undefined,
    };
  },
}));

const A = 'C:\\mods\\a.nif';
const B = 'C:\\mods\\b.nif';
const C = 'C:\\mods\\c.nif';
const MA = 'C:\\mods\\a.bgsm';
const MB = 'C:\\mods\\b.bgsm';

const geo = vi.fn<(path: string) => Promise<string>>();
const tree = vi.fn<(path: string) => Promise<string>>();
const applyEdits = vi.fn<(path: string, editsJson: string, outNif: string, expectedSource?: string) => Promise<string>>();
const stage = vi.fn<(name: string, base64: string) => Promise<string>>();
const browseSave = vi.fn<(title: string, filter: string) => Promise<string>>();
const inspect = vi.fn<(path: string) => Promise<string>>();
const setFields = vi.fn<(path: string, fieldsJson: string, outPath: string, overwrite: boolean) => Promise<string>>();
const connectPoints = vi.fn<(path: string) => Promise<string>>();
const applyConnectPoints = vi.fn<(path: string, opsJson: string, outNif: string) => Promise<string>>();
let connectJson = '[]';
const uvOp = vi.fn<(op: string, argsJson: string) => Promise<string>>();
const vertexColorGet = vi.fn<(path: string) => Promise<string>>();
const vertexColorSet = vi.fn<(...args: unknown[]) => Promise<string>>();
const PAINT_GEO = JSON.stringify({
  fo4: true,
  shapes: [{
    name: 'Tri', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [],
    uvs: [0.25, 0.25, 0.75, 0.25, 0.25, 0.5], block: 7,
  }],
});
const PAINT_INFO = JSON.stringify({ shapes: [{ block: 7, name: 'Tri', vertices: 3, color: { present: true } }] });
const QUAD_GEO = JSON.stringify({
  fo4: true,
  shapes: [{
    name: 'Quad', verts: [0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0], tris: [0, 1, 2, 0, 2, 3], normals: [],
    uvs: [0.25, 0.25, 0.75, 0.25, 0.75, 0.75, 0.25, 0.75], block: 7,
  }],
});
const MIXED_GEO = JSON.stringify({
  fo4: true,
  shapes: [
    { name: 'Tri', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [0.25, 0.25, 0.75, 0.25, 0.25, 0.5], block: 7 },
    { name: 'Bare', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [], block: 9 },
  ],
});

const CONNECT_BLOCKS = [{
  block: 2, type: 'BSConnectPoint::Parents', name: 'CPA',
  points: [
    { parent: 'Chest', name: 'P-Muzzle', rotation: [1, 0, 0, 0], translation: [1, 2, 3], scale: 1, world: [11, 2, 3] },
    { parent: '', name: 'P-Grip', rotation: [1, 0, 0, 0], translation: [-4, 0.25, 8], scale: 2, world: [-4, 0.25, 8] },
  ],
}];

const labelOf = (path: string) => (path.endsWith('a.nif') || path.endsWith('a.bgsm') ? 'Alpha' : 'Beta');

function treeFor(name: string) {
  return JSON.stringify({
    fo4: true, file: name, source: `${name}-sha`,
    blocks: [{ id: 1, type: 'NiNode', name, group: 'Nodes', cat: '',
      fields: [{ key: 'name', label: 'Name', type: 'string', value: name }] }],
  });
}

function fieldsFor(value: string) {
  return JSON.stringify({
    fileName: 'skin.bgsm', version: 2,
    fields: [{ name: 'Texture', section: 'material', type: 'string', value }],
  });
}

function stubBridge() {
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: {
        nif: {
          StageDroppedFile: stage, BrowseForSave: browseSave, Geo: geo, Tree: tree, ApplyEdits: applyEdits,
          ConnectPoints: connectPoints, ApplyConnectPoints: applyConnectPoints,
          VertexColorGet: vertexColorGet, VertexColorSet: vertexColorSet, UvOp: uvOp,
        },
        material: { Inspect: inspect, SetFields: setFields },
      },
    },
  });
}

function drop(name: string) {
  fireEvent.drop(document.querySelector('.papyrus-drop')!, { dataTransfer: { files: [new File(['payload'], name)] } });
}

function pathInput(pattern: RegExp) {
  return screen.getByPlaceholderText(pattern) as HTMLInputElement;
}

async function loadNif(path: string) {
  fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: path } });
  fireEvent.click(document.querySelector('.nif-load-btn')!);
  await screen.findByDisplayValue(labelOf(path));
}

async function loadMaterial(path: string) {
  fireEvent.change(pathInput(/drag a \.bgsm/), { target: { value: path } });
  fireEvent.click(document.querySelector('.nif-load-btn')!);
  await screen.findByDisplayValue(labelOf(path));
}

function editField(current: string, value: string) {
  fireEvent.change(screen.getByDisplayValue(current), { target: { value } });
}

function save() {
  fireEvent.click(document.querySelector('.nif-save-btn')!);
}

function closeButton() {
  return document.querySelector('.papyrus-close')!;
}

function overlay() {
  return document.querySelector('.papyrus-overlay')!;
}

beforeEach(() => {
  vi.clearAllMocks();
  localStorage.clear();
  dialogs.confirm.mockResolvedValue(true);
  tree.mockImplementation(async p => treeFor(labelOf(p)));
  stage.mockImplementation(async name => 'C:\\staged\\' + name);
  browseSave.mockResolvedValue('C:\\mods\\kept.nif');
  geo.mockResolvedValue(JSON.stringify({ shapes: [] }));
  applyEdits.mockResolvedValue('set OK');
  uvOp.mockImplementation(async op => JSON.stringify(
    op === 'seams_in_selection' ? { pairs: [0, 1] } : op === 'split_plan' ? { sources: [1], tris: [0, 1, 2, 0, 2, 3] } : { ids: [0, 0, 0, 0] }));
  inspect.mockImplementation(async p => fieldsFor(labelOf(p)));
  setFields.mockResolvedValue('Set 1 field(s)');
  connectJson = '[]';
  connectPoints.mockImplementation(async () => connectJson);
  applyConnectPoints.mockResolvedValue('connect points OK (in-process)');
  stubBridge();
});

function lastViewportProps() {
  const calls = viewport.render.mock.calls;
  return calls[calls.length - 1][0];
}

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('NIF connect point markers in the edit viewport', () => {
  it('passes the parent points to the viewport and highlights the focused point', async () => {
    connectJson = JSON.stringify(CONNECT_BLOCKS);
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    fireEvent.focusIn(await screen.findByDisplayValue('P-Grip'));
    await waitFor(() => expect(lastViewportProps().connectPoints).toEqual([
      { world: [11, 2, 3], active: false },
      { world: [-4, 0.25, 8], active: true },
    ]));
  });

  it('refreshes the viewport markers after a connect point save', async () => {
    connectJson = JSON.stringify(CONNECT_BLOCKS);
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    const muzzle = await screen.findByDisplayValue('P-Muzzle');
    await waitFor(() => expect(lastViewportProps().connectPoints?.[0].world).toEqual([11, 2, 3]));
    connectJson = JSON.stringify([{
      ...CONNECT_BLOCKS[0],
      points: [{ ...CONNECT_BLOCKS[0].points[0], translation: [5, 2, 3], world: [15, 2, 3] }, CONNECT_BLOCKS[0].points[1]],
    }]);
    fireEvent.change(muzzle, { target: { value: 'P-Renamed' } });
    fireEvent.click(document.querySelector('.nif-cp-actions .papyrus-run')!);
    await waitFor(() => expect(lastViewportProps().connectPoints?.[0].world).toEqual([15, 2, 3]));
  });

  it('draws no marker for a point whose parent is unresolved or ambiguous', async () => {
    connectJson = JSON.stringify([{
      ...CONNECT_BLOCKS[0],
      points: [
        { parent: 'Ghost', name: 'P-Lost', rotation: [1, 0, 0, 0], translation: [0, 0, 0], scale: 1, resolution: 'unresolved' },
        { parent: 'Twin', name: 'P-Twin', rotation: [1, 0, 0, 0], translation: [0, 0, 0], scale: 1, resolution: 'ambiguous' },
        CONNECT_BLOCKS[0].points[0],
      ],
    }]);
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    await waitFor(() => expect(lastViewportProps().connectPoints).toEqual([{ world: [11, 2, 3], active: false }]));
  });
});

describe('NIF editor keeps edits with the file they belong to (GT-080)', () => {
  it('drops the previous file edits when another file is loaded', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');
    expect(screen.getByText('1 unsaved change')).toBeTruthy();

    await loadNif(B);
    expect(screen.queryByDisplayValue('Alpha edited')).toBeNull();
    expect(screen.getByText('No changes')).toBeTruthy();

    editField('Beta', 'Beta edited');
    save();
    await waitFor(() => expect(applyEdits).toHaveBeenCalled());
    expect(applyEdits.mock.calls[0][0]).toBe(B);
  });

  it('saves to the file loaded into the editor even when its geometry failed to load', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    geo.mockRejectedValueOnce(new Error('no geometry'));
    await loadNif(B);
    editField('Beta', 'Beta edited');
    save();
    await waitFor(() => expect(applyEdits).toHaveBeenCalled());
    expect(applyEdits.mock.calls[0][0]).toBe(B);
  });

  it('keeps the save target when the path input is changed without loading', async () => {
    localStorage.setItem('nif.mode', 'edit');
    geo.mockRejectedValue(new Error('no geometry'));
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: C } });
    save();
    await waitFor(() => expect(applyEdits).toHaveBeenCalled());
    expect(applyEdits.mock.calls[0][0]).toBe(A);
  });

  it('shows the loaded save target next to the save button', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    expect(screen.getByText('Save target: a.nif')).toBeTruthy();
    expect(screen.getByTitle(A)).toBeTruthy();
  });

  it('keeps the edit and shows the ApplyEdits error when a save fails', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');
    applyEdits.mockResolvedValueOnce('Error: file is locked');
    save();
    await screen.findByText('Save failed -- Error: file is locked');
    expect(screen.getByText('1 unsaved change')).toBeTruthy();
    expect(screen.getByDisplayValue('Alpha edited')).toBeTruthy();
    expect(tree).toHaveBeenCalledTimes(1);
  });

  it('drops the previous material edits when another material is loaded', async () => {
    localStorage.setItem('nif.mode', 'materials');
    render(<NifPanel onClose={() => {}} />);
    await loadMaterial(MA);
    editField('Alpha', 'Alpha edited');
    expect(screen.getByText('1 unsaved change')).toBeTruthy();

    await loadMaterial(MB);
    expect(screen.queryByDisplayValue('Alpha edited')).toBeNull();

    editField('Beta', 'Beta edited');
    save();
    await waitFor(() => expect(setFields).toHaveBeenCalled());
    expect(setFields.mock.calls[0][0]).toBe(MB);
  });

  it('saves and reloads the loaded material when the path input is changed without loading', async () => {
    localStorage.setItem('nif.mode', 'materials');
    render(<NifPanel onClose={() => {}} />);
    await loadMaterial(MA);
    editField('Alpha', 'Alpha edited');

    fireEvent.change(pathInput(/drag a \.bgsm/), { target: { value: MB } });
    save();
    await waitFor(() => expect(setFields).toHaveBeenCalled());
    expect(setFields.mock.calls[0][0]).toBe(MA);
    await waitFor(() => expect(inspect).toHaveBeenCalledTimes(2));
    expect(inspect.mock.calls[1][0]).toBe(MA);
    expect(inspect).not.toHaveBeenCalledWith(MB);
  });
});

describe('NIF panel close with unsaved edits (GT-088)', () => {
  it('asks before closing a dirty editor and keeps the edit when cancelled', async () => {
    localStorage.setItem('nif.mode', 'edit');
    dialogs.confirm.mockResolvedValue(false);
    const onClose = vi.fn();
    render(<NifPanel onClose={onClose} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.click(closeButton());
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(onClose).not.toHaveBeenCalled();
    expect(screen.getByDisplayValue('Alpha edited')).toBeTruthy();
  });

  it('closes after the user confirms discarding the dirty edit', async () => {
    localStorage.setItem('nif.mode', 'edit');
    const onClose = vi.fn();
    render(<NifPanel onClose={onClose} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.click(closeButton());
    await waitFor(() => expect(onClose).toHaveBeenCalledTimes(1));
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
  });

  it('does not close silently on a backdrop click over a dirty editor', async () => {
    localStorage.setItem('nif.mode', 'edit');
    dialogs.confirm.mockResolvedValue(false);
    const onClose = vi.fn();
    render(<NifPanel onClose={onClose} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.click(overlay());
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(onClose).not.toHaveBeenCalled();
  });

  it('asks before closing over unsaved material edits', async () => {
    localStorage.setItem('nif.mode', 'materials');
    dialogs.confirm.mockResolvedValue(false);
    const onClose = vi.fn();
    render(<NifPanel onClose={onClose} />);
    await loadMaterial(MA);
    editField('Alpha', 'Alpha edited');

    fireEvent.click(closeButton());
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(onClose).not.toHaveBeenCalled();
  });

  it('closes a clean panel without asking', async () => {
    localStorage.setItem('nif.mode', 'edit');
    const onClose = vi.fn();
    render(<NifPanel onClose={onClose} />);
    await loadNif(A);

    fireEvent.click(closeButton());
    await waitFor(() => expect(onClose).toHaveBeenCalledTimes(1));
    expect(dialogs.confirm).not.toHaveBeenCalled();
  });
});

describe('NIF load and mode switch over unsaved edits (GT-088)', () => {
  it('keeps the current file and edits when a tree load over a dirty editor is cancelled', async () => {
    localStorage.setItem('nif.mode', 'edit');
    dialogs.confirm.mockResolvedValue(false);
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: B } });
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(tree).not.toHaveBeenCalledWith(B);
    expect(screen.getByDisplayValue('Alpha edited')).toBeTruthy();
  });

  it('loads the new file clean after the user confirms the discard', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: B } });
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await screen.findByDisplayValue('Beta');
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.queryByDisplayValue('Alpha edited')).toBeNull();
    expect(screen.getByText('No changes')).toBeTruthy();
  });

  it('keeps the current material and edits when a material load over a dirty editor is cancelled', async () => {
    localStorage.setItem('nif.mode', 'materials');
    dialogs.confirm.mockResolvedValue(false);
    render(<NifPanel onClose={() => {}} />);
    await loadMaterial(MA);
    editField('Alpha', 'Alpha edited');

    fireEvent.change(pathInput(/drag a \.bgsm/), { target: { value: MB } });
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(inspect).not.toHaveBeenCalledWith(MB);
    expect(screen.getByDisplayValue('Alpha edited')).toBeTruthy();
  });

  it('loads the new material clean after the user confirms the discard', async () => {
    localStorage.setItem('nif.mode', 'materials');
    render(<NifPanel onClose={() => {}} />);
    await loadMaterial(MA);
    editField('Alpha', 'Alpha edited');

    fireEvent.change(pathInput(/drag a \.bgsm/), { target: { value: MB } });
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await screen.findByDisplayValue('Beta');
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.queryByDisplayValue('Alpha edited')).toBeNull();
  });

  it('keeps the edit when a mode switch over a dirty editor is cancelled', async () => {
    localStorage.setItem('nif.mode', 'edit');
    dialogs.confirm.mockResolvedValue(false);
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.click(screen.getByRole('button', { name: 'View' }));
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(screen.getByDisplayValue('Alpha edited')).toBeTruthy();
    expect(screen.getByText('1 unsaved change')).toBeTruthy();
  });

  it('switches mode and drops the edit after the user confirms the switch', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    fireEvent.click(screen.getByRole('button', { name: 'Materials' }));
    await screen.findByPlaceholderText(/drag a \.bgsm/);
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.queryByDisplayValue('Alpha edited')).toBeNull();
  });

  it('keeps the open tree and its edits when a same-path reload fails', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');

    tree.mockRejectedValueOnce(new Error('file is locked'));
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await screen.findByText('Could not load tree: file is locked');
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.getByDisplayValue('Alpha edited')).toBeTruthy();
    expect(screen.getByText('1 unsaved change')).toBeTruthy();
  });
});

describe('NIF UV split while a vertex paint is pending', () => {
  it('makes the UV split inert from the paint request until the reload after it', async () => {
    const canvas = vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(null);
    let reload: (value: string) => void = () => {};
    geo.mockResolvedValueOnce(PAINT_GEO)
      .mockImplementationOnce(() => new Promise<string>(resolve => { reload = resolve; }));
    vertexColorGet.mockResolvedValue(PAINT_INFO);
    let finish: (value: string) => void = () => {};
    vertexColorSet.mockImplementationOnce(() => new Promise<string>(resolve => { finish = resolve; }));
    const split = () => document.querySelector('.nif-uv-split')!;
    localStorage.setItem('nif.mode', 'uv');
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & UV' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(false));
    expect(split().hasAttribute('inert')).toBe(false);

    fireEvent.click(screen.getByRole('button', { name: 'Fill all' }));
    await waitFor(() => expect(split().hasAttribute('inert')).toBe(true));
    await act(async () => { finish('vertex color OK (in-process)'); });

    await waitFor(() => expect(geo).toHaveBeenCalledTimes(2));
    expect(split().hasAttribute('inert')).toBe(true);
    await act(async () => { reload(PAINT_GEO); });
    await waitFor(() => expect(split().hasAttribute('inert')).toBe(false));
    canvas.mockRestore();
  });

  it('locks vertex paint while a UV seam split saves (detects paint editable under a split whose reload has not landed)', async () => {
    const canvas = vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(null);
    geo.mockResolvedValue(QUAD_GEO);
    vertexColorGet.mockResolvedValue(PAINT_INFO);
    let respond: (value: string) => void = () => {};
    applyEdits.mockImplementationOnce(() => new Promise<string>(resolve => { respond = resolve; }));
    localStorage.setItem('nif.mode', 'uv');
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & UV' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(false));

    fireEvent.keyDown(document.querySelector('.nif-uv-canvas')!, { key: 'a' });
    fireEvent.click(screen.getByRole('button', { name: 'Mark seam' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Split seams' }) as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByRole('button', { name: 'Split seams' }));
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(1));
    expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(true);

    await act(async () => { respond('set OK'); });
    await waitFor(() => expect(geo).toHaveBeenCalledTimes(2));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(false));
    canvas.mockRestore();
  });
});

describe('NIF loads superseded while pending (audit 140)', () => {
  it('ignores a tree response that a later drop superseded', async () => {
    localStorage.setItem('nif.mode', 'edit');
    let finishA: (value: string) => void = () => {};
    tree.mockImplementationOnce(() => new Promise<string>(resolve => { finishA = resolve; }));
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await waitFor(() => expect(tree).toHaveBeenCalledWith(A));

    drop('b.nif');
    await screen.findByDisplayValue('Beta');
    await act(async () => { finishA(treeFor('Alpha')); });
    expect(screen.getByDisplayValue('Beta')).toBeTruthy();
    expect(screen.queryByDisplayValue('Alpha')).toBeNull();
  });

  it('ignores a geometry response that a later load superseded', async () => {
    localStorage.setItem('nif.mode', 'view');
    let finishA: (value: string) => void = () => {};
    const oneShape = JSON.stringify({ shapes: [{ name: 'One', verts: [0, 0, 0], tris: [0, 1, 2], normals: [], uvs: [], block: 1 }] });
    const twoShapes = JSON.stringify({ shapes: [
      { name: 'One', verts: [0, 0, 0], tris: [0, 1, 2], normals: [], uvs: [], block: 1 },
      { name: 'Two', verts: [0, 0, 0], tris: [0, 1, 2], normals: [], uvs: [], block: 2 },
    ] });
    geo.mockImplementationOnce(() => new Promise<string>(resolve => { finishA = resolve; }))
      .mockResolvedValueOnce(twoShapes);
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & View' }));
    await waitFor(() => expect(geo).toHaveBeenCalledWith(A));

    drop('b.nif');
    await screen.findByText(/^2 shape\(s\)/);
    await act(async () => { finishA(oneShape); });
    expect(screen.getByText(/^2 shape\(s\)/)).toBeTruthy();
    expect(screen.queryByText(/^1 shape\(s\)/)).toBeNull();
  });

  it('makes the open editor inert while a replacement tree load is pending', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    let finishB: (value: string) => void = () => {};
    tree.mockImplementationOnce(() => new Promise<string>(resolve => { finishB = resolve; }));
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: B } });
    fireEvent.click(document.querySelector('.nif-load-btn')!);
    await waitFor(() => expect(document.querySelector('.nif-edit-editorwrap')!.hasAttribute('inert')).toBe(true));

    await act(async () => { finishB(treeFor('Beta')); });
    await waitFor(() => expect(document.querySelector('.nif-edit-editorwrap')!.hasAttribute('inert')).toBe(false));
    expect(screen.getByDisplayValue('Beta')).toBeTruthy();
  });
});

describe('NIF dropped copy is saved only as a new file (audit 141)', () => {
  it('refuses plain Save for a dropped NIF and saves through Save As to the chosen path', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    drop('a.nif');
    await screen.findByDisplayValue('Alpha');
    editField('Alpha', 'Alpha edited');

    expect(screen.getByText(/Temporary copy -- use Save As/)).toBeTruthy();
    expect((document.querySelector('.nif-save-btn') as HTMLButtonElement).disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: 'Save As…' }));
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(1));
    expect(applyEdits.mock.calls[0][0]).toBe('C:\\staged\\a.nif');
    expect(applyEdits.mock.calls[0][2]).toBe('C:\\mods\\kept.nif');
  });

  // Detects: a NIF unpacked from an archive through the Data list must not be saved over its cache copy, which would silently drop the edit.
  it('opens an archived NIF picked from the Data list as a read-only copy that saves through Save As', async () => {
    const unpacked = 'C:\\cache\\data-assets\\0f\\a.nif';
    const row = { path: 'meshes/armor/a.nif', provider: 'ModHigh', archive: 'ModHigh - Main.ba2', size: 7 };
    const dataFiles = {
      Query: vi.fn(async () => JSON.stringify({ total: 1, matched: 1, directFiles: 0, folders: [], providers: [], items: [row] })),
      Materialize: vi.fn(async () => JSON.stringify({ path: row.path, diskPath: unpacked, archived: true, provider: row.provider, archive: row.archive })),
    };
    (globalThis as unknown as { chrome: { webview: { hostObjects: Record<string, unknown> } } }).chrome.webview.hostObjects.dataFiles = dataFiles;
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);

    const listed = await screen.findByTitle(/meshes\/armor\/a\.nif/);
    await act(async () => { fireEvent.click(listed); });
    await screen.findByDisplayValue('Alpha');
    expect(dataFiles.Materialize).toHaveBeenCalledWith('meshes/armor/a.nif');
    expect(tree).toHaveBeenCalledWith(unpacked);
    expect(screen.getByText('Unpacked copy from ModHigh · ModHigh - Main.ba2: use Save As to keep edits.')).toBeTruthy();

    editField('Alpha', 'Alpha edited');
    expect(screen.getByText(/Temporary copy -- use Save As/)).toBeTruthy();
    expect((document.querySelector('.nif-save-btn') as HTMLButtonElement).disabled).toBe(true);
  });
});

describe('NIF tree save sends the loaded source fingerprint (audit 145)', () => {
  it('sends the fingerprint of the tree the editor loaded with the save', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');
    save();
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(1));
    expect(applyEdits.mock.calls[0][3]).toBe('Alpha-sha');
  });

  it('reloads the saved tree without asking to discard the edits that were just written (detects a discard prompt after an Edit-mode save)', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    editField('Alpha', 'Alpha edited');
    save();
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(tree).toHaveBeenCalledTimes(2));
    expect(dialogs.confirm).not.toHaveBeenCalled();
  });

  it('sends the fingerprint read after a connect point save, not the one from before it', async () => {
    connectJson = JSON.stringify(CONNECT_BLOCKS);
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    await loadNif(A);
    fireEvent.change(await screen.findByDisplayValue('P-Muzzle'), { target: { value: 'P-Renamed' } });
    tree.mockImplementation(async p => JSON.stringify({ ...JSON.parse(treeFor(labelOf(p))), source: 'Alpha-after-connect' }));
    fireEvent.click(document.querySelector('.nif-cp-actions .papyrus-run')!);
    await waitFor(() => expect(applyConnectPoints).toHaveBeenCalledTimes(1));
    await waitFor(() => expect(tree).toHaveBeenCalledTimes(2));
    expect(dialogs.confirm).not.toHaveBeenCalled();
    editField('Alpha', 'Alpha edited');
    save();
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(1));
    expect(applyEdits.mock.calls[0][3]).toBe('Alpha-after-connect');
  });
});

describe('NIF UV seam split sends the geometry fingerprint (audit 145)', () => {
  it('sends the digest of the geometry read with a split, and the digest of the reload after it with the next split', async () => {
    const canvas = vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(null);
    geo.mockResolvedValueOnce(JSON.stringify({ ...JSON.parse(QUAD_GEO), source: 'quad-sha' }))
      .mockResolvedValue(JSON.stringify({ ...JSON.parse(QUAD_GEO), source: 'quad-after-split' }));
    vertexColorGet.mockResolvedValue(PAINT_INFO);
    localStorage.setItem('nif.mode', 'uv');
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & UV' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(false));

    fireEvent.keyDown(document.querySelector('.nif-uv-canvas')!, { key: 'a' });
    fireEvent.click(screen.getByRole('button', { name: 'Mark seam' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Split seams' }) as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByRole('button', { name: 'Split seams' }));
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(1));
    expect(applyEdits.mock.calls[0][3]).toBe('quad-sha');
    await waitFor(() => expect(geo).toHaveBeenCalledTimes(2));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(false));

    fireEvent.keyDown(document.querySelector('.nif-uv-canvas')!, { key: 'a' });
    fireEvent.click(screen.getByRole('button', { name: 'Mark seam' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Split seams' }) as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByRole('button', { name: 'Split seams' }));
    await waitFor(() => expect(applyEdits).toHaveBeenCalledTimes(2));
    expect(applyEdits.mock.calls[1][3]).toBe('quad-after-split');
    canvas.mockRestore();
  });
});

describe('NIF viewport pick on a shape without UVs', () => {
  it('clears the paint selection when the picked shape has no UV layout (detects a same-numbered vertex on the UV shape being selected)', async () => {
    const canvas = vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(null);
    geo.mockResolvedValue(MIXED_GEO);
    vertexColorGet.mockResolvedValue(PAINT_INFO);
    localStorage.setItem('nif.mode', 'uv');
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & UV' }));
    await waitFor(() => expect(viewport.render.mock.calls.at(-1)?.[0].highlight).toEqual({ block: 7, verts: [] }));
    act(() => { viewport.render.mock.calls.at(-1)![0].onPickVertex!(9, 0); });
    expect(viewport.render.mock.calls.at(-1)![0].highlight).toBeNull();
    canvas.mockRestore();
  });
});

describe('NIF vertex paint refresh after a saved write (audit 180)', () => {
  it('reports the save, not a failed paint, and reloads the geometry when the shape list refresh is rejected', async () => {
    const canvas = vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(null);
    geo.mockResolvedValue(PAINT_GEO);
    vertexColorGet.mockResolvedValue(PAINT_INFO);
    vertexColorSet.mockResolvedValueOnce('vertex color OK (in-process)');
    localStorage.setItem('nif.mode', 'uv');
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(pathInput(/drag a \.nif here/), { target: { value: A } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & UV' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Fill all' }) as HTMLButtonElement).disabled).toBe(false));

    vertexColorGet.mockRejectedValueOnce(new Error('bridge gone'));
    fireEvent.click(screen.getByRole('button', { name: 'Fill all' }));
    expect(await screen.findByText('Saved, but the view could not be refreshed')).toBeTruthy();
    expect(screen.queryByText(/Paint failed/)).toBeNull();
    await waitFor(() => expect(geo).toHaveBeenCalledTimes(2));
    canvas.mockRestore();
  });
});

describe('NifPanel material switch during pending SetFields', () => {
  it('logs the superseded save under the old material and detects a stale reply that reloads the old file or clears the new edits', async () => {
    let finishSave: (value: string) => void = () => {};
    setFields.mockImplementationOnce(() => new Promise<string>(resolve => { finishSave = resolve; }));
    localStorage.setItem('nif.mode', 'materials');
    render(<NifPanel onClose={() => {}} />);

    await loadMaterial(MA);
    editField('Alpha', 'Alpha edited');
    save();
    expect(setFields).toHaveBeenCalledWith(MA, JSON.stringify({ Texture: 'Alpha edited' }), '', true);
    expect(screen.getByText('Saving…')).toBeTruthy();

    await loadMaterial(MB);
    expect(inspect).toHaveBeenCalledTimes(2);
    expect(inspect.mock.calls[1][0]).toBe(MB);
    expect(screen.queryByText('Saving…')).toBeNull();

    editField('Beta', 'Beta edited');
    expect(screen.getByText('1 unsaved change')).toBeTruthy();

    await act(async () => { finishSave('Set 1 field(s)'); });

    expect(inspect).toHaveBeenCalledTimes(2);
    expect(screen.getByDisplayValue('Beta edited')).toBeTruthy();
    expect(screen.getByText('1 unsaved change')).toBeTruthy();

    save();
    await waitFor(() => expect(setFields).toHaveBeenCalledTimes(2));
    expect(setFields.mock.calls[1][0]).toBe(MB);
    expect(setFields.mock.calls[1][1]).toBe(JSON.stringify({ Texture: 'Beta edited' }));
    await waitFor(() => expect(inspect).toHaveBeenCalledTimes(3));

    fireEvent.click(screen.getByRole('button', { name: 'Inspect' }));
    expect(await screen.findByText(/✓ saved a\.bgsm \(Set 1 field\(s\)\)/)).toBeTruthy();
  });
});

it('discards field drafts after a confirmed reload of the same NIF', async () => {
  localStorage.setItem('nif.mode', 'edit');
  render(<NifPanel onClose={() => {}} />);
  await loadNif(A);
  editField('Alpha', 'Draft');
  fireEvent.click(document.querySelector('.nif-load-btn')!);
  await waitFor(() => expect(tree).toHaveBeenCalledTimes(2));
  expect(await screen.findByDisplayValue('Alpha')).toBeTruthy();
  expect(screen.queryByDisplayValue('Draft')).toBeNull();
});

it('does not reopen an old NIF when its pending save completes', async () => {
  let finish: (value: string) => void = () => {};
  applyEdits.mockImplementationOnce(() => new Promise(resolve => { finish = resolve; }));
  localStorage.setItem('nif.mode', 'edit');
  render(<NifPanel onClose={() => {}} />);
  await loadNif(A);
  editField('Alpha', 'Changed');
  save();
  await loadNif(B);
  await act(async () => { finish('set OK'); });
  expect(screen.getByDisplayValue('Beta')).toBeTruthy();
  expect(tree.mock.calls.map(call => call[0])).toEqual([A, B]);
});

describe('weight paint panel', () => {
  const NIF = 'C:\\mods\\body.nif';
  const FIRST = 'C:\\temp\\paint-1.nif';
  const SECOND = 'C:\\temp\\paint-2.nif';
  const handlers = () => (paintStage.handlers as RefObject<PaintHandlers>).current;

  const geo = JSON.stringify({
    fo4: true,
    source: 'sha-before',
    shapes: [{
      name: 'body', block: 7, skinned: true, verts: [0, 0, 0, 30, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [],
      skin: { bones: [{ name: 'Spine' }], boneIndices: new Array(12).fill(0), weights: new Array(12).fill(0) },
    }],
  });

  function host() {
    let scratch = 0;
    const SkinToolOp = vi.fn<(input: string, out: string, ...rest: unknown[]) => Promise<string>>(async (_input, out) =>
      JSON.stringify({ ok: true, block: 7, saved: out, in_reach: 1, changed: 1 }));
    const GeoSkinned = vi.fn<(path: string) => Promise<unknown>>(async () => geo);
    const Segments = vi.fn(async () => JSON.stringify({ segments: [] }));
    const StageDroppedFile = vi.fn(async (name: string) => 'C:\\staged\\' + name);
    const CreateMeshScratch = vi.fn(async () => `C:\\temp\\paint-${++scratch}.nif`);
    const DiscardMeshScratch = vi.fn<(path: string) => Promise<string>>(async () => '');
    const bridge = { SkinToolOp, GeoSkinned, Segments, CreateMeshScratch, DiscardMeshScratch, StageDroppedFile };
    return { ...bridge, nif: bridge as unknown as NifHost };
  }

  type Mocks = ReturnType<typeof host>;

  const files = (mocks: Mocks) => mocks.SkinToolOp.mock.calls.map(call => [call[0], call[1]]);
  const settled = () => waitFor(() => expect(screen.getByText('Load for painting')).toBeTruthy());

  async function loadForPainting() {
    fireEvent.click(screen.getByText('Load for painting'));
    await waitFor(() => {
      expect(screen.getByText('Load for painting')).toBeTruthy();
      expect(screen.getByLabelText('Bone')).toBeTruthy();
    });
  }

  async function loaded() {
    const mocks = host();
    const onDirtyChange = vi.fn();
    render(<WeightPaint nif={mocks.nif} nifPath={NIF} appendLog={() => {}} onDirtyChange={onDirtyChange}
      isTemporaryCopy={() => false} />);
    await loadForPainting();
    return { ...mocks, onDirtyChange };
  }

  function panel() {
    const mocks = host();
    localStorage.setItem('nif.mode', 'weights');
    vi.stubGlobal('chrome', {
      webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: { nif: mocks.nif } },
    });
    render(<NifPanel onClose={() => {}} />);
    return mocks;
  }

  const pathInput = () => screen.getByPlaceholderText(/drag a \.nif here/) as HTMLInputElement;
  const saveButton = () => screen.getByText('Save', { selector: 'button' }) as HTMLButtonElement;

  const drag = async (shift = false) => {
    act(() => { handlers().start([0, 0, 0], shift); });
    act(() => { handlers().move([5, 0, 0]); });
    await act(async () => { handlers().end(); });
    await settled();
  };

  const press = async (label: string) => {
    await act(async () => { fireEvent.click(screen.getByText(label, { selector: 'button' })); });
    await settled();
  };

  beforeEach(() => {
    localStorage.clear();
    dialogs.confirm.mockReset();
    dialogs.confirm.mockResolvedValue(true);
  });

  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
  });

  it('keeps strokes pending and shows their result without writing the file', async () => {
    const mocks = await loaded();
    await drag();
    expect(mocks.SkinToolOp.mock.calls[0].slice(2)).toEqual(['skin_paint', expect.any(String), true, 'sha-before', NIF]);
    expect(JSON.parse(mocks.SkinToolOp.mock.calls[0][3] as string))
      .toMatchObject({ block: 7, mode: 'add', bone: 0, centers: [[0, 0, 0], [5, 0, 0]] });
    expect(mocks.GeoSkinned).toHaveBeenLastCalledWith(FIRST);
    await drag();
    expect(files(mocks)).toEqual([[NIF, FIRST], [FIRST, FIRST]]);
    expect(screen.getByText('2 unsaved strokes')).toBeTruthy();
    expect(mocks.onDirtyChange).toHaveBeenLastCalledWith(true);
  });

  it('steps back one stroke per undo without writing the file', async () => {
    const mocks = await loaded();
    await drag();
    await drag();
    mocks.SkinToolOp.mockClear();
    await press('Undo stroke');
    expect(files(mocks)).toEqual([[NIF, SECOND]]);
    expect(mocks.GeoSkinned).toHaveBeenLastCalledWith(SECOND);
    expect(screen.getByText('1 unsaved stroke')).toBeTruthy();
    await press('Undo stroke');
    expect(files(mocks)).toEqual([[NIF, SECOND]]);
    expect(mocks.GeoSkinned).toHaveBeenLastCalledWith(NIF);
    expect(screen.getByText('No unsaved strokes')).toBeTruthy();
  });

  it('writes the file only on Save', async () => {
    const mocks = await loaded();
    await drag();
    await drag();
    mocks.SkinToolOp.mockClear();
    await press('Save');
    expect(files(mocks)).toEqual([[NIF, SECOND], [SECOND, NIF]]);
    expect(mocks.SkinToolOp.mock.calls[1].slice(5)).toEqual(['sha-before', NIF]);
    expect(screen.getByText('No unsaved strokes')).toBeTruthy();
    expect(mocks.DiscardMeshScratch).toHaveBeenCalledWith(FIRST);
  });

  it('keeps the strokes when Save is refused', async () => {
    const mocks = await loaded();
    await drag();
    mocks.SkinToolOp.mockResolvedValueOnce(JSON.stringify({ error: 'Not saved: the file changed on disk' }));
    await press('Save');
    expect(screen.getByRole('alert').textContent).toContain('changed on disk');
    expect(screen.getByText('1 unsaved stroke')).toBeTruthy();
    expect(mocks.DiscardMeshScratch).not.toHaveBeenCalled();
  });

  it('restores the file view on Discard without writing it', async () => {
    const mocks = await loaded();
    await drag();
    mocks.SkinToolOp.mockClear();
    await press('Discard');
    expect(mocks.SkinToolOp).not.toHaveBeenCalled();
    expect(mocks.GeoSkinned).toHaveBeenLastCalledWith(NIF);
    expect(mocks.DiscardMeshScratch).toHaveBeenCalledWith(FIRST);
    expect(mocks.onDirtyChange).toHaveBeenLastCalledWith(false);
  });

  it('asks before loading over unsaved strokes and keeps them when cancelled', async () => {
    const mocks = await loaded();
    await drag();
    dialogs.confirm.mockResolvedValue(false);
    const reads = mocks.GeoSkinned.mock.calls.length;
    await press('Load for painting');
    await waitFor(() => expect(dialogs.confirm).toHaveBeenCalledTimes(1));
    expect(mocks.GeoSkinned).toHaveBeenCalledTimes(reads);
    expect(screen.getByText('1 unsaved stroke')).toBeTruthy();
  });

  it('asks before a mode switch drops unsaved strokes', async () => {
    panel();
    fireEvent.change(pathInput(), { target: { value: NIF } });
    await loadForPainting();
    await drag();
    dialogs.confirm.mockResolvedValue(false);
    await act(async () => { fireEvent.click(screen.getByRole('button', { name: 'View' })); });
    expect(dialogs.confirm).toHaveBeenCalledTimes(1);
    expect(screen.getByText('1 unsaved stroke')).toBeTruthy();
  });

  it('refuses to save strokes painted on the temporary copy of a dropped file', async () => {
    const mocks = panel();
    const zone = document.querySelector('.papyrus-drop')!;
    await act(async () => { fireEvent.drop(zone, { dataTransfer: { files: [new File(['payload'], 'body.nif')] } }); });
    await waitFor(() => expect(pathInput().value).toBe('C:\\staged\\body.nif'));
    await loadForPainting();
    await drag();
    expect(screen.getByText(/Temporary copy -- Browse/)).toBeTruthy();
    expect(saveButton().disabled).toBe(true);
    mocks.SkinToolOp.mockClear();
    await press('Save');
    expect(mocks.SkinToolOp).not.toHaveBeenCalled();
    expect(screen.getByText('1 unsaved stroke')).toBeTruthy();
  });

  it('allows saving a file opened by its own path', async () => {
    panel();
    fireEvent.change(pathInput(), { target: { value: NIF } });
    await loadForPainting();
    await drag();
    expect(screen.queryByText(/Temporary copy/)).toBeNull();
    expect(saveButton().disabled).toBe(false);
  });

  it('registers unsaved strokes for tab close and quit until they are discarded', async () => {
    await loaded();
    expect(unsavedLabels('nif')).toEqual([]);
    await drag();
    expect(unsavedLabels('nif')).toEqual(['paint strokes']);
    await press('Discard');
    expect(unsavedLabels('nif')).toEqual([]);
  });

  it('does not count a stroke that changed nothing', async () => {
    const mocks = await loaded();
    mocks.SkinToolOp.mockResolvedValueOnce(JSON.stringify({ ok: true, block: 7, saved: '', in_reach: 1, changed: 0 }));
    await drag();
    expect(screen.getByText('No unsaved strokes')).toBeTruthy();
  });

  it('runs no op while masking and sends the mask with the next stroke', async () => {
    const mocks = await loaded();
    fireEvent.click(screen.getByText('Mask', { selector: 'button' }));
    await drag();
    expect(mocks.SkinToolOp).not.toHaveBeenCalled();
    fireEvent.click(screen.getByText('Smooth', { selector: 'button' }));
    await drag();
    expect(JSON.parse(mocks.SkinToolOp.mock.calls[0][3] as string)).toMatchObject({ mode: 'smooth', masked: [0] });
  });

  it('refuses a segment stroke on a shape without segments', async () => {
    const mocks = await loaded();
    fireEvent.click(screen.getByText('Segment', { selector: 'button' }));
    await drag();
    expect(screen.getByRole('alert').textContent).toContain('no dismemberment segments');
    expect(mocks.SkinToolOp).not.toHaveBeenCalled();
  });
});

describe('weight paint model', () => {
  const shape: NifShapeGeo = {
    name: 'body', block: 1, verts: [0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0], tris: [0, 1, 2, 2, 1, 3], normals: [], uvs: [],
    skin: { bones: [], boneIndices: [0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0], weights: [1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0] },
  };

  const table: SegmentTable = {
    block: 1, name: 'body', primitives: 2, totalSegments: 2, segmentStarts: [], userData: [], ssfFile: '',
    segments: [
      { startIndex: 0, primitives: 1, parentArrayIndex: 0, subSegments: [] },
      { startIndex: 3, primitives: 1, parentArrayIndex: 1, subSegments: [] },
    ],
  };

  const origin: PaintPoint[] = [[0, 0, 0]];

  describe('paint requests', () => {
    it('sends a bone only for the tools that paint one', () => {
      const settings = { ...DEFAULT_SETTINGS, bone: 3, locked: [1] };
      expect(strokeRequest(settings, 'blur', 1, origin, null, [2]).args).toEqual({
        block: 1, mode: 'blur', falloff: 'smoothstep', radius: 1, strength: 0.25, locked: [1], masked: [2], centers: origin,
      });
      expect(strokeRequest(settings, 'flood', 1, origin, null, []).args).toMatchObject({ bone: 3, target: 1 });
    });

    it('requires two different points for a gradient and sends both weights', () => {
      expect(() => strokeRequest(DEFAULT_SETTINGS, 'gradient', 1, origin, [0, 0, 0], [])).toThrow('two different points');
      expect(strokeRequest(DEFAULT_SETTINGS, 'gradient', 1, origin, [1, 0, 0], []).args)
        .toMatchObject({ end: [1, 0, 0], start: 0, target: 1 });
    });

    it('routes a segment stroke to the segment op with its sub-segment', () => {
      expect(strokeRequest({ ...DEFAULT_SETTINGS, segment: 2, subSegment: 1 }, 'segment', 4, origin, null, [0])).toEqual({
        op: 'segment_paint', args: { block: 4, radius: 1, segment: 2, sub_segment: 1, centers: origin },
      });
    });

    it('turns a shift drag into smoothing for weight brushes only', () => {
      expect(shiftTool('add', true)).toBe('smooth');
      expect(shiftTool('mask', true)).toBe('mask');
      expect(shiftTool('segment', true)).toBe('segment');
    });

    it('keeps stroke points a quarter radius apart', () => {
      const points: PaintPoint[] = [[0, 0, 0]];
      expect(extendStroke(points, [0.1, 0, 0], 1)).toBe(false);
      expect(extendStroke(points, [0.3, 0, 0], 1)).toBe(true);
      expect(points).toHaveLength(2);
    });
  });

  describe('paint colours', () => {
    it('colours corners by the selected bone weight and by triangle segment', () => {
      const weights = cornerColours(shape, { display: 'weights', bone: 1, table: null, masked: new Set() });
      expect(Array.from(weights.slice(0, 6))).toEqual([0, 0, 1, 1, 0, 0]);
      const segments = cornerColours(shape, { display: 'segments', bone: 0, table, masked: new Set() });
      const second = segmentColour(1, -1);
      Array.from(segments.slice(9, 12)).forEach((value, i) => expect(value).toBeCloseTo(second[i]));
      expect(segments[0]).not.toBeCloseTo(segments[9]);
    });
  });
});
