import type { FomodDependency, FomodFileItem, FomodGroup, FomodModuleConfig, FomodPlugin } from '../../core/hosts/fomod';

export type PreviewContext = { pluginStates: Record<string, string> };

export type InstallerState = { chosen: Record<string, boolean>; seen: Record<number, true> };

export type PreviewOption = {
  index: number;
  plugin: FomodPlugin;
  type: string;
  selected: boolean;
  locked: boolean;
};

export type PreviewGroup = { index: number; group: FomodGroup; options: PreviewOption[]; problem: string | null };

export type PreviewStep = { index: number; name: string; groups: PreviewGroup[]; valid: boolean };

export type PreviewResult = { steps: PreviewStep[]; flags: Record<string, string> };

export type InstallEntry = { source: string; destination: string; folder: boolean; priority: number; origin: string };

export const contextFromPlugins = (activePlugins: string[]): PreviewContext => ({
  pluginStates: Object.fromEntries(activePlugins.map(name => [name.trim().toLowerCase(), 'Active'])),
});

const key = (step: number, group: number, plugin: number) => `${step}.${group}.${plugin}`;

export function evalDependency(dep: FomodDependency, flags: Record<string, string>, ctx: PreviewContext): boolean {
  switch (dep.kind) {
    case 'file':
      return (ctx.pluginStates[dep.name.trim().toLowerCase()] ?? 'Missing') === dep.value;
    case 'flag':
      return flags[dep.name] === dep.value;
    case 'group':
      if (dep.children.length === 0) return true;
      return dep.op === 'Or'
        ? dep.children.some(child => evalDependency(child, flags, ctx))
        : dep.children.every(child => evalDependency(child, flags, ctx));
    default:
      return true;
  }
}

export function resolveType(plugin: FomodPlugin, flags: Record<string, string>, ctx: PreviewContext): string {
  const descriptor = plugin.typeDescriptor;
  if (!descriptor.dynamic) return descriptor.type || 'Optional';
  for (const pattern of descriptor.patterns) {
    if (evalDependency(pattern.when, flags, ctx)) return pattern.type || 'Optional';
  }
  return descriptor.defaultType || 'Optional';
}

function ordered<T extends { name: string }>(items: T[], order: string): number[] {
  const indices = items.map((_, i) => i);
  if (order === 'Ascending' || order === 'Descending') {
    const sign = order === 'Ascending' ? 1 : -1;
    indices.sort((a, b) => sign * items[a].name.localeCompare(items[b].name, undefined, { sensitivity: 'base' }));
  }
  return indices;
}

function groupProblem(type: string, options: PreviewOption[]): string | null {
  const picked = options.filter(option => option.selected).length;
  if (type === 'SelectExactlyOne' && picked !== 1) return 'Choose exactly one option.';
  if (type === 'SelectAtLeastOne' && picked < 1) return 'Choose at least one option.';
  if (type === 'SelectAtMostOne' && picked > 1) return 'Choose at most one option.';
  return null;
}

function resolveGroup(config: FomodModuleConfig, stepIndex: number, groupIndex: number, state: InstallerState,
  flags: Record<string, string>, ctx: PreviewContext): PreviewGroup {
  const group = config.steps[stepIndex].groups[groupIndex];
  const options = ordered(group.plugins, group.order).map((pluginIndex): PreviewOption => {
    const plugin = group.plugins[pluginIndex];
    const type = resolveType(plugin, flags, ctx);
    const forced = type === 'Required' || group.type === 'SelectAll';
    const blocked = type === 'NotUsable';
    const chosen = state.chosen[key(stepIndex, groupIndex, pluginIndex)] === true;
    return { index: pluginIndex, plugin, type, locked: forced || blocked, selected: forced || (!blocked && chosen) };
  });
  return { index: groupIndex, group, options, problem: groupProblem(group.type, options) };
}

