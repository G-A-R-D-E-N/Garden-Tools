import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxHost } from '../../../core/backend';
import HkxRagdollTools from './HkxRagdollTools';
import { buildPreviewOptions, buildSaveEdits } from './hkxRagdollClient';
import { buildRagdollScene, ragdollGeometry, type RagdollScene } from './hkxRagdollScene';

const PATH = 'C:\\Data\\Meshes\\Actors\\Character\\Ragdoll.hkx';

const ragdoll = {
  loaded: true,
  shapes: [{ id: 3, kind: 'capsule', radius: 0.25, half_extents: [0, 0, 0], children: [], vertex_count: 8, face_count: 6 }],
  bodies: [
    { id: 0, name: ' Root Body ', shape_id: 3, bone_index: 7, mass: 2.5, center_of_mass: [1, 2, 3],
      position: [0, 0, 0], rotation: [0, 0, 0, 1] },
    { id: 1, name: 'Child Body', shape_id: 9, bone_index: -1, mass: 0, center_of_mass: [0, 0, 0],
      position: [0, 0, 1], rotation: [0, 0, 0, 1] },
  ],
  constraints: [{
    id: 0, kind: 'ragdoll', body_a: 1, body_b: 0, min_angle: 0, max_angle: 0,
    twist_min_angle: -0.5, twist_max_angle: 0.75, cone_max_angle: 0.625,
    plane_min_angle: null, plane_max_angle: null, friction: null, cone_angle_mode: 0, plane_angle_mode: null,
    has_preview_limits: true,
  }],
};

const previewReply = {
  steps: 120,
  frames: [{ step: 0, bodies: [] }],
  bodies: [],
  constraints: [{
    constraint: 0, kind: 'ragdoll', anchor_error: 0.001, twist_angle: 0.31, cone_angle: 0.2, hinge_angle: null,
    violation: 0, overridden: true,
  }],
};

const hostWith = (extra: Record<string, unknown> = {}) => ({
  ReadRagdoll: vi.fn(async () => JSON.stringify(ragdoll)),
  PreviewRagdoll: vi.fn(async () => JSON.stringify(previewReply)),
  SaveRagdoll: vi.fn(async () => JSON.stringify({ saved: true, path: 'out.hkx', sha256: 'x' })),
  ...extra,
}) as unknown as HkxHost & Record<'ReadRagdoll' | 'PreviewRagdoll' | 'SaveRagdoll', ReturnType<typeof vi.fn>>;

async function loaded(host: HkxHost) {
  render(<HkxRagdollTools host={host} disabled={false} />);
  fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
  fireEvent.click(screen.getByText('Load ragdoll'));
  await waitFor(() => expect(screen.getByLabelText('Ragdoll constraints').textContent).toContain('constraint 0'));
}

const pick = () => fireEvent.click(screen.getByText(/constraint 0 \(ragdoll\)/));
const setLimit = (field: string, value: string) => fireEvent.change(screen.getByLabelText(field), { target: { value } });

afterEach(() => cleanup());

