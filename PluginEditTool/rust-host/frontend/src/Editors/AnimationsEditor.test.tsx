import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import AnimationsEditor from './AnimationsEditor';
import { movesFor, type IdleTree, type IdleTreeNode } from './animation/animationData';
import { OPEN_HKX_CLIP_EVENT, type HkxClipRequest } from './animation/idlePreview';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';

const ACTION = '000800:Fallout4.esm';
const FIRST = '000801:Fallout4.esm';
const SECOND = '000802:Fallout4.esm';
const THIRD = '000803:Fallout4.esm';
const NESTED = '000804:Fallout4.esm';

function node(formKey: string, editorId: string, parent: string | null, previous: string | null, children: string[] = []): IdleTreeNode {
  return {
    formKey, type: parent === null && formKey === ACTION ? 'AACT' : 'IDLE', editorId, plugin: 'Fallout4.esm', parent, previous,
    behaviorGraph: '', animationEvent: '', animationFile: '', conditions: 0, malformed: false, children,
  };
}

const NODES = [
  node(ACTION, 'ActionIdle', null, null, [FIRST, SECOND, THIRD]),
  node(FIRST, 'IdleFirst', ACTION, null),
  node(SECOND, 'IdleSecond', ACTION, FIRST, [NESTED]),
  node(THIRD, 'IdleThird', ACTION, SECOND),
  node(NESTED, 'IdleNested', SECOND, null),
];

const treeJson = (nodes: IdleTreeNode[]) => JSON.stringify({ nodes, roots: [ACTION] });
const asTree = (nodes: IdleTreeNode[]): IdleTree => ({ nodes: new Map(nodes.map(n => [n.formKey, n])), roots: [ACTION] });

afterEach(cleanup);

describe('idle moves', () => {
  it('offers moves that keep the order of the other idles', () => {
    const tree = asTree(NODES);
    expect(movesFor(tree, FIRST)).toEqual({ down: { parent: ACTION, previous: SECOND } });
    expect(movesFor(tree, THIRD)).toEqual({
      up: { parent: ACTION, previous: FIRST },
      indent: { parent: SECOND, previous: NESTED },
    });
    expect(movesFor(tree, NESTED)).toEqual({ outdent: { parent: ACTION, previous: SECOND } });
    expect(movesFor(tree, ACTION)).toEqual({});
  });
});

