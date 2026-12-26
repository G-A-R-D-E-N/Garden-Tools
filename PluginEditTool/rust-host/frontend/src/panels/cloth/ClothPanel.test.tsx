import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import ClothPanel from './ClothPanel';
import { DialogProvider } from '../../core/dialogs';
import { fitCamera, project } from './clothCamera';
import { linksWithin, type ClothView, type Point } from './clothClient';

const NIF = 'C:\\mods\\cape.nif';

const particle = (p: Point, fixed: boolean) => ({ p, mass: 2, radius: 1, friction: 0, fixed, maxDistance: null });

const view: ClothView = {
  blocks: 1,
  source: 'sha-1',
  collidables: [],
  cloths: [{
    name: 'cape',
    template: { gravity: [0, 0, -9], damping: 0.5, collisionTolerance: 0, stiffness: { hclStandardLinkConstraintSet: 0.9 } },
    totalMass: 4,
    canPin: true,
    particles: [particle([0, 0, 0], true), particle([10, 0, 0], false), particle([0, 0, 10], false)],
    sets: [{ index: 0, class: 'hclStandardLinkConstraintSet', name: 'standard', count: 2, links: [[0, 1, 10, 0.9], [1, 2, 14, 0.9]] }],
    collidables: [],
    triangles: [0, 1, 2],
  }],
};

const mount = (overrides: Record<string, unknown> = {}) => {
  const host = {
    ClothView: vi.fn(async () => JSON.stringify(view)),
    ClothApply: vi.fn(async () => JSON.stringify({ saved: NIF })),
    ClothSimulate: vi.fn(async () => JSON.stringify({ fps: 60, frames: [[0, 0, 0]] })),
    BrowseForFile: vi.fn(async () => NIF),
    BrowseForSave: vi.fn(async () => ''),
    ...overrides,
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { nif: host } } });
  render(<ClothPanel onClose={() => {}} />, { wrapper: DialogProvider });
  return host;
};

const open = async () => {
  fireEvent.change(screen.getByLabelText('NIF path'), { target: { value: NIF } });
  fireEvent.click(screen.getByRole('button', { name: 'Open' }));
  await screen.findByRole('region', { name: 'Particles' });
};

const button = (name: string) => screen.getByRole('button', { name }) as HTMLButtonElement;

const sentOps = (mock: { mock: { calls: unknown[][] } }, argument: number) =>
  JSON.parse(String(mock.mock.calls.at(-1)?.[argument])).ops;

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
  localStorage.clear();
});

