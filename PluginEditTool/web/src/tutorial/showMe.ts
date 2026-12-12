import type { ShellTab } from '../Shell/TopBar';
import type { TourStep } from '../Shell/tourSteps';

export const SHOW_ME_PREFIX = 'show:';

interface ShowMeTarget {
  readonly tab: ShellTab;
  readonly anchor: string;
  readonly fallbackAnchor?: string;
  readonly title: string;
  readonly body: string;
}

const tabAnchor = (id: string) => `[data-tour="tab-${id}"]`;

export const SHOW_ME_TARGETS: Readonly<Record<string, ShowMeTarget>> = {
  'tools-menu': {
    tab: 'tutorial',
    anchor: '[data-tour="tools-launcher"]',
    title: 'The Tools menu',
    body: 'Every FO4IDE tool opens from here. Each one opens as a tab.',
  },
  'command-search': {
    tab: 'tutorial',
    anchor: '[data-tour="command-search"]',
    title: 'Search',
    body: 'Type a tool name, an EditorID or a FormID. Press Ctrl+K to jump here from anywhere.',
  },
  settings: {
    tab: 'tutorial',
    anchor: '[data-tour="settings-btn"]',
    title: 'Settings',
    body: 'Game paths, the New Plugin Folder and updates are set here.',
  },
  'records-actions': {
    tab: 'records',
    anchor: '[data-tour="records-actions"]',
    title: 'Records toolbar',
    body: 'Load Game / Mods loads your plugins. Scan Conflicts and Scan Crash Risks check the whole load order.',
  },
  'records-tree-mode': {
    tab: 'records',
    anchor: '[data-tour="tree-mode"]',
    title: 'Files and Conflicts',
    body: 'Files shows the load order plugin by plugin. Conflicts lists records that more than one plugin touches.',
  },
  'records-search': {
    tab: 'records',
    anchor: '[data-tour="records-search"]',
    fallbackAnchor: '[data-tour="tree-mode"]',
    title: 'Search plugins and records',
    body: 'Type part of a plugin name, an EditorID or a FormID. Results appear under RECORDS.',
  },
  'tab-cell': {
    tab: 'cell',
    anchor: tabAnchor('cell'),
    title: 'Cell Viewer',
    body: 'Load a cell here to see it in 3D and to place objects in it.',
  },
  'tab-editors': {
    tab: 'editors',
    anchor: tabAnchor('editors'),
    title: 'Editors',
    body: 'Quest, Dialogue and Scene editors live here.',
  },
  'tab-papyrus': {
    tab: 'papyrus',
    anchor: tabAnchor('papyrus'),
    title: 'Papyrus',
    body: 'Compile and decompile Papyrus scripts here.',
  },
  'tab-archive': {
    tab: 'archive',
    anchor: tabAnchor('archive'),
    title: 'Archives',
    body: 'Browse BA2 archives, extract files and pack folders into a new BA2.',
  },
  'tab-mod-export': {
    tab: 'mod-export',
    anchor: tabAnchor('mod-export'),
    title: 'Export Mod',
    body: 'Collect your changes and write them as BA2 archives or loose files.',
  },
};

export function showMeStep(id: string): TourStep | null {
  const target = SHOW_ME_TARGETS[id];
  if (!target) return null;
  return { id: `tutorial-${id}`, title: target.title, body: target.body, targetView: target.tab, anchorSelector: target.anchor, fallbackAnchorSelector: target.fallbackAnchor };
}