describe('HkxRagdollTools', () => {
  it('keeps a preview limit override out of the save payload', async () => {
    const host = hostWith();
    await loaded(host);
    pick();
    setLimit('twist_max', '0.2');
    fireEvent.click(screen.getByText('Preview limit'));
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(screen.getByLabelText('Preview joints').textContent).toContain('preview override'));

    const options = JSON.parse(host.PreviewRagdoll.mock.calls[0][1] as string);
    expect(options.limit_overrides).toEqual([{ constraint: 0, twist_min: -0.5, twist_max: 0.2, cone_max: 0.625 }]);
    expect(screen.getByLabelText('Edit counts').textContent).toContain('1 preview override(s), 0 staged edit(s)');

    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'C:\\out\\edited.hkx' } });
    expect((screen.getByText('Save as') as HTMLButtonElement).disabled).toBe(true);

    setLimit('twist_max', '0.3');
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(host.SaveRagdoll).toHaveBeenCalledTimes(1));
    const [source, out, editsText, overwrite] = host.SaveRagdoll.mock.calls[0];
    expect(source).toBe(PATH);
    expect(out).toBe('C:\\out\\edited.hkx');
    expect(overwrite).toBe(false);
    const edits = JSON.parse(editsText as string);
    expect(edits.constraints).toEqual([{ constraint: 0, twist_max: 0.3 }]);
    expect(editsText).not.toContain('0.2');
  });

  it('sends added impulses and the body collision choice with the preview, and Recover drops the impulses', async () => {
    const host = hostWith();
    await loaded(host);
    const type = (label: string, value: string) => fireEvent.change(screen.getByLabelText(label), { target: { value } });
    expect((screen.getByText('Add impulse') as HTMLButtonElement).disabled).toBe(true);
    type('Impulse body', '1');
    type('linear impulse y', '2.5');
    fireEvent.click(screen.getByText('Add impulse'));
    type('angular impulse z', '1');
    fireEvent.click(screen.getByText('Add impulse'));
    fireEvent.click(screen.getByLabelText('Body collision'));
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(host.PreviewRagdoll).toHaveBeenCalledTimes(1));
    const sent = JSON.parse(host.PreviewRagdoll.mock.calls[0][1] as string);
    expect(sent.body_collision).toBe(false);
    expect(sent.impulses).toEqual([{ body: 1, linear: [0, 2.5, 0] }, { body: 1, linear: [0, 2.5, 0], angular: [0, 0, 1] }]);

    await waitFor(() => expect((screen.getByText('Recover') as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByText('Recover'));
    expect(screen.queryByLabelText('Preview impulses')).toBeNull();
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(host.PreviewRagdoll).toHaveBeenCalledTimes(2));
    expect(JSON.parse(host.PreviewRagdoll.mock.calls[1][1] as string).impulses).toBeUndefined();
  });

  it('lists several pinned constraints together and unpins them one at a time', async () => {
    const two = { ...ragdoll, constraints: [ragdoll.constraints[0], { ...ragdoll.constraints[0], id: 1 }] };
    await loaded(hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(two)) }));
    const select = (id: number) => fireEvent.click(screen.getByText(new RegExp(`constraint ${id} \\(ragdoll\\)`), { selector: 'button' }));
    select(0);
    fireEvent.click(screen.getByText('Pin constraint'));
    select(1);
    fireEvent.click(screen.getByText('Pin constraint'));
    const rows = () => Array.from(screen.getByLabelText('Pinned constraints').querySelectorAll('tbody th'), cell => cell.textContent);
    expect(rows()).toEqual(['constraint 0 (ragdoll)', 'constraint 1 (ragdoll)']);
    fireEvent.click(screen.getAllByText('Unpin')[0]);
    expect(rows()).toEqual(['constraint 1 (ragdoll)']);
  });

  it('shows the pivots and axes of the selected constraint', async () => {
    const frame = (x: number) => ({ pivot: [x, 0, 0], axes: [[1, 0, 0], [0, 1, 0], [0, 0, 1]], world_pivot: [x, 0, 9],
                                    world_axes: [[1, 0, 0], [0, 1, 0], [0, 0, 1]] });
    const framed = { ...ragdoll, constraints: [{ ...ragdoll.constraints[0], frame_a: frame(2), frame_b: null,
                                                 twist_axis: 0, twist_ref_axis: 1, cone_twist_axis: 2, cone_ref_axis: 1 }] };
    await loaded(hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(framed)) }));
    pick();
    const table = screen.getByLabelText('Constraint frames').textContent;
    expect(table).toContain('2.000, 0.000, 0.000');
    expect(table).toContain('2.000, 0.000, 9.000');
    expect(table).toContain('twist X, twist reference Y, cone twist Z');
    expect(table).toContain('no readable frame');
  });

  it('builds the preview options and the save edits from separate lists', () => {
    const overrides = { 0: { twist_max: 0.2 } };
    const staged = { 1: { hinge_max: 0.4 } };
    expect(buildPreviewOptions(overrides, 60, 12).limit_overrides).toEqual([{ constraint: 0, twist_max: 0.2 }]);
    expect(buildSaveEdits(staged).constraints).toEqual([{ constraint: 1, hinge_max: 0.4 }]);
    expect(buildSaveEdits({})).toEqual({ constraints: [] });
  });

  it('stages a capsule resize along its stored axis and a material edit into the save payload', async () => {
    const withShapes = {
      ...ragdoll,
      capsules: [
        { shape: 3, a: [0, 0, -1], b: [0, 0, 1], radius: 0.25, editable: true, reason: '' },
        { shape: 4, a: [0, 0, 0], b: [0, 1, 0], radius: 0.1, editable: false, reason: 'the stored volume differs' },
      ],
      materials: [{ material: 2, dynamic_friction: 0.59765625, static_friction: 0.59765625, restitution: 0.19921875, shared: true }],
    };
    const host = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(withShapes)) });
    await loaded(host);
    expect(screen.getByLabelText('Ragdoll capsules').textContent).toContain('not editable: the stored volume differs');

    fireEvent.click(screen.getByText(/capsule 3 length 2.000/));
    fireEvent.change(screen.getByLabelText('capsule length'), { target: { value: '1' } });
    fireEvent.change(screen.getByLabelText('capsule radius'), { target: { value: '0.5' } });
    fireEvent.click(screen.getByText('Stage capsule'));

    fireEvent.click(screen.getByText(/material 2 \(shared\)/));
    fireEvent.change(screen.getByLabelText('restitution'), { target: { value: '0.05' } });
    fireEvent.click(screen.getByLabelText('Change every body that uses this material'));
    fireEvent.click(screen.getByText('Stage material'));
    expect(screen.getByLabelText('Edit counts').textContent).toContain('2 staged edit(s)');

    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'out.hkx' } });
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(host.SaveRagdoll).toHaveBeenCalledTimes(1));
    const edits = JSON.parse(host.SaveRagdoll.mock.calls[0][2] as string);
    expect(edits.shapes).toEqual([{ shape: 3, a: [0, 0, -0.5], b: [0, 0, 0.5], radius: 0.5 }]);
    expect(edits.materials).toEqual([{ material: 2, restitution: 0.05, allow_shared: true }]);
    expect(edits.constraints).toEqual([]);
  });

  it('drops the staged shape edits and the open capsule and material controls when another file loads', async () => {
    const first = {
      ...ragdoll,
      capsules: [{ shape: 3, a: [0, 0, -1], b: [0, 0, 1], radius: 0.25, editable: true, reason: '' }],
      materials: [{ material: 2, dynamic_friction: 0.5, static_friction: 0.5, restitution: 0.2, shared: false }],
    };
    const host = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(first)) });
    await loaded(host);
    fireEvent.click(screen.getByText(/capsule 3 length 2.000/));
    fireEvent.change(screen.getByLabelText('capsule radius'), { target: { value: '0.5' } });
    fireEvent.click(screen.getByText('Stage capsule'));
    fireEvent.click(screen.getByText(/material 2/));
    expect(screen.getByLabelText('Edit counts').textContent).toContain('1 staged edit(s)');

    host.ReadRagdoll.mockImplementation(async () => JSON.stringify({ ...first, capsules: [{ ...first.capsules[0], radius: 0.3 }] }));
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByLabelText('Edit counts').textContent).toContain('0 staged edit(s)'));
    expect(screen.queryByLabelText('capsule radius')).toBeNull();
    expect(screen.queryByLabelText('Material editing')).toBeNull();
  });

  it('shows no capsule or material controls for a reply without them and omits empty shape lists from the save', async () => {
    await loaded(hostWith());
    expect(screen.queryByLabelText('Shape and material editing')).toBeNull();
    expect(buildSaveEdits({}, { capsules: {}, materials: {} })).toEqual({ constraints: [] });
  });

  it('names a joint that ran past its limit instead of showing a clean preview', async () => {
    const broken = { ...previewReply, constraints: [{ ...previewReply.constraints[0], violation: 0.12 }] };
    const host = hostWith({ PreviewRagdoll: vi.fn(async () => JSON.stringify(broken)) });
    await loaded(host);
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(screen.getByLabelText('Preview joints').textContent).toContain('over its limit by 0.120 rad'));
    expect(screen.getByRole('status').textContent).toContain('nothing was saved');
  });

  it('shows the engine refusal for a save and a preview', async () => {
    const host = hostWith({
      SaveRagdoll: vi.fn(async () => JSON.stringify({ error: 'RagdollRefused: shape_geometry_unsupported; nothing was written' })),
      PreviewRagdoll: vi.fn(async () => JSON.stringify({ error: 'PreviewRefused: BadMass: body 0 needs a mass' })),
    });
    await loaded(host);
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('BadMass'));
    pick();
    setLimit('twist_max', '0.5');
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'out.hkx' } });
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('shape_geometry_unsupported'));
  });

  it('stages plane and friction edits for the save only and makes a field in another angle mode read only', async () => {
    const withPlane = {
      ...ragdoll,
      constraints: [{ ...ragdoll.constraints[0], plane_min_angle: -0.3, plane_max_angle: 0.3, friction: 1,
                      cone_angle_mode: 0, plane_angle_mode: 1 }],
    };
    const host = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(withPlane)) });
    await loaded(host);
    pick();
    expect((screen.getByLabelText('plane_min') as HTMLInputElement).value).toBe('-0.3');
    expect((screen.getByLabelText('friction') as HTMLInputElement).value).toBe('1');
    setLimit('plane_max', '0.1');
    setLimit('friction', '2.5');
    fireEvent.click(screen.getByText('Preview limit'));
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(host.PreviewRagdoll).toHaveBeenCalledTimes(1));
    const options = JSON.parse(host.PreviewRagdoll.mock.calls[0][1] as string);
    expect(options.limit_overrides).toEqual([{ constraint: 0, twist_min: -0.5, twist_max: 0.75, cone_max: 0.625 }]);

    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'out.hkx' } });
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(host.SaveRagdoll).toHaveBeenCalledTimes(1));
    const edits = JSON.parse(host.SaveRagdoll.mock.calls[0][2] as string);
    expect(edits.constraints).toEqual([{ constraint: 0, plane_max: 0.1, friction: 2.5 }]);
    expect(buildPreviewOptions({ 0: { plane_max: 0.1, friction: 2 } }, 60, 12).limit_overrides).toEqual([]);

    cleanup();
    const foreign = { ...withPlane, constraints: [{ ...withPlane.constraints[0], cone_angle_mode: 3, plane_angle_mode: 0 }] };
    const other = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(foreign)) });
    await loaded(other);
    pick();
    for (const field of ['cone_max', 'plane_min', 'plane_max']) {
      expect((screen.getByLabelText(field) as HTMLInputElement).disabled).toBe(true);
    }
    expect(screen.getByLabelText('cone_max read only').textContent).toContain('angle measurement mode 3');
    expect((screen.getByLabelText('twist_max') as HTMLInputElement).disabled).toBe(false);
    expect((screen.getByLabelText('friction') as HTMLInputElement).disabled).toBe(false);
    setLimit('twist_max', '0.4');
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'out.hkx' } });
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(other.SaveRagdoll).toHaveBeenCalledTimes(1));
    expect(JSON.parse(other.SaveRagdoll.mock.calls[0][2] as string).constraints)
      .toEqual([{ constraint: 0, twist_max: 0.4 }]);
  });

  it('says the host build cannot load or preview instead of showing an empty ragdoll', async () => {
    render(<HkxRagdollTools host={{} as HkxHost} disabled={false} />);
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('cannot read a ragdoll'));
  });

  it('reports a file with no ragdoll with the engine headline', async () => {
    const host = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify({ loaded: false, headline: 'This file holds a skeleton but no ragdoll' })) });
    render(<HkxRagdollTools host={host} disabled={false} />);
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('skeleton but no ragdoll'));
  });

  it('reports overlay toggles, selection and the loaded bodies to the viewport through onScene', async () => {
    const onScene = vi.fn();
    render(<HkxRagdollTools host={hostWith()} disabled={false} onScene={onScene} />);
    const last = () => onScene.mock.calls[onScene.mock.calls.length - 1][0];
    fireEvent.click(screen.getByLabelText('skeleton overlay'));
    expect(last().overlays).toEqual({ skeleton: false, mesh: false, ragdoll: true });
    fireEvent.click(screen.getByLabelText('ragdoll overlay'));
    expect(last().overlays.ragdoll).toBe(false);
    fireEvent.click(screen.getByLabelText('ragdoll overlay'));
    expect((screen.getByLabelText('mesh overlay') as HTMLInputElement).disabled).toBe(true);

    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByLabelText('Ragdoll bodies').textContent).toContain('body 1 Child Body'));
    expect(last().bodies).toEqual([{ id: 0, position: [0, 0, 0] }, { id: 1, position: [0, 0, 1] }]);
    expect(last().links).toEqual([{ id: 0, a: 1, b: 0 }]);
    expect(last().frameKey).toBe(`ragdoll|${PATH}`);
    fireEvent.click(screen.getByText(/body 1 Child Body/));
    expect(last().selection).toEqual({ body: 1, constraint: null });
    pick();
    expect(last().selection).toEqual({ body: null, constraint: 0 });
  });

  it('lists each body with its shape, bone, mass, centre of mass and frame', async () => {
    await loaded(hostWith());
    const rows = screen.getByLabelText('Ragdoll bodies').querySelectorAll('tbody tr');
    const cells = (row: Element) => Array.from(row.querySelectorAll('th, td'), cell => cell.textContent);
    expect(cells(rows[0])).toEqual(['body 0 Root Body', 'capsule 3', '7', '2.500', '1.000, 2.000, 3.000',
      '0.000, 0.000, 0.000', '0.000, 0.000, 0.000, 1.000']);
    expect(cells(rows[1]).slice(1, 5)).toEqual(['shape 9', '-', '-', '-']);
    expect(rows[0].querySelector('th')?.getAttribute('scope')).toBe('row');
  });

  it('keeps a pinned constraint on screen until it is unpinned or another file loads', async () => {
    await loaded(hostWith());
    const pinned = () => screen.queryByRole('region', { name: 'Pinned constraint' });
    pick();
    fireEvent.change(screen.getByLabelText('twist_max'), { target: { value: '1' } });
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.click(screen.getByText('Pin constraint'));
    expect(pinned()?.textContent).toContain('staged: twist_max 1');
    fireEvent.click(screen.getByText(/body 1 Child Body/, { selector: 'button' }));
    expect(screen.queryByRole('group', { name: 'Limit editing' })).toBeNull();
    expect(pinned()?.textContent).toContain('constraint 0 (ragdoll)');
    expect(pinned()?.textContent).toContain('body 1 Child Body to body 0 Root Body');
    expect(pinned()?.textContent).toContain('limits: twist_min -0.500, twist_max 0.750, cone_max 0.625');

    fireEvent.click(screen.getByText('Edit limits'));
    expect(screen.getByRole('group', { name: 'Limit editing' })).toBeTruthy();
    fireEvent.click(screen.getByText('Unpin'));
    expect(pinned()).toBeNull();
    expect(document.activeElement).toBe(screen.getByText(/constraint 0 \(ragdoll\)/, { selector: 'button' }));

    fireEvent.click(screen.getByText('Pin constraint'));
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(pinned()).toBeNull());
  });

  it('keeps each constraint its own unstaged draft when the pinned constraint is edited', async () => {
    const two = { ...ragdoll, constraints: [ragdoll.constraints[0], { ...ragdoll.constraints[0], id: 1 }] };
    await loaded(hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(two)) }));
    const select = (id: number) => fireEvent.click(screen.getByText(new RegExp(`constraint ${id} \\(ragdoll\\)`), { selector: 'button' }));
    const twistMax = () => (screen.getByLabelText('twist_max') as HTMLInputElement).value;

    select(0);
    fireEvent.click(screen.getByText('Pin constraint'));
    select(1);
    setLimit('twist_max', '0.2');
    fireEvent.click(screen.getByText('Edit limits'));
    expect(twistMax()).toBe('0.75');
    select(1);
    expect(twistMax()).toBe('0.2');

    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.queryByRole('group', { name: 'Limit editing' })).toBeNull());
    select(1);
    expect(twistMax()).toBe('0.75');
  });

  it('clears the pin and drafts when a different file loads', async () => {
    await loaded(hostWith());
    pick();
    setLimit('twist_max', '0.2');
    fireEvent.click(screen.getByText('Pin constraint'));
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: 'C:\\Data\\Meshes\\Actors\\Other\\Ragdoll.hkx' } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.queryByRole('region', { name: 'Pinned constraint' })).toBeNull());
    expect(screen.queryByRole('group', { name: 'Limit editing' })).toBeNull();
    pick();
    expect((screen.getByLabelText('twist_max') as HTMLInputElement).value).toBe('0.75');
  });

  it('moves the reported bodies to the last preview frame and back on recover', async () => {
    const moved = { ...previewReply, frames: [{ step: 0, bodies: [] }, { step: 120, bodies: [{ body: 1, position: [5, 0, 1], rotation: [0, 0, 0, 1] }] }] };
    const onScene = vi.fn();
    const host = hostWith({ PreviewRagdoll: vi.fn(async () => JSON.stringify(moved)) });
    render(<HkxRagdollTools host={host} disabled={false} onScene={onScene} />);
    const last = () => onScene.mock.calls[onScene.mock.calls.length - 1][0];
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByLabelText('Ragdoll constraints').textContent).toContain('constraint 0'));
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(last().bodies[1].position).toEqual([5, 0, 1]));
    expect(last().bodies[0].position).toEqual([0, 0, 0]);
    fireEvent.click(screen.getByText('Recover'));
    expect(last().bodies[1].position).toEqual([0, 0, 1]);
  });

  it('sends the loaded clip pose to the preview only when the pose box is ticked', async () => {
    const poseBones = [{ translation: [1, 2, 3], rotation: [0, 0, 0, 1] }];
    const host = hostWith();
    render(<HkxRagdollTools host={host} disabled={false} poseBones={poseBones} />);
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByLabelText('Ragdoll constraints').textContent).toContain('constraint 0'));
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(host.PreviewRagdoll).toHaveBeenCalledTimes(1));
    expect(JSON.parse(host.PreviewRagdoll.mock.calls[0][1] as string).pose).toBeUndefined();

    fireEvent.click(screen.getByLabelText('Pose from loaded clip'));
    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(host.PreviewRagdoll).toHaveBeenCalledTimes(2));
    expect(JSON.parse(host.PreviewRagdoll.mock.calls[1][1] as string).pose).toEqual([{ position: [1, 2, 3], rotation: [0, 0, 0, 1] }]);
  });

  it('does not stage a preview override when the constraint is selected again', async () => {
    const host = hostWith();
    await loaded(host);
    pick();
    setLimit('twist_max', '0.2');
    fireEvent.click(screen.getByText('Preview limit'));
    pick();
    expect((screen.getByLabelText('twist_max') as HTMLInputElement).value).toBe('0.75');
    expect(screen.getByLabelText('Preview override values').textContent).toContain('twist_max 0.2');

    fireEvent.click(screen.getByText('Stage edit'));
    expect(screen.getByLabelText('Edit counts').textContent).toContain('1 preview override(s), 0 staged edit(s)');
    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'C:\\out\\edited.hkx' } });
    expect((screen.getByText('Save as') as HTMLButtonElement).disabled).toBe(true);
  });

  it('stages only the fields the user changed, so an untouched out-of-range stored plane or friction is never sent', async () => {
    const odd = {
      ...ragdoll,
      constraints: [{ ...ragdoll.constraints[0], plane_min_angle: -4, plane_max_angle: 0.3, friction: -1,
                      cone_angle_mode: 0, plane_angle_mode: 1 }],
    };
    const host = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify(odd)) });
    await loaded(host);
    pick();
    setLimit('twist_max', '0.4');
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'out.hkx' } });
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(host.SaveRagdoll).toHaveBeenCalledTimes(1));
    expect(JSON.parse(host.SaveRagdoll.mock.calls[0][2] as string).constraints).toEqual([{ constraint: 0, twist_max: 0.4 }]);
    await waitFor(() => expect((screen.getByText('Save as') as HTMLButtonElement).disabled).toBe(false));

    pick();
    setLimit('plane_max', '0.2');
    fireEvent.click(screen.getByText('Stage edit'));
    pick();
    setLimit('plane_max', '0.3');
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(host.SaveRagdoll).toHaveBeenCalledTimes(2));
    expect(JSON.parse(host.SaveRagdoll.mock.calls[1][2] as string).constraints)
      .toEqual([{ constraint: 0, twist_max: 0.4, plane_max: 0.3 }]);
  });

  it('does not store a preview override or a staged edit that holds no field', async () => {
    const host = hostWith();
    await loaded(host);
    pick();
    for (const field of ['twist_min', 'twist_max', 'cone_max']) setLimit(field, '');
    fireEvent.click(screen.getByText('Preview limit'));
    fireEvent.click(screen.getByText('Stage edit'));
    expect(screen.getByLabelText('Edit counts').textContent).toContain('0 preview override(s), 0 staged edit(s)');
    expect(screen.queryByLabelText('Preview override values')).toBeNull();
  });

  it('refuses a clip pose with a different bone count than the ragdoll and says so', async () => {
    const host = hostWith({ ReadRagdoll: vi.fn(async () => JSON.stringify({ ...ragdoll, animation_skeleton: { name: 'Rig', bone_count: 2 } })) });
    const poseBones = [{ translation: [1, 2, 3], rotation: [0, 0, 0, 1] }];
    render(<HkxRagdollTools host={host} disabled={false} poseBones={poseBones} />);
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByLabelText('Pose mismatch').textContent).toContain('1 bones but this ragdoll expects 2'));
    expect((screen.getByLabelText('Pose from loaded clip') as HTMLInputElement).disabled).toBe(true);
  });

  it('offers no pose option when no clip pose is loaded', async () => {
    render(<HkxRagdollTools host={hostWith()} disabled={false} poseBones={null} />);
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: PATH } });
    fireEvent.click(screen.getByText('Load ragdoll'));
    await waitFor(() => expect(screen.getByLabelText('Ragdoll constraints').textContent).toContain('constraint 0'));
    expect((screen.getByLabelText('Pose from loaded clip') as HTMLInputElement).disabled).toBe(true);
  });

  it('previews and saves the loaded file, not a path typed after loading', async () => {
    const host = hostWith();
    await loaded(host);
    pick();
    setLimit('twist_max', '0.3');
    fireEvent.click(screen.getByText('Stage edit'));
    fireEvent.change(screen.getByLabelText('Ragdoll path'), { target: { value: 'C:\\Data\\Other.hkx' } });

    fireEvent.click(screen.getByText('Run preview'));
    await waitFor(() => expect(host.PreviewRagdoll).toHaveBeenCalledTimes(1));
    expect(host.PreviewRagdoll.mock.calls[0][0]).toBe(PATH);

    fireEvent.change(screen.getByLabelText('Save as path'), { target: { value: 'out.hkx' } });
    await waitFor(() => expect((screen.getByText('Save as') as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByText('Save as'));
    await waitFor(() => expect(host.SaveRagdoll).toHaveBeenCalledTimes(1));
    expect(host.SaveRagdoll.mock.calls[0][0]).toBe(PATH);
  });
});

