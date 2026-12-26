import type {
  FomodConditionalInstall, FomodDependency, FomodDocument, FomodFileItem, FomodGroup, FomodInfo, FomodModuleConfig,
  FomodPlugin, FomodStep,
} from '../../core/hosts/fomod';

export const GROUP_TYPES = ['SelectExactlyOne', 'SelectAtLeastOne', 'SelectAtMostOne', 'SelectAll', 'SelectAny'] as const;
export const PLUGIN_TYPES = ['Required', 'Recommended', 'Optional', 'CouldBeUsable', 'NotUsable'] as const;
export const ORDERS = ['Explicit', 'Ascending', 'Descending'] as const;

export const emptyDependency = (kind: FomodDependency['kind'] = 'flag'): FomodDependency => ({
  kind,
  name: '',
  value: kind === 'file' ? 'Active' : '',
  op: 'And',
  children: [],
});

export const emptyFile = (folder = false): FomodFileItem => ({
  folder, source: '', destination: '', hasDestination: false, alwaysInstall: false, installIfUsable: false, priority: 0,
});

export const emptyPlugin = (name = 'New option'): FomodPlugin => ({
  name,
  description: '',
  image: '',
  files: [],
  flags: [],
  typeDescriptor: { dynamic: false, type: 'Optional', defaultType: 'Optional', patterns: [] },
});

export const emptyGroup = (name = 'New group'): FomodGroup => ({ name, type: 'SelectAny', order: 'Explicit', plugins: [emptyPlugin()] });

export const emptyStep = (name = 'New step'): FomodStep => ({ name, visible: null, order: 'Explicit', groups: [emptyGroup()] });

export const emptyConditionalInstall = (): FomodConditionalInstall => ({ when: emptyDependency(), files: [] });

export const emptyInfo = (): FomodInfo => ({ name: '', author: '', version: '', website: '', description: '', groups: [] });

export const emptyConfig = (name = ''): FomodModuleConfig => ({
  moduleName: name,
  namePosition: '',
  nameColour: '',
  moduleImage: null,
  moduleDependencies: null,
  requiredFiles: [],
  stepOrder: 'Explicit',
  steps: [],
  conditionalInstalls: [],
});

export const withDefaults = (document: FomodDocument): FomodDocument => ({
  ...document,
  info: document.info ?? emptyInfo(),
  module: document.module ?? emptyConfig(),
});

export function moveItem<T>(items: T[], index: number, delta: number): T[] {
  const target = index + delta;
  if (target < 0 || target >= items.length) return items;
  const next = items.slice();
  [next[index], next[target]] = [next[target], next[index]];
  return next;
}

export const replaceAt = <T>(items: T[], index: number, value: T): T[] =>
  items.map((item, i) => (i === index ? value : item));

export const removeAt = <T>(items: T[], index: number): T[] => items.filter((_, i) => i !== index);

export type Sel =
  | { kind: 'info' }
  | { kind: 'module' }
  | { kind: 'conditional' }
  | { kind: 'preview' }
  | { kind: 'step'; s: number }
  | { kind: 'group'; s: number; g: number }
  | { kind: 'plugin'; s: number; g: number; p: number };

export function selectionFromPath(path: string): Sel {
  const match = /^module\.steps\[(\d+)\](?:\.groups\[(\d+)\](?:\.plugins\[(\d+)\])?)?/.exec(path);
  if (match) {
    const s = Number(match[1]);
    if (match[3] !== undefined) return { kind: 'plugin', s, g: Number(match[2]), p: Number(match[3]) };
    if (match[2] !== undefined) return { kind: 'group', s, g: Number(match[2]) };
    return { kind: 'step', s };
  }
  if (path.startsWith('module.conditionalInstalls')) return { kind: 'conditional' };
  if (path.startsWith('info')) return { kind: 'info' };
  return { kind: 'module' };
}

export function fomodEdits(edit: (fn: (current: FomodDocument) => FomodDocument) => void) {
  const editInfo = (fn: (info: FomodInfo) => FomodInfo) => edit(d => ({ ...d, info: fn(d.info as FomodInfo) }));
  const editModule = (fn: (m: FomodModuleConfig) => FomodModuleConfig) =>
    edit(d => ({ ...d, module: fn(d.module as FomodModuleConfig) }));
  const editStep = (s: number, fn: (step: FomodStep) => FomodStep) =>
    editModule(m => ({ ...m, steps: replaceAt(m.steps, s, fn(m.steps[s])) }));
  const editGroup = (s: number, g: number, fn: (group: FomodGroup) => FomodGroup) =>
    editStep(s, step => ({ ...step, groups: replaceAt(step.groups, g, fn(step.groups[g])) }));
  const editPlugin = (s: number, g: number, p: number, fn: (plugin: FomodPlugin) => FomodPlugin) =>
    editGroup(s, g, group => ({ ...group, plugins: replaceAt(group.plugins, p, fn(group.plugins[p])) }));
  return { editInfo, editModule, editStep, editGroup, editPlugin };
}

export type FomodEdits = ReturnType<typeof fomodEdits>;
