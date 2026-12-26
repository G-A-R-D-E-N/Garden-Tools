import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import WeaponFitPanel from './WeaponFitPanel';
import { buildRequest, defaultOutput, DEFAULT_OPTIONS, parseReport, summariseClipping, type ClipFrame } from './weaponModel';

vi.mock('./WeaponViewport', () => ({ default: () => null }));

const GEO = JSON.stringify({ shapes: [{ name: 'Body', block: 1, verts: [0, 0, 0], tris: [], normals: [], uvs: [] }] });

const CLIPS = JSON.stringify({
  keywords: ['AnimsRifle'],
  sets: [{
    race: 'HumanRace', graph: 'first person', actor_keywords: [], target_keywords: ['AnimsRifle'],
    clips: [
      { name: 'idle', path: 'meshes/idle.hkx', base: '' },
      { name: 'reload', path: 'meshes/reload.hkx', base: 'meshes/idle.hkx' },
    ],
  }],
  aim: 'meshes/idle.hkx',
  ready: 'meshes/reload.hkx',
  notes: [],
});

function install(report: (request: { mode: string }, args: string[]) => object) {
  const host = {
    Geo: vi.fn(async () => GEO),
    WeaponReport: vi.fn(async (...args: string[]) => JSON.stringify(report(JSON.parse(args[5]), args))),
    WeaponClips: vi.fn(async () => CLIPS),
    WeaponSheet: vi.fn(async (...args: unknown[]) => JSON.stringify({ png: 'iVBORw==', saved: args[3] || null, warnings: [] })),
    WeaponSave: vi.fn(async () => 'RESULT: weapon OK (in-process)\nSaved: C:\\mod\\scope_aligned.nif'),
    BrowseForFile: vi.fn(async () => ''),
    BrowseForSave: vi.fn(async () => ''),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { nif: host } } } });
  return host;
}

const requests = (host: ReturnType<typeof install>) =>
  host.WeaponReport.mock.calls.map(call => JSON.parse(call[5]) as Record<string, unknown>);

function type(label: string, value: string) {
  fireEvent.change(screen.getByRole('textbox', { name: label }), { target: { value } });
}

afterEach(() => {
  cleanup();
  delete (window as { chrome?: unknown }).chrome;
});