describe('ragdollGeometry', () => {
  const scene = (patch: Partial<RagdollScene> = {}): RagdollScene => ({
    overlays: { skeleton: true, mesh: false, ragdoll: true },
    selection: { body: null, constraint: null },
    bodies: [{ id: 0, position: [0, 0, 0] }, { id: 1, position: [0, 0, 1] }],
    links: [{ id: 7, a: 0, b: 1 }],
    frameKey: 'k',
    ...patch,
  });

  it('draws bodies and links, and nothing when the ragdoll overlay is off', () => {
    expect(ragdollGeometry(scene()).normal).toHaveLength(6 + 6 + 2);
    expect(ragdollGeometry(scene({ overlays: { skeleton: true, mesh: false, ragdoll: false } }))).toEqual({ normal: [], selected: [] });
  });

  it('moves a selected body or constraint into the highlight list', () => {
    const body = ragdollGeometry(scene({ selection: { body: 1, constraint: null } }));
    expect(body.selected).toHaveLength(6);
    expect(body.normal).toHaveLength(6 + 2);
    const link = ragdollGeometry(scene({ selection: { body: null, constraint: 7 } }));
    expect(link.selected).toEqual([[0, 0, 0], [0, 0, 1]]);
    expect(link.normal).toHaveLength(12);
  });

  it('skips a link to a missing body and a body without a finite position', () => {
    const view = { bodies: [{ id: 0, name: 'a', position: [0, 0, 0] }, { id: 1, name: 'b', position: [Number.NaN, 0, 0] }, { id: 2, name: 'c' }], constraints: [], poseBoneCount: null };
    const built = buildRagdollScene(view, null, { skeleton: true, mesh: false, ragdoll: true }, { body: null, constraint: null }, 'p');
    expect(built.bodies).toEqual([{ id: 0, position: [0, 0, 0] }]);
    expect(ragdollGeometry(scene({ links: [{ id: 1, a: 0, b: 9 }] })).normal).toHaveLength(12);
  });
});
