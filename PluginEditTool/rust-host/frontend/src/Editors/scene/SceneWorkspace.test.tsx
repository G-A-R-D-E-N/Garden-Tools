import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import WritableScope from '../WritableScope';
import SceneWorkspace, { SceneTimeline, AddMenu } from './SceneWorkspace';
import {
  parseScene, NO_FILTER, filterActions, outline, questAliasNames, sanitizeFilter, sceneCrumbs, sceneTabItems,
  tabForSelection, sceneChanges, UnrevertableChange,
} from './sceneModel';
import type { Backend } from '../../core/backend';

describe('SceneWorkspace', () => {
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  type Row = Record<string, unknown>;
  interface FakeScene { formKey: string; editorId: string; flags: number; parentQuest: null; phases: Row[]; actors: Row[]; actions: Row[] }

  const phase = (index: number, name: string, extra: Row = {}): Row => ({
    index, name, editorWidth: 0, flags: 0, questStageOnStart: 0, questStageOnCompletion: 0,
    startConditions: [], completionConditions: [], ...extra,
  });

  const sceneFixture = (): FakeScene => ({
    formKey: '000800:Patch.esp',
    editorId: 'TestScene',
    flags: 0,
    parentQuest: null,
    phases: [phase(0, 'Walk'), phase(1, 'Talk')],
    actors: [
      { index: 0, alias: 3, flags: 0, behaviorFlags: 0 },
      { index: 1, alias: 5, flags: 0, behaviorFlags: 0 },
    ],
    actions: [
      { index: 0, type: 0, name: 'Greeting', actorAlias: 3, startPhase: 0, endPhase: 1, flags: 0, payload: {} },
      { index: 1, type: 0, name: 'Reply', actorAlias: 3, startPhase: 1, endPhase: 1, flags: 0, payload: {} },
    ],
  });

  function fakeBackend(initial: FakeScene, editable = '["Patch.esp"]') {
    const scene = structuredClone(initial);
    const backend = {
      GetScene: vi.fn(async () => JSON.stringify(scene)),
      GetEditablePlugins: vi.fn(async () => editable),
      SetScenePhase: vi.fn(async (_plugin: string, _scene: string, index: number, spec: Row) => {
        Object.assign(scene.phases[index], spec);
        return 'ok';
      }),
      SetSceneAction: vi.fn(async (_plugin: string, _scene: string, index: number, spec: Row) => {
        Object.assign(scene.actions[index], spec);
        return 'ok';
      }),
    };
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend } } });
    return backend;
  }

  function gameFileScene() {
    return (
      <WritableScope plugin="Patch.esp" formKey="000800:Patch.esp">
        <SceneWorkspace sceneKey="000800:Patch.esp" plugin="Patch.esp" onPickScene={() => {}} />
      </WritableScope>
    );
  }

  it('Detects: a game-file scene shows the read-only banner, disables the phase form, and keeps phase cards and tabs enabled', async () => {
    fakeBackend(sceneFixture(), '["Other.esp"]');
    render(gameFileScene());
    expect(await screen.findByText(/Patch\.esp is a game file and cannot be changed/)).toBeTruthy();
    fireEvent.click(await screen.findByRole('tab', { name: /Phases/ }));
    const walk = await screen.findByRole('button', { name: 'Walk' });
    expect(walk.matches(':disabled')).toBe(false);
    fireEvent.click(walk);
    expect((screen.getByLabelText('Name') as HTMLInputElement).matches(':disabled')).toBe(true);
    expect((screen.getByRole('button', { name: 'Apply phase changes' }) as HTMLButtonElement).matches(':disabled')).toBe(true);
    expect(screen.getByRole('tab', { name: /Actions/ }).matches(':disabled')).toBe(false);
  });

  it('Detects: on a game-file scene the Add menu items are aria-disabled and choosing Add phase reloads and writes nothing', async () => {
    const backend = fakeBackend(sceneFixture(), '["Other.esp"]');
    render(gameFileScene());
    await screen.findByText(/is a game file and cannot be changed/);
    fireEvent.click(await screen.findByRole('button', { name: 'Add' }));
    const addPhase = screen.getByRole('menuitem', { name: 'Add phase' });
    expect(addPhase.getAttribute('aria-disabled')).toBe('true');
    const reads = backend.GetScene.mock.calls.length;
    fireEvent.click(addPhase);
    expect(backend.GetScene.mock.calls.length).toBe(reads);
    expect(screen.getByRole('menu', { name: 'Add to scene' })).toBeTruthy();
  });

  it('Detects: a used actor cannot be removed until its actions are re-pointed', async () => {
    const backend = fakeBackend(sceneFixture());
    render(<SceneWorkspace sceneKey="000800:Patch.esp" plugin="Patch.esp" onPickScene={() => {}} />);
    fireEvent.click(await screen.findByRole('tab', { name: /Actors/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Alias 3' }));
    expect(screen.getByText(/2 actions use this actor/)).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Remove actor' }) as HTMLButtonElement).disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: 'Re-point 2 actions' }));
    await waitFor(() => expect(backend.SetSceneAction).toHaveBeenCalledTimes(2));
    expect(backend.SetSceneAction).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 0, { actorAlias: 5 });
    await waitFor(() => expect((screen.getByRole('button', { name: 'Remove actor' }) as HTMLButtonElement).disabled).toBe(false));
  });

  it('Detects: unreadable conditions show a warning and no condition count', async () => {
    fakeBackend({ ...sceneFixture(), phases: [phase(0, 'Walk', { startConditionsUnreadable: true, startConditions: undefined }), phase(1, 'Talk')] });
    render(<SceneWorkspace sceneKey="000800:Patch.esp" plugin="Patch.esp" onPickScene={() => {}} />);
    fireEvent.click(await screen.findByRole('tab', { name: /Phases/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Walk' }));
    expect(screen.getByText('These conditions could not be read; saving here will not change them')).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Edit start conditions' }) as HTMLButtonElement).disabled).toBe(true);
    expect(within(screen.getByRole('region', { name: 'Phases' })).getAllByText('0 conditions')).toHaveLength(1);
  });

  it('Detects: Undo of a removed phase writes its conditions back with their preserved bytes', async () => {
    const rows = '[{"function":"GetStage","_native":{"ctda":[1],"cis1":null,"cis2":null}}]';
    const calls: string[] = [];
    const record = (name: string, result = 'ok') => vi.fn(async () => { calls.push(name); return result; });
    const backend = {
      GetConditionsAt: record('read', rows),
      RemoveScenePhase: record('remove'),
      AddScenePhase: record('add'),
      SetScenePhase: record('set'),
      SetConditionsAt: record('write'),
    };
    const change = sceneChanges(backend as unknown as Backend, 'Patch.esp', '000800:Patch.esp')
      .removePhase({ index: 1, name: 'Talk', completionConditions: [{ function: 'GetStage', operator: '==' }] });
    await change.apply();
    await change.revert();
    expect(calls).toEqual(['read', 'remove', 'add', 'set', 'write']);
    expect(backend.SetConditionsAt).toHaveBeenCalledWith(
      'Patch.esp', '000800:Patch.esp', 'Phases[1].Completion Conditions', rows);
  });

  it('Detects: an applied phase rename is restored by Undo', async () => {
    const backend = fakeBackend(sceneFixture());
    render(<SceneWorkspace sceneKey="000800:Patch.esp" plugin="Patch.esp" onPickScene={() => {}} />);
    fireEvent.click(await screen.findByRole('tab', { name: /Phases/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Walk' }));
    fireEvent.change(screen.getByLabelText('Name'), { target: { value: 'Walk again' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply phase changes' }));
    await screen.findByRole('button', { name: 'Walk again' });
    expect(backend.SetScenePhase).toHaveBeenLastCalledWith('Patch.esp', '000800:Patch.esp', 0, { name: 'Walk again' });

    fireEvent.click(screen.getByRole('button', { name: 'Undo' }));
    await screen.findByRole('button', { name: 'Walk' });
    expect(backend.SetScenePhase).toHaveBeenLastCalledWith('Patch.esp', '000800:Patch.esp', 0, { name: 'Walk' });
  });
});

describe('SceneTabs', () => {
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  type Row = Record<string, unknown>;
  interface FakeScene { formKey: string; editorId: string; flags: number; parentQuest: null; phases: Row[]; actors: Row[]; actions: Row[] }

  const phase = (index: number, name: string): Row => ({
    index, name, editorWidth: 0, flags: 0, questStageOnStart: 0, questStageOnCompletion: 0,
    startConditions: [], completionConditions: [],
  });

  const sceneFixture = (): FakeScene => ({
    formKey: '000800:Patch.esp',
    editorId: 'TestScene',
    flags: 0,
    parentQuest: null,
    phases: [phase(0, 'Walk'), phase(1, 'Talk')],
    actors: [
      { index: 0, alias: 3, flags: 0, behaviorFlags: 0 },
      { index: 1, alias: 5, flags: 0, behaviorFlags: 0 },
    ],
    actions: [
      { index: 0, type: 0, name: 'Greeting', actorAlias: 3, startPhase: 0, endPhase: 1, flags: 0, payload: {} },
      { index: 1, type: 0, name: 'Reply', actorAlias: 5, startPhase: 1, endPhase: 1, flags: 0, payload: { topic: '000900:Patch.esp' } },
    ],
  });

  function fakeBackend(initial: FakeScene) {
    const scene = structuredClone(initial);
    const reindex = (rows: Row[]) => rows.forEach((row, index) => { row.index = index; });
    const backend = {
      GetScene: vi.fn(async () => JSON.stringify(scene)),
      AddScenePhase: vi.fn(async (_plugin: string, _scene: string, index: number) => {
        scene.phases.splice(index, 0, phase(index, ''));
        reindex(scene.phases);
        return 'ok';
      }),
      SetSceneFragmentCode: vi.fn(async (_plugin: string, _scene: string, at: number, end: number, script: string) => {
        const name = at < 0 ? (end ? 'Fragment_End' : 'Fragment_Begin')
          : `Fragment_Phase_${String(at + 1).padStart(2, '0')}_${end ? 'End' : 'Begin'}`;
        const owner: Row = at < 0 ? scene as unknown as Row : scene.phases[at];
        const key = at < 0 ? (end ? 'endFragment' : 'beginFragment') : (end ? 'completionFragment' : 'startFragment');
        owner[key] = { script, function: name };
        return 'ok';
      }),
      AddSceneActor: vi.fn(async (_plugin: string, _scene: string, index: number) => {
        scene.actors.splice(index, 0, { index, alias: -1, flags: 0, behaviorFlags: 0 });
        reindex(scene.actors);
        return 'ok';
      }),
      AddSceneAction: vi.fn(async (_plugin: string, _scene: string, index: number, type: number) => {
        scene.actions.splice(index, 0, {
          index, type, name: '', actorAlias: -1, flags: 0, startPhase: 0, endPhase: 0, payload: {},
        });
        reindex(scene.actions);
        return 'ok';
      }),
      SetSceneAction: vi.fn(async (_plugin: string, _scene: string, index: number, spec: Row) => {
        Object.assign(scene.actions[index], spec);
        return 'ok';
      }),
    };
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend } } });
    return backend;
  }

  const renderScene = () => render(<SceneWorkspace sceneKey="000800:Patch.esp" plugin="Patch.esp" onPickScene={() => {}} />);

  it('Detects: only the active tab panel shows its content', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    expect(await screen.findByRole('region', { name: 'Overview' })).toBeTruthy();
    fireEvent.click(screen.getByRole('tab', { name: /Settings/ }));
    expect(await screen.findByRole('region', { name: 'Scene settings' })).toBeTruthy();
    expect(screen.queryByRole('region', { name: 'Overview' })).toBeNull();
    expect(screen.queryByRole('button', { name: 'Walk' })).toBeNull();
    expect(screen.getByRole('button', { name: 'Add' })).toBeTruthy();
  });

  it('Detects: the Settings tab groups scene flags under headings', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('tab', { name: /Settings/ }));
    for (const heading of ['Quest', 'Timing', 'Behaviour', 'Flags']) {
      expect(await screen.findByRole('heading', { name: heading, level: 5 })).toBeTruthy();
    }
  });

  it('Detects: the Fragments tab writes phase completion code to the chosen phase and lists the new binding', async () => {
    const backend = fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('tab', { name: /Fragments/ }));
    expect(await screen.findByText('No script fragment is attached to this scene or its phases.')).toBeTruthy();
    expect((screen.getByLabelText('Fragment script name') as HTMLInputElement).value).toBe('SF_000800');
    expect(screen.getByText('This adds Fragment_Begin to the scene.')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('Fragment'), { target: { value: '1:1' } });
    expect(screen.getByText('This adds Fragment_Phase_02_End to the scene.')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('Fragment output folder'), { target: { value: 'C:/Out' } });
    fireEvent.change(screen.getByLabelText('Fragment imports folder'), { target: { value: 'C:/Src' } });
    fireEvent.change(screen.getByLabelText('Fragment code'), { target: { value: 'kmyQuest.SetStage(20)' } });
    fireEvent.change(screen.getByLabelText('Fragment kmyQuest type'), { target: { value: ' MQ101Script ' } });
    fireEvent.click(screen.getByRole('button', { name: 'Write fragment' }));
    await waitFor(() => expect(backend.SetSceneFragmentCode).toHaveBeenCalledWith(
      'Patch.esp', '000800:Patch.esp', 1, 1, 'SF_000800', 'C:/Out', 'C:/Src', 'kmyQuest.SetStage(20)', 'MQ101Script'));
    expect(await screen.findByText('Wrote Fragment_Phase_02_End in script SF_000800. Save the plugin to keep the change.')).toBeTruthy();
    expect(await screen.findByText('Phase 2: Talk, completion: SF_000800 · Fragment_Phase_02_End')).toBeTruthy();
    expect(screen.getByText('This replaces Fragment_Phase_02_End in SF_000800.')).toBeTruthy();
  });

  it('Detects: an overview outline row opens the Actions tab with that action selected', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('button', { name: /Reply/ }));
    expect(await screen.findByRole('region', { name: 'Reply' })).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Greeting' })).toBeTruthy();
    expect(screen.getByRole('navigation', { name: 'Breadcrumb' }).textContent).toBe('Scene › Phase 2: Talk › Action 2 (Reply)');
  });

  it('Detects: an overview phase row opens the Phases tab with that phase selected', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('button', { name: /Talk/ }));
    expect(await screen.findByRole('region', { name: 'Phase 2' })).toBeTruthy();
    expect(screen.getByRole('navigation', { name: 'Breadcrumb' }).textContent).toBe('Scene › Phase 2: Talk');
  });

  it('Detects: the Add menu adds a phase through the same backend call and selects it', async () => {
    const backend = fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('button', { name: 'Add' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Add phase' }));
    await waitFor(() => expect(backend.AddScenePhase).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 2));
    expect(await screen.findByRole('region', { name: 'Phase 3' })).toBeTruthy();
    expect(screen.queryByRole('menu')).toBeNull();
  });

  it('Detects: the Add menu adds an action of the chosen type through the same backend calls', async () => {
    const backend = fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('button', { name: 'Add' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Add action' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Timer' }));
    await waitFor(() => expect(backend.AddSceneAction).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 2, 2));
    expect(backend.SetSceneAction).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 2, {
      name: 'Timer', actorAlias: 3, startPhase: 0, endPhase: 0,
    });
    expect(await screen.findByRole('region', { name: 'Timer' })).toBeTruthy();
  });

  it('Detects: the Add menu adds an actor and can be dismissed with Escape', async () => {
    const backend = fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('button', { name: 'Add' }));
    expect(screen.getByRole('menu')).toBeTruthy();
    fireEvent.keyDown(document, { key: 'Escape' });
    expect(screen.queryByRole('menu')).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Add' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Add actor' }));
    await waitFor(() => expect(backend.AddSceneActor).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 2));
    expect(await screen.findByRole('region', { name: 'No alias set' })).toBeTruthy();
  });

  it('Detects: an outline row moves focus onto the tab it opens, so Ctrl+Z still reaches the section', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('button', { name: /Reply/ }));
    await screen.findByRole('region', { name: 'Reply' });
    expect(document.activeElement).toBe(screen.getByRole('tab', { name: /Actions/ }));
  });

  it('Detects: the Actions filters narrow the list by phase and by actor', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('tab', { name: /Actions/ }));
    expect(await screen.findByRole('button', { name: 'Greeting' })).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Reply' })).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Phase'), { target: { value: '0' } });
    expect(screen.queryByRole('button', { name: 'Reply' })).toBeNull();
    expect(screen.getByRole('button', { name: 'Greeting' })).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Phase'), { target: { value: '' } });
    fireEvent.change(screen.getByLabelText('Actor'), { target: { value: '5' } });
    expect(screen.queryByRole('button', { name: 'Greeting' })).toBeNull();
    expect(screen.getByRole('button', { name: 'Reply' })).toBeTruthy();
  });

  it('Detects: a newly added action hidden by the actor filter is reported as hidden', async () => {
    fakeBackend(sceneFixture());
    renderScene();
    fireEvent.click(await screen.findByRole('tab', { name: /Actions/ }));
    fireEvent.change(await screen.findByLabelText('Actor'), { target: { value: '5' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Add action' }));
    fireEvent.click(screen.getByRole('menuitem', { name: 'Timer' }));
    expect(await screen.findByText('2 hidden by the filter')).toBeTruthy();
  });
});

describe('SceneTimeline', () => {
  afterEach(cleanup);

  const scene = parseScene({
    formKey: '000800:Patch.esp',
    phases: [{ index: 0, name: 'Walk' }, { index: 1, name: 'Talk' }, { index: 2, name: 'Leave' }],
    actors: [{ index: 0, alias: 3, flags: 0, behaviorFlags: 0 }],
    actions: [
      { index: 0, type: 0, name: 'Greeting', actorAlias: 3, startPhase: 1, endPhase: 2, payload: {} },
      { index: 1, type: 2, actorAlias: 9, startPhase: 0, endPhase: 9, payload: {} },
    ],
  });

  it('Detects: a block sits in its actor row across the phase columns it spans', () => {
    render(<SceneTimeline scene={scene} selection={null} onSelect={() => {}} />);
    const row = screen.getByRole('row', { name: 'Alias 3' });
    const block = within(row).getByRole('button', { name: 'Dialogue: Greeting, phases 2 to 3' });
    expect(block.style.gridColumn).toBe('3 / 5');
  });

  it('Detects: an action whose actor has no row is drawn in the No actor row, clamped to the last phase', () => {
    render(<SceneTimeline scene={scene} selection={null} onSelect={() => {}} />);
    const row = screen.getByRole('row', { name: 'No actor' });
    const block = within(row).getByRole('button', { name: 'Timer: Timer, phases 1 to 3' });
    expect(block.style.gridColumn).toBe('2 / 5');
  });
});

describe('AddMenu', () => {
  afterEach(() => { cleanup(); });

  const handlers = () => ({ onAddPhase: vi.fn(), onAddActor: vi.fn(), onAddAction: vi.fn() });

  const renderMenu = (phaseCount = 2) => {
    const fns = handlers();
    render(<AddMenu phaseCount={phaseCount} {...fns} />);
    return fns;
  };

  const trigger = () => screen.getByRole('button', { name: 'Add' });
  const item = (name: string | RegExp) => screen.getByRole('menuitem', { name });

  function openMenu() {
    fireEvent.click(trigger());
    return screen.getByRole('menu');
  }

  it('Detects: opening the Add menu focuses its first item', () => {
    renderMenu();
    openMenu();
    expect(document.activeElement).toBe(item('Add phase'));
  });

  it('Detects: arrow, Home and End keys move focus through the top-level items and wrap around', () => {
    renderMenu();
    openMenu();
    fireEvent.keyDown(item('Add phase'), { key: 'ArrowDown' });
    expect(document.activeElement).toBe(item('Add actor'));
    fireEvent.keyDown(item('Add actor'), { key: 'ArrowDown' });
    expect(document.activeElement).toBe(item(/^Add action/));
    fireEvent.keyDown(item(/^Add action/), { key: 'ArrowDown' });
    expect(document.activeElement).toBe(item('Add phase'));
    fireEvent.keyDown(item('Add phase'), { key: 'ArrowUp' });
    expect(document.activeElement).toBe(item(/^Add action/));
    fireEvent.keyDown(item(/^Add action/), { key: 'Home' });
    expect(document.activeElement).toBe(item('Add phase'));
    fireEvent.keyDown(item('Add phase'), { key: 'End' });
    expect(document.activeElement).toBe(item(/^Add action/));
  });

  it('Detects: only the focused top-level item is reachable by Tab (roving tabindex)', () => {
    renderMenu();
    openMenu();
    expect(item('Add phase').tabIndex).toBe(0);
    expect(item('Add actor').tabIndex).toBe(-1);
    fireEvent.keyDown(item('Add phase'), { key: 'ArrowDown' });
    expect(item('Add actor').tabIndex).toBe(0);
    expect(item('Add phase').tabIndex).toBe(-1);
  });

  it('Detects: ArrowRight opens the action type submenu and focuses its first type', () => {
    renderMenu();
    openMenu();
    fireEvent.keyDown(item('Add phase'), { key: 'ArrowDown' });
    fireEvent.keyDown(item('Add actor'), { key: 'ArrowDown' });
    fireEvent.keyDown(item(/^Add action/), { key: 'ArrowRight' });
    expect(screen.getByRole('group', { name: 'Action type' })).toBeTruthy();
    expect(document.activeElement).toBe(item('Dialogue'));
  });

  it('Detects: ArrowLeft in the submenu closes it and returns focus to Add action', () => {
    renderMenu();
    openMenu();
    fireEvent.keyDown(item('Add phase'), { key: 'ArrowDown' });
    fireEvent.keyDown(item('Add actor'), { key: 'ArrowDown' });
    fireEvent.keyDown(item(/^Add action/), { key: 'ArrowRight' });
    fireEvent.keyDown(item('Dialogue'), { key: 'ArrowLeft' });
    expect(screen.queryByRole('group', { name: 'Action type' })).toBeNull();
    expect(screen.getByRole('menu')).toBeTruthy();
    expect(document.activeElement).toBe(item(/^Add action/));
  });

  it('Detects: Escape closes the submenu first, then the menu, and refocuses the trigger', () => {
    renderMenu();
    openMenu();
    fireEvent.keyDown(item('Add phase'), { key: 'ArrowDown' });
    fireEvent.keyDown(item('Add actor'), { key: 'ArrowDown' });
    fireEvent.keyDown(item(/^Add action/), { key: 'ArrowRight' });
    fireEvent.keyDown(item('Dialogue'), { key: 'Escape' });
    expect(screen.queryByRole('group', { name: 'Action type' })).toBeNull();
    expect(screen.getByRole('menu')).toBeTruthy();
    expect(document.activeElement).toBe(item(/^Add action/));
    fireEvent.keyDown(item(/^Add action/), { key: 'Escape' });
    expect(screen.queryByRole('menu')).toBeNull();
    expect(document.activeElement).toBe(trigger());
  });

  it('Detects: moving focus outside the Add menu closes it', () => {
    renderMenu();
    openMenu();
    fireEvent.focusOut(item('Add phase'), { relatedTarget: document.body });
    expect(screen.queryByRole('menu')).toBeNull();
  });

  it('Detects: focus moving to another item inside the Add menu keeps it open', () => {
    renderMenu();
    openMenu();
    fireEvent.focusOut(item('Add phase'), { relatedTarget: item('Add actor') });
    expect(screen.getByRole('menu')).toBeTruthy();
  });

  it('Detects: Add action is aria-disabled with a visible reason when the scene has no phase, and does not open the submenu', () => {
    renderMenu(0);
    openMenu();
    const addAction = item(/^Add action/);
    expect(addAction.getAttribute('aria-disabled')).toBe('true');
    expect(addAction.textContent).toContain('Add a phase first');
    fireEvent.click(addAction);
    expect(screen.queryByRole('group', { name: 'Action type' })).toBeNull();
  });

  it('Detects: adding a phase calls the handler once and refocuses the trigger', () => {
    const fns = renderMenu();
    openMenu();
    fireEvent.click(item('Add phase'));
    expect(fns.onAddPhase).toHaveBeenCalledTimes(1);
    expect(screen.queryByRole('menu')).toBeNull();
    expect(document.activeElement).toBe(trigger());
  });
});

describe('sceneTabModel', () => {
  const scene = parseScene({
    formKey: '000800:Patch.esp',
    phases: [{ index: 0, name: 'Walk' }, { index: 1, name: 'Talk' }, { index: 2, name: 'Leave' }],
    actors: [{ index: 0, alias: 3, flags: 0, behaviorFlags: 0 }],
    actions: [
      { index: 0, type: 0, name: 'Greeting', actorAlias: 3, startPhase: 1, endPhase: 2, payload: { topic: '000900:Patch.esp' } },
      { index: 1, type: 2, actorAlias: 9, startPhase: 0, endPhase: 9, payload: {} },
      { index: 2, type: 0, name: 'Lost', actorAlias: 3, startPhase: 7, endPhase: 8, payload: {} },
    ],
  });

  it('Detects: an action passes the phase filter when its column span covers the phase, and the actor filter matches its alias', () => {
    expect(filterActions(scene, { phase: 0, actor: null }).map(action => action.index)).toEqual([1]);
    expect(filterActions(scene, { phase: 2, actor: null }).map(action => action.index)).toEqual([0, 1, 2]);
    expect(filterActions(scene, { phase: null, actor: 3 }).map(action => action.index)).toEqual([0, 2]);
    expect(filterActions(scene, { phase: 2, actor: 9 }).map(action => action.index)).toEqual([1]);
    expect(filterActions(scene, NO_FILTER)).toHaveLength(3);
  });

  it('Detects: the outline puts each action under its first phase, clamped to the last phase, and adds no loose group when every action has a phase', () => {
    const groups = outline(scene);
    expect(groups.map(group => group.phase?.index ?? 'loose')).toEqual([0, 1, 2]);
    expect(groups[0].actions.map(action => action.index)).toEqual([1]);
    expect(groups[1].actions.map(action => action.index)).toEqual([0]);
    expect(groups[2].actions.map(action => action.index)).toEqual([2]);
  });

  it('Detects: the outline keeps actions in a loose group only when the scene has no phases', () => {
    const phaseless = parseScene({ formKey: '000800:Patch.esp', phases: [], actions: [
      { index: 0, type: 0, name: 'Lone', actorAlias: 3, startPhase: 0, endPhase: 0, payload: {} },
    ] });
    const groups = outline(phaseless);
    expect(groups.map(group => group.phase)).toEqual([null]);
    expect(groups[0].actions.map(action => action.index)).toEqual([0]);
  });

  it('Detects: the tab items carry counts and a problem badge only where the scene has a problem', () => {
    const items = sceneTabItems(scene);
    expect(items.map(item => item.id)).toEqual(['overview', 'timeline', 'phases', 'actors', 'actions', 'fragments', 'settings']);
    expect(items.find(item => item.id === 'phases')).toMatchObject({ count: 3 });
    expect(items.find(item => item.id === 'actions')).toMatchObject({ count: 3 });
    expect(items.some(item => item.badge === 'problem')).toBe(false);
    const unreadable = parseScene({ ...scene, phases: [{ index: 0, name: 'Walk', startConditionsUnreadable: true }] });
    expect(sceneTabItems(unreadable).find(item => item.id === 'phases')).toMatchObject({ badge: 'problem' });
  });

  it('Detects: the breadcrumb names the selected phase, actor or action, and falls back to the tab name', () => {
    const names = new Map<number, string>([[3, 'Courier']]);
    expect(sceneCrumbs(scene, null, 'actions', names)).toEqual(['Scene', 'Actions']);
    expect(sceneCrumbs(scene, { kind: 'phase', index: 1 }, 'phases', names)).toEqual(['Scene', 'Phase 2: Talk']);
    expect(sceneCrumbs(scene, { kind: 'actor', index: 0 }, 'actors', names)).toEqual(['Scene', 'Actors', 'Alias 3 · Courier']);
    expect(sceneCrumbs(scene, { kind: 'action', index: 0 }, 'actions', names))
      .toEqual(['Scene', 'Phase 2: Talk', 'Action 1 (Greeting)']);
    expect(sceneCrumbs(scene, { kind: 'action', index: 9 }, 'actions', names)).toEqual(['Scene', 'Actions']);
  });

  it('Detects: the breadcrumb shows the selection only on the tab that edits it, and names the clamped first phase of an action', () => {
    const names = new Map<number, string>();
    expect(sceneCrumbs(scene, { kind: 'phase', index: 1 }, 'overview', names)).toEqual(['Scene', 'Overview']);
    expect(sceneCrumbs(scene, { kind: 'action', index: 0 }, 'timeline', names)).toEqual(['Scene', 'Timeline']);
    expect(sceneCrumbs(scene, { kind: 'action', index: 2 }, 'actions', names))
      .toEqual(['Scene', 'Phase 3: Leave', 'Action 3 (Lost)']);
  });

  it('Detects: a selection opens the tab that edits that kind of item', () => {
    expect(tabForSelection({ kind: 'phase', index: 0 })).toBe('phases');
    expect(tabForSelection({ kind: 'actor', index: 0 })).toBe('actors');
    expect(tabForSelection({ kind: 'action', index: 0 })).toBe('actions');
  });

  it('Detects: a filter on a removed phase or a missing actor is cleared, and a live one is kept', () => {
    expect(sanitizeFilter(scene, { phase: 7, actor: 4 })).toEqual({ phase: null, actor: null });
    expect(sanitizeFilter(scene, { phase: 2, actor: 3 })).toEqual({ phase: 2, actor: 3 });
    expect(sanitizeFilter(scene, NO_FILTER)).toEqual(NO_FILTER);
  });

  it('Detects: quest alias names are read by alias id and an unnamed alias is left out', () => {
    const names = questAliasNames({
      aliases: [
        { id: 3, kind: 'reference', name: 'Courier' },
        { id: 4, kind: 'reference', name: '' },
      ],
    });
    expect(names.get(3)).toBe('Courier');
    expect(names.has(4)).toBe(false);
    expect(questAliasNames('{"aliases":[]}').size).toBe(0);
  });
});

describe('removePhase undo', () => {
  it('sends no empty condition lists and is not retried once the phase is back', async () => {
    const backend = {
      AddScenePhase: vi.fn(async () => 'ok'),
      SetScenePhase: vi.fn(async () => { throw new Error('write failed'); }),
    };
    const change = sceneChanges(backend as unknown as Backend, 'Patch.esp', '000800:Patch.esp')
      .removePhase({ index: 0, name: 'Walk', startConditions: [], completionConditions: [] });
    await expect(change.revert()).rejects.toBeInstanceOf(UnrevertableChange);
    expect(backend.SetScenePhase).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', 0, { name: 'Walk' });
  });

  it('Detects: a refused phase field does not stop the saved conditions being written back', async () => {
    const backend = {
      GetConditionsAt: vi.fn(async () => JSON.stringify([{ function: 'GetStage' }])),
      RemoveScenePhase: vi.fn(async () => 'ok'),
      AddScenePhase: vi.fn(async () => 'ok'),
      SetScenePhase: vi.fn(async () => { throw new Error('write failed'); }),
      SetConditionsAt: vi.fn(async () => 'ok'),
    };
    const change = sceneChanges(backend as unknown as Backend, 'Patch.esp', '000800:Patch.esp')
      .removePhase({ index: 0, name: 'Walk', startConditions: [], completionConditions: [{}] } as never);
    await change.apply();
    await expect(change.revert()).rejects.toBeInstanceOf(UnrevertableChange);
    expect(backend.SetConditionsAt).toHaveBeenCalled();
  });
});