describe('weapon fit panel', () => {
  it('previews the loaded meshes and exports the scope to a new file guarded by the source hash', async () => {
    const host = install(request => ({ mode: request.mode, warnings: [], source: 'abc123' }));
    render(<WeaponFitPanel onClose={() => {}} />);
    type('Weapon NIF', 'C:\\mod\\rifle.nif');
    type('Scope or sight NIF', 'C:\\mod\\scope.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));

    const exportButton = await screen.findByRole('button', { name: 'Export NIF' });
    await waitFor(() => expect((exportButton as HTMLButtonElement).disabled).toBe(false));
    fireEvent.change(screen.getByRole('spinbutton', { name: 'X' }), { target: { value: '2.5' } });
    await waitFor(() => expect(requests(host).at(-1)).toMatchObject({ mode: 'scope', offset: { translation: [2.5, 0, 0] } }));
    fireEvent.click(exportButton);

    await screen.findByTestId('weapon-log');
    const call = host.WeaponSave.mock.calls[0] as unknown[];
    expect(call.slice(0, 5)).toEqual(['C:\\mod\\rifle.nif', 'C:\\mod\\scope.nif', '', '', '']);
    expect(JSON.parse(call[5] as string)).toMatchObject({ mode: 'scope', offset: { translation: [2.5, 0, 0], scale: 1 } });
    expect(call.slice(6)).toEqual(['C:\\mod\\scope_aligned.nif', 'abc123', false, '', '']);
  });

  it('drops the loaded scene when a mesh path changes', async () => {
    install(request => ({ mode: request.mode, warnings: [], source: 'abc123' }));
    render(<WeaponFitPanel onClose={() => {}} />);
    type('Weapon NIF', 'rifle.nif');
    type('Scope or sight NIF', 'scope.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));
    await screen.findByRole('button', { name: 'Export NIF' });

    type('Scope or sight NIF', 'other.nif');

    expect(screen.queryByRole('button', { name: 'Export NIF' })).toBeNull();
  });

  it('applies a proposed alignment to the offset fields', async () => {
    const offset = { translation: [1, 2, 3], rotation: [0, 0, 90], scale: 1 };
    const host = install(request => (request.mode === 'propose'
      ? { mode: 'propose', warnings: [], offset, proposal: { translation: 'shared points', rotation: 'axis order', scale: 'kept', anchors: ['WeaponMagazine'] } }
      : { mode: request.mode, warnings: [], source: 'abc123' }));
    render(<WeaponFitPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Fit new weapon/ }));
    type('Vanilla reference weapon NIF', 'vanilla.nif');
    type('New weapon NIF', 'mine.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Propose alignment' }));

    expect((await screen.findByTestId('weapon-proposal')).textContent).toContain('WeaponMagazine');
    expect((screen.getByRole('spinbutton', { name: 'Z' }) as HTMLInputElement).value).toBe('3');
    await waitFor(() => expect(requests(host).at(-1)).toMatchObject({ mode: 'fit', offset }));
  });

  it('finds the weapon clips, checks every one and previews the worst without reloading the meshes', async () => {
    const overlap = {
      time: 0.5, body_vertices: 3, body_depth: 0.5, body_part: 'Grip', base_body_vertices: 0, base_body_depth: 0,
      part_vertices: 0, part_depth: 0, part_pair: '',
    };
    const host = install((request, args) => {
      if (request.mode !== 'clipping') return { mode: request.mode, warnings: [], source: 'abc123' };
      return args[3] === 'asset:meshes/idle.hkx'
        ? { mode: 'clipping', warnings: [], frames: [overlap], body_checked: true }
        : { error: 'the clip does not match the skeleton' };
    });
    render(<WeaponFitPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Fit new weapon/ }));
    type('Vanilla reference weapon NIF', 'vanilla.nif');
    type('New weapon NIF', 'mine.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));
    await screen.findByRole('button', { name: 'Export NIF' });
    type('Game Data folder', 'D:/Data');
    type('Plugin with the weapon record', 'Guns.esp');
    type('Vanilla weapon editor ID', 'HuntingRifle');
    fireEvent.click(screen.getByRole('button', { name: 'Find animations' }));

    fireEvent.click(await screen.findByRole('button', { name: 'Check clipping in 2 listed clips' }));
    await waitFor(() => expect(screen.getByTestId('weapon-batch').textContent)
      .toContain('2 clips checked: 1 with body overlap, 0 with parts overlap, 1 failed'));
    fireEvent.click(screen.getByRole('button', { name: /body overlap in 1 of 1 frames/ }));

    await waitFor(() => expect(requests(host).at(-1)).toMatchObject({ mode: 'fit', time: 0.5 }));
    const preview = host.WeaponReport.mock.calls.at(-1)!;
    expect(preview[3]).toBe('asset:meshes/idle.hkx');
    expect(JSON.parse(preview[7])).toMatchObject({ data_dir: 'D:/Data' });
    expect(host.WeaponClips.mock.calls[0]).toEqual([preview[7], 'Guns.esp', 'HuntingRifle']);
    expect(host.Geo).toHaveBeenCalledTimes(2);
    const checked = host.WeaponReport.mock.calls.filter(call => JSON.parse(call[5]).mode === 'clipping');
    expect(checked.map(call => [call[3], call[6]])).toEqual([
      ['asset:meshes/idle.hkx', ''],
      ['asset:meshes/reload.hkx', 'asset:meshes/idle.hkx'],
    ]);
  });

  it('picks the sighted idle and the base of each chosen clip until a base is chosen by hand', async () => {
    const host = install(request => ({ mode: request.mode, warnings: [], source: 'abc123' }));
    const sent = () => [host.WeaponReport.mock.calls.at(-1)?.[3], host.WeaponReport.mock.calls.at(-1)?.[6]];
    const choose = (name: string, value: string) =>
      fireEvent.change(screen.getByRole('combobox', { name }), { target: { value } });
    render(<WeaponFitPanel onClose={() => {}} />);
    type('Weapon NIF', 'rifle.nif');
    type('Scope or sight NIF', 'scope.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));
    await screen.findByRole('button', { name: 'Export NIF' });
    type('Plugin with the weapon record', 'Guns.esp');
    type('Vanilla weapon editor ID', 'HuntingRifle');
    fireEvent.click(screen.getByRole('button', { name: 'Find animations' }));

    await waitFor(() => expect(sent()).toEqual(['asset:meshes/idle.hkx', '']));
    choose('Animation clip', 'asset:meshes/reload.hkx');
    await waitFor(() => expect(sent()).toEqual(['asset:meshes/reload.hkx', 'asset:meshes/idle.hkx']));
    choose('Base pose clip', 'asset:meshes/reload.hkx');
    choose('Animation clip', 'asset:meshes/idle.hkx');
    await waitFor(() => expect(sent()).toEqual(['asset:meshes/idle.hkx', 'asset:meshes/reload.hkx']));
  });

  it('shows the contact sheet, saves it beside the new weapon and drops it when the offset changes', async () => {
    const host = install(request => ({ mode: request.mode, warnings: [], source: 'abc123' }));
    render(<WeaponFitPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Fit new weapon/ }));
    type('Vanilla reference weapon NIF', 'vanilla.nif');
    type('New weapon NIF', 'mine.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Contact sheet' }));

    const picture = await screen.findByRole('img', { name: 'Weapon contact sheet' });
    expect(picture.getAttribute('src')).toBe('data:image/png;base64,iVBORw==');
    fireEvent.click(screen.getByRole('button', { name: 'Save PNG' }));
    await waitFor(() => expect(screen.getByTestId('weapon-sheet-saved').textContent).toContain('mine_sheet.png'));
    const calls = host.WeaponSheet.mock.calls;
    expect(calls.map(call => [call[0], call[1], call[3], call[4]])).toEqual([
      ['vanilla.nif', 'mine.nif', '', false],
      ['vanilla.nif', 'mine.nif', 'mine_sheet.png', false],
    ]);
    expect(JSON.parse(calls[0][2] as string)).toMatchObject({ mode: 'fit' });

    fireEvent.change(screen.getByRole('spinbutton', { name: 'X' }), { target: { value: '1' } });
    expect(screen.queryByRole('img', { name: 'Weapon contact sheet' })).toBeNull();
  });

  it('shows the host error when the report is refused', async () => {
    install(() => ({ error: 'the weapon has no node named X' }));
    render(<WeaponFitPanel onClose={() => {}} />);
    type('Weapon NIF', 'rifle.nif');
    type('Scope or sight NIF', 'scope.nif');
    fireEvent.click(screen.getByRole('button', { name: 'Load preview' }));

    expect((await screen.findByRole('alert')).textContent).toContain('no node named X');
  });
});

