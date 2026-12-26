import { cleanup, fireEvent, render, renderHook, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxAuthoringModel } from './behaviorAuthoringClient';
import BgsGraphStudio, { type BgsGraphStudioProps } from './BgsGraphStudio';
import BgsClipBrowser from './BgsClipBrowser';
import BgsSymbolBrowser from './BgsSymbolBrowser';
import { clipAnimationNameFor, resolveClipAnimationPath } from './bgsGraphLayout';
import { useBgsAnimationRoot } from '../useHkxBehavior';
import { rememberExtracted } from '../animation/useAnimationIndex';

afterEach(() => {
  cleanup();
});

const modelWithBrokenState: HkxAuthoringModel = {
  graph_name: 'TestBehavior',
  root_node: 0,
  events: [{ name: 'Evt0', flags: 0 }],
  variables: [{ name: 'VarSpeed', type: 4 }],
  nodes: [
    { name: 'RootSM', class_name: 'hkbStateMachine', kind: 1 },
    { name: 'IdleClip', class_name: 'hkbClipGenerator', kind: 3 },
  ],
  state_machines: [
    { node: 0, start_state_id: 0, start_state_mode: 0, change_event_id: -1, first_state: 0, state_count: 2, first_wildcard: 0, wildcard_count: 0 },
  ],
  states: [
    { state_machine: 0, name: 'Idle', state_id: 0, generator_node: 1, first_transition: 0, transition_count: 0 },
    { state_machine: 0, name: 'EmptyCrashState', state_id: 1, generator_node: -1, first_transition: 0, transition_count: 0 },
  ],
  transitions: [],
  clips: [{ node: 1, animation: 'Animations\\Idle.hkx', mode: 1, playback_speed: 1.5, start_time: 0, crop_start: 0, crop_end: 0 }],
  blenders: [],
  blend_children: [],
  edges: [],
  bindings: [],
  validation: { errors: 0, warnings: 0, issue_total: 0, issues: [] },
};

const repairedModel: HkxAuthoringModel = {
  ...modelWithBrokenState,
  states: modelWithBrokenState.states.map(s => ({ ...s, generator_node: 1 })),
};

function renderStudio(overrides: Partial<BgsGraphStudioProps> = {}) {
  const props: BgsGraphStudioProps = {
    behaviorPath: 'C:\\TestBehavior.hkx',
    onChangeBehaviorPath: vi.fn(),
    onBrowseBehavior: vi.fn(),
    onOpenBehavior: vi.fn(),
    model: modelWithBrokenState,
    validation: modelWithBrokenState.validation,
    edits: [],
    onQueueEdit: vi.fn(),
    onDiscardEdits: vi.fn(),
    onSaveEdits: vi.fn(),
    busy: false,
    disabled: false,
    notice: '',
    error: '',
    ...overrides,
  };
  render(<BgsGraphStudio {...props} />);
  return props;
}