describe('ClothPanel', () => {
  it('turns a pin brush stroke into a pin of the particles under it', async () => {
    const host = mount();
    await open();
    fireEvent.click(button('Paint pins'));
    const camera = fitCamera(view.cloths[0].particles.map(p => p.p), 720, 640, 0, 0);
    const [x, y] = project([10, 0, 0], camera);
    const canvas = screen.getByLabelText('Cloth particles');
    fireEvent.mouseDown(canvas, { clientX: x, clientY: y });
    fireEvent.mouseUp(canvas);
    await waitFor(() => expect(host.ClothView).toHaveBeenCalledTimes(2));
    expect(sentOps(host.ClothView, 2)).toEqual([{ op: 'pin', cloth: 0, indices: [1], pinned: true }]);
  });

  it('keeps a refused change out of the pending list and shows why', async () => {
    const ClothView = vi.fn(async (_path: string, _block: number, ops: string) =>
      ops.includes('particles') ? JSON.stringify({ error: 'mass must be greater than zero' }) : JSON.stringify(view));
    mount({ ClothView });
    await open();
    fireEvent.click(button('All'));
    fireEvent.click(button('Set mass'));
    expect((await screen.findByRole('alert')).textContent).toBe('mass must be greater than zero');
    expect(screen.getByText('0 pending change(s)')).toBeTruthy();
    expect(button('Save').disabled).toBe(true);
  });

  it('generates cloth from the chosen mesh shape without binding that shape to itself', async () => {
    const tree = JSON.stringify({ blocks: [
      { id: 0, name: 'root', group: 'Nodes' }, { id: 3, name: 'cape mesh', group: 'Shapes' },
      { id: 7, name: 'cape sim', group: 'Shapes' },
    ] });
    let generated = false;
    const picks = ['donor.nif', NIF];
    const ClothGenerate = vi.fn<(...args: unknown[]) => Promise<string>>(async () => { generated = true; return JSON.stringify({ saved: NIF }); });
    mount({
      ClothView: vi.fn(async () => JSON.stringify(generated ? view : { ...view, blocks: 0, cloths: [] })),
      ClothGenerate,
      Tree: vi.fn(async () => tree),
      BrowseForFile: vi.fn(async () => picks.shift() ?? ''),
    });
    fireEvent.change(screen.getByLabelText('NIF path'), { target: { value: NIF } });
    fireEvent.click(screen.getByRole('button', { name: 'Open' }));
    const form = await screen.findByRole('region', { name: 'Generate cloth' });
    await within(form).findByLabelText('cape sim');
    fireEvent.click(button('Cloth settings NIF'));
    await within(form).findByText('donor.nif');
    fireEvent.click(button('Simulation mesh NIF'));
    fireEvent.change(await screen.findByLabelText('Simulation shape'), { target: { value: '7' } });
    expect(button('Generate cloth').disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Pinned fraction from the top (0 to 1)'), { target: { value: '0.2' } });
    fireEvent.click(button('Generate cloth'));
    await screen.findByRole('region', { name: 'Particles' });
    expect(ClothGenerate).toHaveBeenCalledWith(NIF, 'donor.nif', NIF, expect.any(String), '', false, 'sha-1');
    expect(JSON.parse(String(ClothGenerate.mock.calls[0][3])))
      .toEqual({ pinFraction: 0.2, meshBlock: 7, renderBlocks: [3] });
  });

  it('splits the triangle whose three corners are selected and drops the now stale selection', async () => {
    const host = mount();
    await open();
    expect(button('Add particle in triangle').disabled).toBe(true);
    fireEvent.click(button('All'));
    expect(button('Delete particles').disabled).toBe(true);
    fireEvent.click(button('Add particle in triangle'));
    await screen.findByText('1 pending change(s)');
    expect(sentOps(host.ClothView, 2)).toEqual([{ op: 'addParticle', cloth: 0, triangle: 0 }]);
    expect(screen.getByText('0 of 3 selected')).toBeTruthy();
  });

  it('saves the pending changes against the source it read', async () => {
    const host = mount();
    await open();
    fireEvent.click(button('All'));
    fireEvent.click(button('Set radius'));
    await screen.findByText('1 pending change(s)');
    fireEvent.click(button('Save'));
    await screen.findByRole('status');
    expect(host.ClothApply).toHaveBeenCalledWith(NIF, '', 0, expect.any(String), false, 'sha-1');
    expect(sentOps(host.ClothApply, 3)).toEqual([{ op: 'particles', cloth: 0, indices: [0, 1, 2], radius: 1 }]);
    expect(screen.getByText('0 pending change(s)')).toBeTruthy();
  });

  it('limits a stiffness change to the links inside the selection', async () => {
    const host = mount();
    await open();
    fireEvent.click(button('Pinned'));
    const set = screen.getByRole('group', { name: 'standard' });
    expect((within(set).getByRole('button', { name: 'Set stiffness' }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.click(button('All'));
    fireEvent.click(within(set).getByRole('button', { name: 'Set stiffness' }));
    await waitFor(() => expect(host.ClothView).toHaveBeenCalledTimes(2));
    expect(sentOps(host.ClothView, 2)).toEqual([
      { op: 'linkStiffness', cloth: 0, set: 0, stiffness: 0.9, indices: [0, 1] },
    ]);
  });

  it('copies cloth from the chosen NIF onto one without any', async () => {
    const empty = JSON.stringify({ blocks: 0, source: 'sha-0', cloths: [], collidables: [] });
    const ClothView = vi.fn().mockResolvedValueOnce(empty).mockResolvedValue(JSON.stringify(view));
    const ClothAttach = vi.fn(async () => JSON.stringify({ saved: NIF }));
    mount({ ClothView, ClothAttach, BrowseForFile: vi.fn(async () => 'C:\\mods\\donor.nif') });
    fireEvent.change(screen.getByLabelText('NIF path'), { target: { value: NIF } });
    fireEvent.click(button('Open'));
    fireEvent.click(await screen.findByRole('button', { name: 'Add cloth from a NIF' }));
    await screen.findByRole('region', { name: 'Particles' });
    expect(ClothAttach).toHaveBeenCalledWith(NIF, 'C:\\mods\\donor.nif', '', false, 'sha-0');
  });

  it('says so when the NIF has no cloth', async () => {
    mount({ ClothView: vi.fn(async () => JSON.stringify({ blocks: 0, source: 's', cloths: [], collidables: [] })) });
    fireEvent.change(screen.getByLabelText('NIF path'), { target: { value: NIF } });
    fireEvent.click(button('Open'));
    expect(await screen.findByText(/no cloth data/)).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Save' })).toBeNull();
  });
});

describe('linksWithin', () => {
  it('needs all four particles of a bend constraint', () => {
    const bend = { index: 1, class: 'hclBendStiffnessConstraintSet', name: 'bend', count: 1, links: [[0, 1, 2, 3, -0.5]] };
    expect(linksWithin(bend, new Set([0, 1]))).toEqual([]);
    expect(linksWithin(bend, new Set([0, 1, 2, 3]))).toEqual([0]);
  });
});