describe('weapon model', () => {
  it('asks for a proposal without an offset and for a fit with its chosen parts', () => {
    const options = { ...DEFAULT_OPTIONS, parts: { 7: 'WeaponBolt' } };

    expect(JSON.parse(buildRequest('propose', options))).not.toHaveProperty('offset');
    expect(JSON.parse(buildRequest('fit', options)))
      .toMatchObject({ parts: [{ block: 7, node: 'WeaponBolt' }], copy_points: true });
    expect(JSON.parse(buildRequest('scope', options))).not.toHaveProperty('connect_point');
    expect(JSON.parse(buildRequest('scope', { ...options, connectPoint: '' }))).toHaveProperty('connect_point', '');
  });

  it('counts body overlap only where the new weapon goes beyond the reference', () => {
    const row = (time: number, body: number, base: number, depth: number): ClipFrame => ({
      time, body_vertices: body, body_depth: depth, body_part: 'Grip', base_body_vertices: base,
      base_body_depth: 0, part_vertices: 0, part_depth: 0, part_pair: '',
    });

    const summary = summariseClipping([row(0, 4, 4, 9), row(0.1, 6, 4, 1), row(0.2, 8, 4, 2)]);

    expect(summary.framesWithBody).toBe(2);
    expect(summary.worstBody?.time).toBe(0.2);
    expect(summary.worstParts).toBeNull();
  });

  it('names the export beside the source and never as the source', () => {
    expect(defaultOutput('C:\\mod\\Scope.NIF', 'scope')).toBe('C:\\mod\\Scope_aligned.nif');
    expect(defaultOutput('gun', 'fit')).toBe('gun_fitted.nif');
  });

  it('turns an error reply into an exception', () => {
    expect(() => parseReport('{"error":"nope"}')).toThrow('nope');
  });
});