describe('BGS Graph Studio, Symbol Browser, and Live Clip Browser', () => {
  it('blocks saving when a state has no generator', () => {
    render(
      <BgsGraphStudio
        behaviorPath="C:\\TestBehavior.hkx"
        onChangeBehaviorPath={vi.fn()}
        onBrowseBehavior={vi.fn()}
        onOpenBehavior={vi.fn()}
        model={modelWithBrokenState}
        validation={modelWithBrokenState.validation}
        edits={[{ kind: 'add_event', name: 'NewEvt' }]}
        onQueueEdit={vi.fn()}
        onDiscardEdits={vi.fn()}
        onSaveEdits={vi.fn()}
        busy={false}
        disabled={false}
        notice=""
        error=""
      />,
    );

    expect(screen.getByText(/Crash guard: 1 state\(s\) have no generator/i)).toBeTruthy();
    const saveBtn = screen.getByRole('button', { name: /Save \(1\)/i }) as HTMLButtonElement;
    expect(saveBtn.disabled).toBe(true);
  });

  it('lists clips and retimes live preview speed as the user types', () => {
    const onSelect = vi.fn();
    const onLiveSpeed = vi.fn();
    const onQueue = vi.fn();

    render(
      <BgsClipBrowser
        model={modelWithBrokenState}
        activeClipIndex={0}
        onSelectClip={onSelect}
        onLiveSpeedChange={onLiveSpeed}
        onQueueEdit={onQueue}
        disabled={false}
      />,
    );

    fireEvent.click(screen.getByRole('button', { name: /IdleClip/i }));
    expect(onSelect).toHaveBeenCalledWith(0);

    const speedInput = screen.getByLabelText('Live clip speed');
    fireEvent.change(speedInput, { target: { value: '2.25' } });
    expect(onLiveSpeed).toHaveBeenCalledWith(2.25);
    fireEvent.blur(speedInput);
    expect(onQueue).toHaveBeenCalledWith(expect.objectContaining({ kind: 'set_generator_field', name: 'playbackSpeed', real: 2.25 }));
  });

  it('lets users add variables and events in Symbol Browser', () => {
    const onQueue = vi.fn();
    render(<BgsSymbolBrowser model={modelWithBrokenState} onQueueEdit={onQueue} disabled={false} />);

    fireEvent.change(screen.getByLabelText('Add variable name'), { target: { value: 'BlendAlpha' } });
    const addButtons = screen.getAllByRole('button', { name: /Add/i });
    fireEvent.click(addButtons[0]);
    expect(onQueue).toHaveBeenCalledWith({ kind: 'add_variable', name: 'BlendAlpha', flags: 4 });

    fireEvent.click(screen.getByLabelText('Delete variable 0'));
    expect(onQueue).toHaveBeenCalledWith({ kind: 'remove_variable', index: 0 });
    fireEvent.click(screen.getByLabelText('Delete event 0'));
    expect(onQueue).toHaveBeenCalledWith({ kind: 'remove_event', index: 0 });
  });

  it('does not carry a rename draft onto the symbol that took its index after a delete, and clears it on blur', () => {
    const onQueue = vi.fn();
    const threeVars: HkxAuthoringModel = {
      ...modelWithBrokenState,
      variables: [{ name: 'VarA', type: 4 }, { name: 'VarB', type: 4 }, { name: 'VarC', type: 4 }],
    };
    const { rerender } = render(<BgsSymbolBrowser model={threeVars} onQueueEdit={onQueue} disabled={false} />);

    fireEvent.change(screen.getByLabelText('Variable 1 name'), { target: { value: 'Typed' } });
    rerender(<BgsSymbolBrowser model={{ ...threeVars, variables: [threeVars.variables[0], threeVars.variables[2]] }} onQueueEdit={onQueue} disabled={false} />);

    const moved = screen.getByLabelText('Variable 1 name') as HTMLInputElement;
    expect(moved.value).toBe('VarC');
    fireEvent.blur(moved);
    expect(onQueue).not.toHaveBeenCalled();

    fireEvent.change(moved, { target: { value: 'Renamed' } });
    fireEvent.blur(moved);
    expect(onQueue).toHaveBeenCalledTimes(1);
    expect(onQueue).toHaveBeenCalledWith({ kind: 'rename_variable', index: 1, name: 'Renamed' });
    expect((screen.getByLabelText('Variable 1 name') as HTMLInputElement).value).toBe('VarC');
  });

  it('creates a new clip node and wires it from the selected state machine', () => {
    const onQueue = vi.fn();
    render(
      <BgsGraphStudio
        behaviorPath="C:\\TestBehavior.hkx"
        onChangeBehaviorPath={vi.fn()}
        onBrowseBehavior={vi.fn()}
        onOpenBehavior={vi.fn()}
        model={modelWithBrokenState}
        validation={modelWithBrokenState.validation}
        edits={[]}
        onQueueEdit={onQueue}
        onDiscardEdits={vi.fn()}
        onSaveEdits={vi.fn()}
        busy={false}
        disabled={false}
        notice=""
        error=""
      />,
    );

    fireEvent.click(screen.getByRole('button', { name: /Create Node/i }));
    fireEvent.change(screen.getByLabelText('New node name'), { target: { value: 'SprintClip' } });
    fireEvent.change(screen.getByLabelText('New clip animation path'), { target: { value: 'Animations\\Sprint.hkx' } });
    fireEvent.click(screen.getByRole('button', { name: /Create & Connect/i }));

    expect(onQueue).toHaveBeenCalledWith({
      kind: 'add_clip',
      name: 'SprintClip',
      secondary_name: 'Animations\\Sprint.hkx',
      flags: 1,
      real: 1,
    });
    expect(onQueue).toHaveBeenCalledWith({
      kind: 'add_state',
      state_machine: 0,
      name: 'SprintClip',
      value: 2,
      node: 2,
    });
  });

  it('still saves when the generator-less state was already in the loaded file', () => {
    const props = renderStudio({ baseModel: modelWithBrokenState, edits: [{ kind: 'add_event', name: 'NewEvt' }] });

    expect(screen.getByText(/They are in the file already, so saving is allowed/i)).toBeTruthy();
    const saveBtn = screen.getByRole('button', { name: /Save \(1\)/i }) as HTMLButtonElement;
    expect(saveBtn.disabled).toBe(false);
    fireEvent.click(saveBtn);
    expect(props.onSaveEdits).toHaveBeenCalledWith('C:\\TestBehavior.hkx', true);
  });

  it('blocks saving when the edits left a state without a generator the file had', () => {
    renderStudio({ baseModel: repairedModel, edits: [{ kind: 'add_event', name: 'NewEvt' }] });

    expect(screen.getByText(/Saving is blocked/i)).toBeTruthy();
    expect((screen.getByRole('button', { name: /Save \(1\)/i }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('shows the errors the loaded file already has without blocking the save', () => {
    renderStudio({
      model: repairedModel,
      baseModel: repairedModel,
      validation: { errors: 2, warnings: 0, issue_total: 2, issues: [] },
      edits: [{ kind: 'add_event', name: 'NewEvt' }],
    });

    expect(screen.getByText('2 existing validation error(s)')).toBeTruthy();
    expect((screen.getByRole('button', { name: /Save \(1\)/i }) as HTMLButtonElement).disabled).toBe(false);
  });

  it('queues a state when an output port is dropped on another node', () => {
    const props = renderStudio();

    fireEvent.mouseDown(screen.getAllByTitle('Drag to another node to connect')[0]);
    fireEvent.mouseUp(screen.getByTitle('IdleClip').parentElement as HTMLElement);

    expect(props.onQueueEdit).toHaveBeenCalledWith({ kind: 'add_state', state_machine: 0, name: 'IdleClip', value: 2, node: 1 });
  });

  it('queues a blend child at weight 0.5 when an output port of a blender is dropped on a node', () => {
    const blendModel: HkxAuthoringModel = {
      ...modelWithBrokenState,
      nodes: [
        { name: 'MoveBlend', class_name: 'hkbBlenderGenerator', kind: 2 },
        { name: 'IdleClip', class_name: 'hkbClipGenerator', kind: 3 },
      ],
      state_machines: [],
      states: [],
      blenders: [{ node: 0, first_child: 0, child_count: 0, blend_parameter: 0 }],
      validation: { errors: 0, warnings: 0, issue_total: 0, issues: [] },
    };
    const props = renderStudio({ model: blendModel, validation: blendModel.validation });

    fireEvent.mouseDown(screen.getAllByTitle('Drag to another node to connect')[0]);
    fireEvent.mouseUp(screen.getByTitle('IdleClip').parentElement as HTMLElement);

    expect(props.onQueueEdit).toHaveBeenCalledTimes(1);
    expect(props.onQueueEdit).toHaveBeenCalledWith({ kind: 'add_blend_child', index: 0, node: 1, real: 0.5 });
  });

  it('queues a selector child when an output port of a manual selector is dropped on a node', () => {
    const selectorModel: HkxAuthoringModel = {
      ...modelWithBrokenState,
      nodes: [
        { name: 'PickOne', class_name: 'hkbManualSelectorGenerator', kind: 4 },
        { name: 'IdleClip', class_name: 'hkbClipGenerator', kind: 3 },
      ],
      state_machines: [],
      states: [],
      validation: { errors: 0, warnings: 0, issue_total: 0, issues: [] },
    };
    const props = renderStudio({ model: selectorModel, validation: selectorModel.validation });

    fireEvent.mouseDown(screen.getAllByTitle('Drag to another node to connect')[0]);
    fireEvent.mouseUp(screen.getByTitle('IdleClip').parentElement as HTMLElement);

    expect(props.onQueueEdit).toHaveBeenCalledTimes(1);
    expect(props.onQueueEdit).toHaveBeenCalledWith({ kind: 'add_selector_child', node: 0, value: 1 });
  });

  it('ignores a drop on the node the drag started from', () => {
    const props = renderStudio();

    fireEvent.mouseDown(screen.getAllByTitle('Drag to another node to connect')[0]);
    fireEvent.mouseUp(screen.getByTitle('RootSM').parentElement as HTMLElement);
    fireEvent.mouseUp(screen.getByTitle('IdleClip').parentElement as HTMLElement);

    expect(props.onQueueEdit).not.toHaveBeenCalled();
  });

  it('commits clip inspector fields on blur and rejects a number that is not finite', () => {
    const props = renderStudio();

    fireEvent.click(screen.getByTitle('IdleClip').parentElement as HTMLElement);
    const animation = screen.getByLabelText('Clip animationName');
    fireEvent.change(animation, { target: { value: 'Animations\\Run.hkx' } });
    fireEvent.blur(animation);
    expect(props.onQueueEdit).toHaveBeenCalledWith({ kind: 'set_clip_animation', index: 0, name: 'Animations\\Run.hkx' });

    const speed = screen.getByLabelText('Clip playbackSpeed');
    fireEvent.change(speed, { target: { value: 'fast' } });
    fireEvent.blur(speed);
    expect(screen.getByText(/playbackSpeed: "fast" is not a valid finite number/)).toBeTruthy();
    expect(props.onQueueEdit).toHaveBeenCalledTimes(1);

    fireEvent.change(speed, { target: { value: '2' } });
    fireEvent.blur(speed);
    expect(props.onQueueEdit).toHaveBeenLastCalledWith(expect.objectContaining({ kind: 'set_generator_field', name: 'playbackSpeed', real: 2 }));
  });
});

describe('resolveClipAnimationPath', () => {
  it('names a picked animation file relative to the project root of the open behavior', () => {
    const behavior = 'C:\\Data\\Meshes\\Actors\\Raider\\Behaviors\\Root.hkx';
    expect(clipAnimationNameFor(behavior, 'C:\\Data\\Meshes\\Actors\\Raider\\Animations\\Run.hkx')).toBe('Animations\\Run.hkx');
    expect(clipAnimationNameFor(behavior, 'D:\\cache\\meshes\\actors\\raider\\Animations\\Run.hkx')).toBe('Animations\\Run.hkx');
    expect(clipAnimationNameFor(behavior, 'C:\\Data\\Meshes\\Actors\\Other\\Animations\\Run.hkx')).toBeNull();
    expect(clipAnimationNameFor('', 'C:\\Data\\Meshes\\Actors\\Raider\\Animations\\Run.hkx')).toBeNull();
  });

  it('creates a clip for the animation picked in the browser', () => {
    const onQueue = vi.fn();
    renderStudio({
      behaviorPath: 'C:\\Data\\Meshes\\Actors\\Other\\Behaviors\\Typed.hkx',
      loadedBehaviorPath: 'C:\\Data\\Meshes\\Actors\\Raider\\Behaviors\\Root.hkx',
      pickedAnimation: 'C:\\Data\\Meshes\\Actors\\Raider\\Animations\\Run.hkx',
      model: repairedModel,
      onQueueEdit: onQueue,
    });
    fireEvent.click(screen.getByRole('button', { name: /Create Node/i }));
    expect((screen.getByLabelText('New clip animation path') as HTMLInputElement).value).toBe('Animations\\Run.hkx');
    fireEvent.click(screen.getByText('Use picked clip'));
    expect((screen.getByLabelText('New node name') as HTMLInputElement).value).toBe('Run');
    fireEvent.click(screen.getByRole('button', { name: /Create & Connect/i }));
    expect(onQueue).toHaveBeenCalledWith({ kind: 'add_clip', name: 'Run', secondary_name: 'Animations\\Run.hkx', flags: 1, real: 1 });
  });

  it('saves in place over the loaded file, not the path typed in the open bar', () => {
    const props = renderStudio({
      behaviorPath: 'C:\\Other.hkx',
      loadedBehaviorPath: 'C:\\TestBehavior.hkx',
      baseModel: modelWithBrokenState,
      edits: [{ kind: 'add_event', name: 'NewEvt' }],
    });
    fireEvent.click(screen.getByRole('button', { name: /Save \(1\)/i }));
    expect(props.onSaveEdits).toHaveBeenCalledWith('C:\\TestBehavior.hkx', true);
  });

  it('holds Create until the picked clip can be named against the animation root', () => {
    renderStudio({ model: repairedModel, pickedAnimation: 'C:\\Data\\Run.hkx', animationRoot: null });
    fireEvent.click(screen.getByRole('button', { name: /Create Node/i }));
    fireEvent.change(screen.getByLabelText('New node name'), { target: { value: 'Run' } });
    const create = screen.getByRole('button', { name: /Create & Connect/i }) as HTMLButtonElement;
    expect(create.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('New clip animation path'), { target: { value: 'Animations\\Run.hkx' } });
    expect(create.disabled).toBe(false);
  });

  it('keeps the typed clip path while a save would reject the new node', () => {
    const onQueue = vi.fn();
    renderStudio({ model: repairedModel, busy: true, onQueueEdit: onQueue });
    fireEvent.click(screen.getByRole('button', { name: /Create Node/i }));
    fireEvent.change(screen.getByLabelText('New node name'), { target: { value: 'Sprint' } });
    fireEvent.change(screen.getByLabelText('New clip animation path'), { target: { value: 'Animations\\Sprint.hkx' } });
    fireEvent.click(screen.getByRole('button', { name: /Create & Connect/i }));
    expect(onQueue).not.toHaveBeenCalled();
    expect((screen.getByLabelText('New clip animation path') as HTMLInputElement).value).toBe('Animations\\Sprint.hkx');
  });

  it('names and resolves a clip under the animation root the project declares', async () => {
    const behavior = 'C:\\Data\\Meshes\\Actors\\Raider\\Behaviors\\Root.hkx';
    const chain = vi.fn(async () => JSON.stringify({
      animation_root: 'meshes/actors/raider/anims', links: [], animations: [], problems: [], warnings: [], notes: [],
    }));
    vi.stubGlobal('chrome', { webview: { hostObjects: { hkx: { ProjectChain: chain } } } });
    const { result } = renderHook(() => useBgsAnimationRoot(behavior, 'C:\\Data', ''));
    await waitFor(() => expect(result.current).toBe('meshes/actors/raider/anims'));
    expect(chain).toHaveBeenCalledWith('Meshes/Actors/Raider/Behaviors/Root.hkx', 'C:\\Data', '', '');
    vi.unstubAllGlobals();

    const root = result.current ?? '';
    expect(clipAnimationNameFor(behavior, 'C:\\Data\\Meshes\\Actors\\Raider\\Anims\\A.hkx', root)).toBe('A.hkx');
    expect(clipAnimationNameFor(behavior, 'C:\\Data\\Meshes\\Actors\\Raider\\Animations\\A.hkx', root)).toBeNull();
    expect(resolveClipAnimationPath(behavior, 'A.hkx', root)).toBe('C:\\Data\\Meshes\\Actors\\Raider\\anims\\A.hkx');
  });

  it('joins a relative animation under the project root, not the behavior folder', () => {
    expect(resolveClipAnimationPath('C:\\Data\\Meshes\\Actors\\Raider\\Behaviors\\Root.hkx', 'Animations\\Idle.hkx'))
      .toBe('C:\\Data\\Meshes\\Actors\\Raider\\Animations\\Idle.hkx');
    expect(resolveClipAnimationPath('/data/meshes/actors/raider/characters/root.hkx', 'Animations/Idle.hkx'))
      .toBe('/data/meshes/actors/raider/Animations/Idle.hkx');
  });

  it('joins a backslash clip name onto a slash-separated behavior path with slashes', () => {
    expect(resolveClipAnimationPath('/data/meshes/actors/raider/behaviors/root.hkx', 'Animations\\Idle.hkx'))
      .toBe('/data/meshes/actors/raider/Animations/Idle.hkx');
  });

  it('names a clip picked from an archive by its asset path, not its extracted file', () => {
    const scratch = 'C:\\Temp\\FO4RE_Hkx\\0a1b2c.hkx';
    rememberExtracted({ path: scratch, extracted: true, asset: 'meshes/actors/raider/animations/run.hkx' });
    const onQueue = vi.fn();
    renderStudio({
      loadedBehaviorPath: 'C:\\Data\\Meshes\\Actors\\Raider\\Behaviors\\Root.hkx',
      pickedAnimation: scratch,
      model: repairedModel,
      onQueueEdit: onQueue,
    });
    fireEvent.click(screen.getByRole('button', { name: /Create Node/i }));
    expect((screen.getByLabelText('New clip animation path') as HTMLInputElement).value).toBe('animations\\run.hkx');
    fireEvent.click(screen.getByText('Use picked clip'));
    fireEvent.click(screen.getByRole('button', { name: /Create & Connect/i }));
    expect(onQueue).toHaveBeenCalledWith({ kind: 'add_clip', name: 'run', secondary_name: 'animations\\run.hkx', flags: 1, real: 1 });
  });

  it('keeps the folder of a behavior that is not in a project subfolder and leaves an absolute animation alone', () => {
    expect(resolveClipAnimationPath('C:\\mods\\Root.hkx', 'Animations\\Idle.hkx')).toBe('C:\\mods\\Animations\\Idle.hkx');
    expect(resolveClipAnimationPath('C:\\mods\\Behaviors\\Root.hkx', 'D:\\x\\Idle.hkx')).toBe('D:\\x\\Idle.hkx');
  });
});
