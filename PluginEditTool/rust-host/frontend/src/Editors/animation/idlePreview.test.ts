import { act, cleanup, fireEvent, render, renderHook, screen, waitFor } from '@testing-library/react';
import { createElement } from 'react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxAuthoringModel } from '../../panels/hkx/behavior/behaviorAuthoringClient';
import IdlePreview from './IdlePreviewPanel';
import { OPEN_HKX_CLIP_EVENT, behaviorClipEntry, clipForEvent, meshesEntry, raceForAsset, useHkxClipRequests } from './idlePreview';

const extract = vi.hoisted(() => vi.fn());
vi.mock('../../core/backend', () => ({
  getBackend: () => ({ GetRaceSkeletons: async () => JSON.stringify({ races: [{ formKey: 'R', editorId: 'HumanRace', male: 'meshes/s.hkx', female: null }] }) }),
  getHkx: () => ({}),
}));
vi.mock('../../panels/hkx/animation/hkxAnimationIndexClient', () => ({ extractAnimationAsset: extract }));
vi.mock('../../panels/hkx/behavior/behaviorAuthoringClient', () => ({ readBehaviorAuthoring: async () => model({}) }));

function model(parts: Partial<HkxAuthoringModel>): HkxAuthoringModel {
  return {
    graph_name: 'Root', root_node: 0, events: [], variables: [], nodes: [], state_machines: [], states: [], transitions: [],
    clips: [], blenders: [], blend_children: [], edges: [], bindings: [],
    validation: { errors: 0, warnings: 0, issue_total: 0, issues: [] },
    ...parts,
  };
}

const machine = (node: number, start: number) => ({
  node, start_state_id: start, start_state_mode: 0, change_event_id: -1, first_state: 0, state_count: 0, first_wildcard: 0, wildcard_count: 0,
});
const state = (machineIndex: number, id: number, generator: number) => ({
  state_machine: machineIndex, name: `s${id}`, state_id: id, generator_node: generator, first_transition: 0, transition_count: 0,
});
const interval = { enter_event_id: -1, exit_event_id: -1, enter_time: 0, exit_time: 0 };
const transition = (machineIndex: number, event: number, to: number) => ({
  index: 0, state_machine: machineIndex, state: -1, event_id: event, to_state_id: to, from_nested_state_id: 0, to_nested_state_id: 0,
  priority: 0, flags: 0, trigger_interval: interval, initiate_interval: interval, effect_node: -1, condition_kind: '', condition: '', condition_class: '',
});
const clip = (node: number, animation: string) => ({ node, animation, mode: 0 });

describe('idle preview clip lookup', () => {
  it('follows the event to its state and down through a blender and a nested machine to the first clip', () => {
    const graph = model({
      events: [{ name: 'idleStop', flags: 0 }, { name: 'IdleSmoke', flags: 0 }],
      state_machines: [machine(0, 1), machine(5, 8)],
      states: [state(0, 1, 9), state(0, 2, 3), state(1, 7, 7), state(1, 8, 6)],
      transitions: [transition(0, 0, 1), transition(0, 1, 2)],
      blenders: [{ node: 3, first_child: 0, child_count: 1, blend_parameter: 0 }],
      blend_children: [{ blender: 0, generator_node: 5, weight: 1 }],
      clips: [clip(9, 'Animations\\Stand.hkx'), clip(7, 'Animations\\SmokeLoop.hkx'), clip(6, 'Animations\\SmokeEnter.hkx')],
    });
    expect(clipForEvent(graph, 'idlesmoke')).toBe('Animations\\SmokeEnter.hkx');
    expect(clipForEvent(graph, 'idleStop')).toBe('Animations\\Stand.hkx');
  });

  it('walks plain parent edges and stops on a loop instead of spinning', () => {
    const graph = model({
      events: [{ name: 'Wave', flags: 0 }],
      state_machines: [machine(0, 1)],
      states: [state(0, 1, 2)],
      transitions: [transition(0, 0, 1)],
      edges: [{ parent: 2, child: 3, role: 0, slot: 0, weight: 1 }, { parent: 3, child: 2, role: 0, slot: 0, weight: 1 }],
    });
    expect(clipForEvent(graph, 'Wave')).toBeNull();
    graph.edges.push({ parent: 3, child: 4, role: 0, slot: 1, weight: 1 });
    graph.clips.push(clip(4, 'Animations\\Wave.hkx'));
    expect(clipForEvent(graph, 'Wave')).toBe('Animations\\Wave.hkx');
  });

  it('gives no clip for an event the graph does not know or a blank event', () => {
    const graph = model({ events: [{ name: 'Wave', flags: 0 }], clips: [clip(0, 'Animations\\Wave.hkx')] });
    expect(clipForEvent(graph, 'Dance')).toBeNull();
    expect(clipForEvent(graph, '  ')).toBeNull();
    expect(clipForEvent(graph, 'Wave')).toBeNull();
  });

  it('turns record paths into archive entries under meshes', () => {
    expect(meshesEntry('Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx')).toBe('meshes/actors/character/behaviors/raiderrootbehavior.hkx');
    expect(meshesEntry('\\Meshes\\Actors\\Dog\\Idle.hkx')).toBe('meshes/actors/dog/idle.hkx');
    expect(meshesEntry('  ')).toBe('');
    expect(behaviorClipEntry('meshes/actors/character/behaviors/raiderrootbehavior.hkx', 'Animations\\Smoke.hkx'))
      .toBe('meshes/actors/character/animations/smoke.hkx');
  });
});