describe('AnimationsEditor', () => {
  function install(extra: Record<string, unknown> = {}) {
    return stubRecordBackend({
      GetIdleTree: vi.fn(async () => treeJson(NODES)),
      GetConflictMatrix: async (formKey: string) => matrixJson('IDLE', formKey, 'Fallout4.esm', 'IdleThird', {
        AnimationEvent: 'idleThirdStart', LoopMax: '2', Parent: { value: ACTION, ref: true },
      }),
      ...extra,
    });
  }

  async function openThird() {
    render(<AnimationsEditor onBack={() => undefined} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Expand ActionIdle' }));
    fireEvent.click(screen.getByText('IdleThird'));
    await screen.findByText(/Editing IdleThird/);
  }

  it('lists the idles under their action in the order the game checks them', async () => {
    install();
    render(<AnimationsEditor onBack={() => undefined} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Expand ActionIdle' }));
    const action = screen.getByText('ActionIdle').closest('li')!;
    const names = within(action).getAllByRole('button').map(b => b.textContent).filter(t => t?.startsWith('idle'));
    expect(names).toEqual(['idleIdleFirstgame', 'idleIdleSecondgame', 'idleIdleThirdgame']);
    expect(screen.queryByText('IdleNested')).toBeNull();
  });

  it('stops a parent-link cycle after one turn instead of drawing it forever', async () => {
    const LOOP_A = '000810:Fallout4.esm';
    const LOOP_B = '000811:Fallout4.esm';
    const nodes = [node(LOOP_A, 'IdleLoopA', LOOP_B, null, [LOOP_B]), node(LOOP_B, 'IdleLoopB', LOOP_A, null, [LOOP_A])];
    install({ GetIdleTree: vi.fn(async () => JSON.stringify({ nodes, roots: [LOOP_A] })) });
    render(<AnimationsEditor onBack={() => undefined} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Expand IdleLoopA' }));
    fireEvent.click(screen.getByRole('button', { name: 'Expand IdleLoopB' }));
    expect(screen.getAllByText('IdleLoopA')).toHaveLength(2);
    expect(screen.getByText('loops back')).toBeTruthy();
    expect(screen.getAllByRole('button', { name: /Expand|Collapse/ })).toHaveLength(2);
  });

  it('moves the picked idle up into the chosen plugin and shows the new order', async () => {
    const moved = [
      node(ACTION, 'ActionIdle', null, null, [FIRST, THIRD, SECOND]),
      node(FIRST, 'IdleFirst', ACTION, null),
      { ...node(THIRD, 'IdleThird', ACTION, FIRST), plugin: 'Patch.esp' },
      { ...node(SECOND, 'IdleSecond', ACTION, THIRD, [NESTED]), plugin: 'Patch.esp' },
      node(NESTED, 'IdleNested', SECOND, null),
    ];
    let owner = 'Fallout4.esm';
    const backend = install({
      GetConflictMatrix: async (formKey: string) => matrixJson('IDLE', formKey, owner, 'IdleThird', {
        AnimationEvent: 'idleThirdStart', LoopMax: '2', Parent: { value: ACTION, ref: true },
      }),
      MoveIdle: vi.fn(async () => {
        owner = 'Patch.esp';
        backend.GetIdleTree.mockImplementation(async () => treeJson(moved));
        return JSON.stringify({ moved: THIRD, changed: [{}, {}], overridesCreated: [THIRD, SECOND] });
      }),
    });
    await openThird();
    expect((screen.getByLabelText('Animation event') as HTMLInputElement).value).toBe('idleThirdStart');
    await waitFor(() => expect((screen.getByLabelText('Write moves to plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: 'Move up' }));
    await waitFor(() => expect(backend.MoveIdle).toHaveBeenCalledWith('Patch.esp', THIRD, ACTION, FIRST));
    expect(await screen.findByText('Moved. 2 idles changed in Patch.esp, 2 of them new overrides.')).toBeTruthy();
    await screen.findByText(/Editing IdleThird \(Patch\.esp\)/);
    const action = screen.getByText('ActionIdle').closest('li')!;
    const names = within(action).getAllByRole('button').map(b => b.textContent).filter(t => t?.startsWith('idle'));
    expect(names).toEqual(['idleIdleFirstgame', 'idleIdleThirdgame', 'idleIdleSecondgame']);
  });

  it('shows why a move was refused and keeps the tree as it was', async () => {
    const backend = install({ MoveIdle: vi.fn(async () => { throw new Error('IdleOverrideLoses: a later plugin wins'); }) });
    await openThird();
    await waitFor(() => expect((screen.getByLabelText('Write moves to plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: 'Into the idle above' }));
    await waitFor(() => expect(backend.MoveIdle).toHaveBeenCalledWith('Patch.esp', THIRD, SECOND, NESTED));
    expect((await screen.findAllByRole('alert')).length).toBeGreaterThan(0);
    expect(screen.queryByText(/^Moved\./)).toBeNull();
    expect(backend.GetIdleTree).toHaveBeenCalledTimes(1);
  });

  it('reloads the tree and says so when the move reply cannot be read', async () => {
    const backend = install({ MoveIdle: vi.fn(async () => '{}') });
    await openThird();
    await waitFor(() => expect((screen.getByLabelText('Write moves to plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: 'Move up' }));
    expect(await screen.findByText('The move reply could not be read. Check the tree to see what changed.')).toBeTruthy();
    await waitFor(() => expect(backend.GetIdleTree).toHaveBeenCalledTimes(2));
  });

  it('defaults the preview to a race that shares the actor folder of the behaviour graph', async () => {
    install({
      GetConflictMatrix: async (formKey: string) => matrixJson('IDLE', formKey, 'Fallout4.esm', 'IdleThird', {
        BehaviorGraph: 'Actors\\Dog\\Behaviors\\DogRootBehavior.hkx', Parent: { value: ACTION, ref: true },
      }),
      GetRaceSkeletons: vi.fn(async () => JSON.stringify({ races: [
        { formKey: '000900:Fallout4.esm', editorId: 'HumanRace', male: 'meshes/actors/character/characterassets/skeleton.hkx', female: null },
        { formKey: '000901:Fallout4.esm', editorId: 'DogRace', male: 'Actors\\Dog\\CharacterAssets\\skeleton.hkx', female: null },
      ] })),
    });
    await openThird();
    await waitFor(() => expect((screen.getByLabelText('Race skeleton') as HTMLSelectElement).value).toBe('000901:Fallout4.esm'));
  });

  it('keeps an idle picked while a move is still being written', async () => {
    let finish: (reply: string) => void = () => undefined;
    const backend = install({
      MoveIdle: vi.fn(() => new Promise<string>(resolve => { finish = resolve; })),
      GetConflictMatrix: async (formKey: string) =>
        matrixJson('IDLE', formKey, 'Fallout4.esm', formKey === FIRST ? 'IdleFirst' : 'IdleThird', { Parent: { value: ACTION, ref: true } }),
    });
    await openThird();
    await waitFor(() => expect((screen.getByLabelText('Write moves to plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: 'Move up' }));
    await waitFor(() => expect(backend.MoveIdle).toHaveBeenCalled());
    fireEvent.click(screen.getByText('IdleFirst'));
    await screen.findByText(/Editing IdleFirst/);
    finish(JSON.stringify({ moved: THIRD, changed: [{}], overridesCreated: [] }));
    await screen.findByText('Moved. 1 idle changed in Patch.esp.');
    await waitFor(() => expect(backend.GetIdleTree).toHaveBeenCalledTimes(2));
    expect(screen.getByText(/Editing IdleFirst/)).toBeTruthy();
    expect(screen.queryByText(/Editing IdleThird/)).toBeNull();
  });

  it('finds the clip the idle event starts in its behaviour graph and opens it on the picked race skeleton', async () => {
    const backend = install({
      GetConflictMatrix: async (formKey: string) => matrixJson('IDLE', formKey, 'Fallout4.esm', 'IdleThird', {
        BehaviorGraph: 'Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx', AnimationEvent: 'idleThirdStart', Parent: { value: ACTION, ref: true },
      }),
      GetRaceSkeletons: vi.fn(async () => JSON.stringify({ races: [
        { formKey: '000901:Fallout4.esm', editorId: 'DogRace', male: 'meshes/actors/dog/characterassets/skeleton.hkx', female: null },
        { formKey: '000900:Fallout4.esm', editorId: 'HumanRace', male: 'meshes/actors/character/characterassets/skeleton.hkx',
          female: 'meshes/actors/character/characterassets/skeletonfemale.hkx' },
      ] })),
    });
    const extract = vi.fn(async (_data: string, _mo2: string, _profile: string, asset: string) =>
      JSON.stringify({ path: `C:/cache/${asset}`, extracted: true, asset, provider: {}, size: 1 }));
    const behavior = {
      graph_name: 'Raider', root_node: 0, events: [{ name: 'IdleThirdStart', flags: 0 }], variables: [], nodes: [],
      state_machines: [{ node: 0, start_state_id: 0, start_state_mode: 0, change_event_id: -1, first_state: 0, state_count: 1, first_wildcard: 0, wildcard_count: 0 }],
      states: [{ state_machine: 0, name: 'Smoke', state_id: 4, generator_node: 2, first_transition: 0, transition_count: 0 }],
      transitions: [{ state_machine: 0, state: -1, event_id: 0, to_state_id: 4 }],
      clips: [{ node: 3, animation: 'Animations\\IdleThird.hkx', mode: 0 }],
      edges: [{ parent: 2, child: 3, role: 0, slot: 0, weight: 1 }],
    };
    const hkx = { ExtractAnimationAsset: extract, ReadBehaviorAuthoring: vi.fn(async () => JSON.stringify(behavior)) };
    const settings = { GetSettings: vi.fn(async () => JSON.stringify({ DataFolder: 'D:/Fallout 4/Data', Mo2InstancePath: 'D:/MO2' })) };
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend, hkx, settings } } });
    const opened: HkxClipRequest[] = [];
    const listen = (event: Event) => opened.push((event as CustomEvent<HkxClipRequest>).detail);
    window.addEventListener(OPEN_HKX_CLIP_EVENT, listen);
    try {
      await openThird();
      await waitFor(() => expect((screen.getByLabelText('Race skeleton') as HTMLSelectElement).value).toBe('000900:Fallout4.esm'));
      fireEvent.change(screen.getByLabelText('Body'), { target: { value: 'female' } });
      fireEvent.click(screen.getByRole('button', { name: 'Preview on skeleton' }));
      await waitFor(() => expect(opened).toHaveLength(1));
      expect(opened[0]).toEqual({
        skeleton: 'C:/cache/meshes/actors/character/characterassets/skeletonfemale.hkx',
        animation: 'C:/cache/meshes/actors/character/animations/idlethird.hkx',
      });
      expect(extract).toHaveBeenCalledWith('D:/Fallout 4/Data', 'D:/MO2', '', 'meshes/actors/character/behaviors/raiderrootbehavior.hkx');
      expect(hkx.ReadBehaviorAuthoring).toHaveBeenCalledWith('C:/cache/meshes/actors/character/behaviors/raiderrootbehavior.hkx');

      fireEvent.change(screen.getByLabelText('Race skeleton'), { target: { value: '000901:Fallout4.esm' } });
      expect(screen.getByText('DogRace has no female skeleton.')).toBeTruthy();
      expect((screen.getByRole('button', { name: 'Preview on skeleton' }) as HTMLButtonElement).disabled).toBe(true);
    } finally {
      window.removeEventListener(OPEN_HKX_CLIP_EVENT, listen);
    }
  });
});
