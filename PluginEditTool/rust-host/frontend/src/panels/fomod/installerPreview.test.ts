import { describe, expect, it } from 'vitest';
import type { FomodDependency, FomodGroup, FomodModuleConfig, FomodPlugin, FomodStep } from '../../core/hosts/fomod';
import { emptyConfig, emptyFile, emptyGroup, emptyPlugin, emptyStep } from './fomodModel';
import {
  choose,
  contextFromPlugins,
  evalDependency,
  initialState,
  installPlan,
  resolveType,
  walkInstaller,
  type InstallerState,
} from './installerPreview';

const none = contextFromPlugins([]);
const flagIs = (name: string, value: string): FomodDependency => ({ kind: 'flag', name, value, op: 'And', children: [] });

function plugin(name: string, type = 'Optional', source = '', flags: [string, string][] = []): FomodPlugin {
  const base = emptyPlugin(name);
  base.typeDescriptor.type = type;
  base.flags = flags.map(([flag, value]) => ({ name: flag, value }));
  if (source) base.files = [{ ...emptyFile(), source }];
  return base;
}

function group(name: string, type: string, plugins: FomodPlugin[]): FomodGroup {
  return { ...emptyGroup(name), type, plugins };
}

function step(name: string, groups: FomodGroup[], visible: FomodDependency | null = null): FomodStep {
  return { ...emptyStep(name), groups, visible };
}

function config(steps: FomodStep[]): FomodModuleConfig {
  return { ...emptyConfig('Test'), steps };
}

const selectedNames = (c: FomodModuleConfig, state = initialState(c, none), ctx = none) =>
  walkInstaller(c, state, ctx).steps.flatMap(s => s.groups.flatMap(g => g.options.filter(o => o.selected).map(o => o.plugin.name)));

describe('installer preview groups', () => {
  it('preselects the first usable option of an exactly-one group and keeps one choice', () => {
    const c = config([step('Pick', [group('G', 'SelectExactlyOne', [plugin('A'), plugin('B')])])]);
    let state = initialState(c, none);
    expect(selectedNames(c, state)).toEqual(['A']);
    state = choose(c, state, none, 0, 0, 1, true);
    expect(selectedNames(c, state)).toEqual(['B']);
    expect(walkInstaller(c, state, none).steps[0].valid).toBe(true);
  });

  it('prefers a Recommended option over the first one for defaults', () => {
    const c = config([step('Pick', [group('G', 'SelectExactlyOne', [plugin('A'), plugin('B', 'Recommended')])])]);
    expect(selectedNames(c)).toEqual(['B']);
  });

  it('reports an at-least-one group with nothing selected and clears it once an option is ticked', () => {
    const c = config([step('Pick', [group('G', 'SelectAtLeastOne', [plugin('A'), plugin('B')])])]);
    let state: InstallerState = { chosen: {}, seen: { 0: true } };
    const first = walkInstaller(c, state, none).steps[0];
    expect(first.valid).toBe(false);
    expect(first.groups[0].problem).toMatch(/at least one/i);
    state = choose(c, state, none, 0, 0, 1, true);
    expect(walkInstaller(c, state, none).steps[0].valid).toBe(true);
  });

  it('flags an at-most-one group with two forced options', () => {
    const c = config([step('Pick', [group('G', 'SelectAtMostOne', [plugin('A', 'Required'), plugin('B', 'Required')])])]);
    expect(walkInstaller(c, initialState(c, none), none).steps[0].valid).toBe(false);
  });

  it('selects and locks every option of a select-all group', () => {
    const c = config([step('All', [group('G', 'SelectAll', [plugin('A'), plugin('B')])])]);
    const options = walkInstaller(c, initialState(c, none), none).steps[0].groups[0].options;
    expect(options.every(option => option.selected && option.locked)).toBe(true);
  });

  it('never selects a NotUsable option even when the state says it is chosen', () => {
    const c = config([step('Pick', [group('G', 'SelectAny', [plugin('A', 'NotUsable')])])]);
    const state = { chosen: { '0.0.0': true }, seen: { 0: true as const } };
    expect(selectedNames(c, state)).toEqual([]);
  });

  it('keeps Required options selected and lets select-any groups take several', () => {
    const c = config([step('Pick', [group('G', 'SelectAny', [plugin('A', 'Required'), plugin('B'), plugin('C')])])]);
    let state = initialState(c, none);
    state = choose(c, state, none, 0, 0, 1, true);
    state = choose(c, state, none, 0, 0, 2, true);
    expect(selectedNames(c, state)).toEqual(['A', 'B', 'C']);
  });

  it('sorts options and steps by name for Ascending and Descending orders', () => {
    const g = group('G', 'SelectAny', [plugin('b'), plugin('C'), plugin('a')]);
    g.order = 'Ascending';
    const c = config([step('z', [g]), step('A', [])]);
    c.stepOrder = 'Descending';
    const view = walkInstaller(c, initialState(c, none), none);
    expect(view.steps.map(s => s.name)).toEqual(['z', 'A']);
    expect(view.steps[0].groups[0].options.map(o => o.plugin.name)).toEqual(['a', 'b', 'C']);
  });
});