describe('raceForAsset', () => {
  const race = (editorId: string, male: string) => ({ formKey: editorId, editorId, male, female: null });
  const dog = race('DogRace', 'meshes/actors/dog/skeleton.hkx');
  const ghoul = race('GhoulRace', 'meshes/actors/character/skeleton.hkx');
  const human = race('HumanRace', 'meshes/actors/character/skeleton.hkx');

  it('prefers HumanRace among races sharing the actor folder, and when no folder matches', () => {
    expect(raceForAsset([dog, ghoul, human], 'Actors/Character/Behaviors/Root.hkx')).toBe(human);
    expect(raceForAsset([dog, ghoul, human], '')).toBe(human);
    expect(raceForAsset([dog, ghoul], '')).toBe(dog);
  });
});

describe('useHkxClipRequests', () => {
  const send = (detail: unknown) => act(() => { window.dispatchEvent(new CustomEvent(OPEN_HKX_CLIP_EVENT, { detail })); });

  // Detects: the request number restarting after the panel clears it, which made a second preview look already handled.
  it('numbers a request made after a clear higher than the one before it', () => {
    const onRequest = vi.fn();
    const { result } = renderHook(() => useHkxClipRequests(onRequest));
    send({ skeleton: 'a.hkx', animation: 'idle.hkx' });
    expect(result.current[0]?.n).toBe(1);
    act(() => result.current[1]());
    expect(result.current[0]).toBeNull();
    send({ skeleton: 'a.hkx', animation: 'idle.hkx' });
    expect(result.current[0]?.n).toBe(2);
    expect(onRequest).toHaveBeenCalledTimes(2);
  });

  it('ignores a request without a skeleton or animation', () => {
    const onRequest = vi.fn();
    const { result } = renderHook(() => useHkxClipRequests(onRequest));
    send({ skeleton: 'a.hkx' });
    expect(result.current[0]).toBeNull();
    expect(onRequest).not.toHaveBeenCalled();
  });
});

describe('IdlePreview after the idle changes', () => {
  afterEach(cleanup);
  const props = (animationFile: string, behaviorGraph = '', animationEvent = '') => ({ behaviorGraph, animationEvent, animationFile });
  const press = async () => {
    const button = screen.getByRole('button', { name: 'Preview on skeleton' });
    await waitFor(() => expect((button as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(button);
  };

  // Detects: the no-clip alert of one idle staying under the next idle picked.
  it('drops the error of the idle that was shown before', async () => {
    extract.mockResolvedValue({ path: 'graph.hkx' });
    const view = render(createElement(IdlePreview, props('', 'b.hkx', 'ev')));
    await press();
    await screen.findByRole('alert');
    view.rerender(createElement(IdlePreview, props('', 'c.hkx', 'ev')));
    expect(screen.queryByRole('alert')).toBeNull();
  });

  // Detects: a preview still running for the last idle opening its clip after another idle is picked.
  it('opens no clip for a preview that finishes after another idle is shown', async () => {
    const pending: Array<(file: { path: string }) => void> = [];
    extract.mockImplementation(() => new Promise(resolve => { pending.push(resolve); }));
    const opened = vi.fn();
    window.addEventListener(OPEN_HKX_CLIP_EVENT, opened);
    const view = render(createElement(IdlePreview, props('a.hkx')));
    await press();
    await waitFor(() => expect(pending).toHaveLength(2));
    view.rerender(createElement(IdlePreview, props('b.hkx')));
    await act(async () => { pending.forEach(resolve => resolve({ path: 'x.hkx' })); });
    window.removeEventListener(OPEN_HKX_CLIP_EVENT, opened);
    expect(opened).not.toHaveBeenCalled();
  });
});