export function walkInstaller(config: FomodModuleConfig, state: InstallerState, ctx: PreviewContext): PreviewResult {
  const flags: Record<string, string> = {};
  const steps: PreviewStep[] = [];
  for (const stepIndex of ordered(config.steps, config.stepOrder)) {
    const step = config.steps[stepIndex];
    if (step.visible && !evalDependency(step.visible, flags, ctx)) continue;
    const groups = ordered(step.groups, step.order).map(groupIndex =>
      resolveGroup(config, stepIndex, groupIndex, state, flags, ctx));
    for (const group of groups) {
      for (const option of group.options) {
        if (!option.selected) continue;
        for (const flag of option.plugin.flags) flags[flag.name] = flag.value;
      }
    }
    steps.push({ index: stepIndex, name: step.name, groups, valid: groups.every(group => group.problem === null) });
  }
  return { steps, flags };
}

function applyDefaults(stepIndex: number, chosen: Record<string, boolean>, view: PreviewStep): void {
  for (const group of view.groups) {
    const single = group.group.type === 'SelectExactlyOne' || group.group.type === 'SelectAtMostOne';
    const usable = group.options.filter(option => !option.locked);
    const recommended = usable.filter(option => option.type === 'Recommended');
    let picks = single ? recommended.slice(0, 1) : recommended;
    const needsOne = group.group.type === 'SelectExactlyOne' || group.group.type === 'SelectAtLeastOne';
    const alreadySelected = group.options.some(option => option.selected);
    if (picks.length === 0 && needsOne && !alreadySelected) picks = usable.slice(0, 1);
    for (const option of picks) chosen[key(stepIndex, group.index, option.index)] = true;
  }
}

export function reconcile(config: FomodModuleConfig, state: InstallerState, ctx: PreviewContext): InstallerState {
  const next: InstallerState = { chosen: { ...state.chosen }, seen: { ...state.seen } };
  for (const stepIndex of ordered(config.steps, config.stepOrder)) {
    if (next.seen[stepIndex]) continue;
    const view = walkInstaller(config, next, ctx).steps.find(step => step.index === stepIndex);
    if (!view) continue;
    applyDefaults(stepIndex, next.chosen, view);
    next.seen[stepIndex] = true;
  }
  return next;
}

export function initialState(config: FomodModuleConfig, ctx: PreviewContext): InstallerState {
  return reconcile(config, { chosen: {}, seen: {} }, ctx);
}

export function choose(config: FomodModuleConfig, state: InstallerState, ctx: PreviewContext, stepIndex: number,
  groupIndex: number, pluginIndex: number, checked: boolean): InstallerState {
  const group = config.steps[stepIndex].groups[groupIndex];
  const chosen = { ...state.chosen };
  const single = group.type === 'SelectExactlyOne' || group.type === 'SelectAtMostOne';
  if (single) group.plugins.forEach((_, i) => { chosen[key(stepIndex, groupIndex, i)] = false; });
  chosen[key(stepIndex, groupIndex, pluginIndex)] = checked;
  return reconcile(config, { chosen, seen: state.seen }, ctx);
}

const entriesOf = (files: FomodFileItem[], origin: string): InstallEntry[] =>
  files.map(file => ({
    source: file.source,
    destination: file.hasDestination || file.destination ? file.destination : file.source,
    folder: file.folder,
    priority: file.priority,
    origin,
  }));

export function installPlan(config: FomodModuleConfig, state: InstallerState, ctx: PreviewContext): InstallEntry[] {
  const { steps, flags } = walkInstaller(config, state, ctx);
  const entries = entriesOf(config.requiredFiles, 'Required files');
  for (const step of steps) {
    for (const group of step.groups) {
      for (const option of group.options) {
        if (option.selected) entries.push(...entriesOf(option.plugin.files, `${step.name} / ${option.plugin.name}`));
      }
    }
  }
  for (const install of config.conditionalInstalls) {
    if (evalDependency(install.when, flags, ctx)) entries.push(...entriesOf(install.files, 'Conditional install'));
  }
  return entries
    .map((entry, order) => ({ entry, order }))
    .sort((a, b) => a.entry.priority - b.entry.priority || a.order - b.order)
    .map(item => item.entry);
}