describe('installer preview flags and visibility', () => {
  const build = () => config([
    step('Base', [group('G', 'SelectExactlyOne', [plugin('Full', 'Optional', '', [['mode', 'full']]), plugin('Lite', 'Optional', '', [['mode', 'lite']])])]),
    step('Extras', [group('E', 'SelectAny', [plugin('Extra')])], flagIs('mode', 'full')),
  ]);

  it('shows a conditional step only after the flag that unlocks it is set', () => {
    const c = build();
    let state = initialState(c, none);
    expect(walkInstaller(c, state, none).steps.map(s => s.name)).toEqual(['Base', 'Extras']);
    state = choose(c, state, none, 0, 0, 1, true);
    expect(walkInstaller(c, state, none).steps.map(s => s.name)).toEqual(['Base']);
    state = choose(c, state, none, 0, 0, 0, true);
    expect(walkInstaller(c, state, none).steps.map(s => s.name)).toEqual(['Base', 'Extras']);
  });

  it('ignores flags from options of a step that is hidden', () => {
    const c = config([
      step('Hidden', [group('G', 'SelectAll', [plugin('X', 'Optional', '', [['seen', '1']])])], flagIs('never', '1')),
      step('Next', [group('G', 'SelectAny', [plugin('Y')])], flagIs('seen', '1')),
    ]);
    expect(walkInstaller(c, initialState(c, none), none).steps).toEqual([]);
  });

  it('gives defaults to a step that becomes visible later', () => {
    const c = build();
    c.steps[1].groups[0].type = 'SelectExactlyOne';
    c.steps[0].groups[0].plugins[1].typeDescriptor.type = 'Recommended';
    let state = initialState(c, none);
    expect(selectedNames(c, state)).toEqual(['Lite']);
    state = choose(c, state, none, 0, 0, 0, true);
    expect(selectedNames(c, state)).toEqual(['Full', 'Extra']);
  });
});

describe('dependencies and dynamic types', () => {
  const dynamic = (): FomodPlugin => {
    const p = plugin('Patch');
    p.typeDescriptor = {
      dynamic: true,
      type: 'Optional',
      defaultType: 'NotUsable',
      patterns: [{ when: { kind: 'file', name: 'Base.esp', value: 'Active', op: 'And', children: [] }, type: 'Recommended' }],
    };
    return p;
  };

  it('resolves a dynamic type from plugin state and falls back to the default', () => {
    expect(resolveType(dynamic(), {}, contextFromPlugins(['base.ESP']))).toBe('Recommended');
    expect(resolveType(dynamic(), {}, none)).toBe('NotUsable');
  });

  it('treats a missing plugin as Missing and honours Or groups', () => {
    const missing: FomodDependency = { kind: 'file', name: 'Gone.esp', value: 'Missing', op: 'And', children: [] };
    const group: FomodDependency = {
      kind: 'group', name: '', value: '', op: 'Or', children: [flagIs('a', '1'), missing],
    };
    expect(evalDependency(missing, {}, none)).toBe(true);
    expect(evalDependency(group, {}, none)).toBe(true);
    expect(evalDependency({ ...group, op: 'And' }, {}, none)).toBe(false);
  });

  it('uses the dynamic default recommendation to preselect', () => {
    const c = config([step('Pick', [group('G', 'SelectAny', [dynamic()])])]);
    const withBase = contextFromPlugins(['Base.esp']);
    expect(selectedNames(c, initialState(c, withBase), withBase)).toEqual(['Patch']);
    expect(selectedNames(c, initialState(c, none))).toEqual([]);
  });
});

describe('install plan', () => {
  it('lists required files, selected option files and conditional installs ordered by priority', () => {
    const c = config([step('Pick', [group('G', 'SelectExactlyOne', [
      plugin('A', 'Optional', 'a.esp', [['pickA', 'yes']]),
      plugin('B', 'Optional', 'b.esp'),
    ])])]);
    c.requiredFiles = [{ ...emptyFile(), source: 'core.esp', destination: 'Core.esp', hasDestination: true }];
    c.conditionalInstalls = [{
      when: flagIs('pickA', 'yes'),
      files: [{ ...emptyFile(true), source: 'extras', priority: 5 }],
    }];
    const state = initialState(c, none);
    expect(installPlan(c, state, none).map(e => [e.source, e.destination])).toEqual([
      ['core.esp', 'Core.esp'],
      ['a.esp', 'a.esp'],
      ['extras', 'extras'],
    ]);
    const swapped = choose(c, state, none, 0, 0, 1, true);
    expect(installPlan(c, swapped, none).map(e => e.source)).toEqual(['core.esp', 'b.esp']);
  });
});
