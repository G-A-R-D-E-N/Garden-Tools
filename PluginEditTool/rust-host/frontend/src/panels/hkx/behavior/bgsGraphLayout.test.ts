import { describe, expect, it } from 'vitest';
import type { HkxAuthoringModel } from './behaviorAuthoringClient';
import {
  classifyNodeFamily,
  computeBgsColumnLayout,
  findStatesWithoutGenerators,
  parseStrictNumber,
  previewClipPath,
  resolveClipAnimationPath,
} from './bgsGraphLayout';

function sampleModel(): HkxAuthoringModel {
  return {
    graph_name: 'RaiderRootBehavior',
    root_node: 0,
    events: [{ name: 'AttackStart', flags: 0 }],
    variables: [{ name: 'Speed', type: 4 }],
    nodes: [
      { name: 'RootSM', class_name: 'hkbStateMachine', kind: 1 },
      { name: 'LocomotionBlend', class_name: 'hkbBlenderGenerator', kind: 2 },
      { name: 'WalkClip', class_name: 'hkbClipGenerator', kind: 3 },
      { name: 'PoseMod', class_name: 'hkbFootIkModifier', kind: 0 },
    ],
    state_machines: [
      { node: 0, start_state_id: 0, start_state_mode: 0, change_event_id: -1, first_state: 0, state_count: 2, first_wildcard: 0, wildcard_count: 0 },
    ],
    states: [
      { state_machine: 0, name: 'Move', state_id: 0, generator_node: 1, first_transition: 0, transition_count: 0 },
      { state_machine: 0, name: 'BrokenEmptyState', state_id: 1, generator_node: -1, first_transition: 0, transition_count: 0 },
    ],
    transitions: [],
    clips: [{ node: 2, animation: 'Animations\\Walk.hkx', mode: 1, playback_speed: 1.25 }],
    blenders: [{ node: 1, first_child: 0, child_count: 1, blend_parameter: 0.5 }],
    blend_children: [{ blender: 0, generator_node: 2, weight: 1 }],
    edges: [{ parent: 2, child: 3, role: 1, slot: 0, weight: 1 }],
    bindings: [],
    validation: { errors: 0, warnings: 0, issue_total: 0, issues: [] },
  };
}

describe('BGS high-performance column layout and crash guards', () => {
  it('classifies Havok node families accurately', () => {
    expect(classifyNodeFamily('hkbStateMachine', 1)).toBe('stateMachine');
    expect(classifyNodeFamily('hkbBlenderGenerator', 2)).toBe('blender');
    expect(classifyNodeFamily('hkbClipGenerator', 3)).toBe('clip');
    expect(classifyNodeFamily('hkbManualSelectorGenerator', 0)).toBe('selector');
    expect(classifyNodeFamily('hkbLookAtModifier', 0)).toBe('modifier');
  });

  it('lays out nodes into BFS columns from root and detects states without generators', () => {
    const model = sampleModel();
    const layout = computeBgsColumnLayout(model);
    expect(layout.nodeByIndex.get(0)?.column).toBe(0);
    expect(layout.nodeByIndex.get(1)?.column).toBe(1);
    expect(layout.nodeByIndex.get(2)?.column).toBe(2);
    expect(layout.nodeByIndex.get(3)?.column).toBe(3);
    expect(layout.nodeByIndex.get(0)?.hasError).toBe(true);

    const badStates = findStatesWithoutGenerators(model);
    expect(badStates.map(s => s.name)).toEqual(['BrokenEmptyState']);
  });

  it('lays out a 4,000-node graph in milliseconds', () => {
    const count = 4000;
    const nodes = Array.from({ length: count }, (_, i) => ({
      name: `Node_${i}`,
      class_name: i % 3 === 0 ? 'hkbClipGenerator' : i % 3 === 1 ? 'hkbBlenderGenerator' : 'hkbStateMachine',
      kind: i % 3 === 0 ? 3 : i % 3 === 1 ? 2 : 1,
    }));
    const edges = Array.from({ length: count - 1 }, (_, i) => ({
      parent: Math.floor(i / 2),
      child: i + 1,
      role: 1,
      slot: i % 2,
      weight: 1,
    }));
    const big: HkxAuthoringModel = {
      ...sampleModel(),
      nodes,
      state_machines: [],
      states: [],
      blenders: [],
      blend_children: [],
      clips: [],
      edges,
    };
    const t0 = performance.now();
    const layout = computeBgsColumnLayout(big);
    const elapsedMs = performance.now() - t0;
    expect(layout.nodes.length).toBe(count);
    expect(layout.edges.length).toBe(count - 1);
    expect(elapsedMs).toBeLessThan(250);
  });

  it('refuses invalid numbers instead of coercing to zero', () => {
    expect(parseStrictNumber('1.5', false)).toEqual({ ok: true, value: 1.5 });
    expect(parseStrictNumber('2', true)).toEqual({ ok: true, value: 2 });
    expect(parseStrictNumber('', false).ok).toBe(false);
    expect(parseStrictNumber('abc', false).ok).toBe(false);
    expect(parseStrictNumber('NaN', false).ok).toBe(false);
    expect(parseStrictNumber('1.5', true).ok).toBe(false);
  });
});

it('keeps the behavior path spelling for the folders its animation root shares', () => {
  expect(resolveClipAnimationPath('/d/Meshes/Actors/Raider/Behaviors/r.hkx', 'Animations/A.hkx', 'meshes/actors/character'))
    .toBe('/d/Meshes/Actors/character/Animations/A.hkx');
});

it('holds a relative clip preview until the animation root lookup has answered', () => {
  const graph = '/d/Meshes/Actors/Raider/Behaviors/r.hkx';
  expect(previewClipPath(graph, 'Animations/A.hkx', null)).toBeNull();
  expect(previewClipPath(graph, '/abs/A.hkx', null)).toBe('/abs/A.hkx');
  expect(previewClipPath(graph, 'Animations/A.hkx', '')).toBe('/d/Meshes/Actors/Raider/Animations/A.hkx');
});
