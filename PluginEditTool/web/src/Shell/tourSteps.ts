import type { ShellTab } from './TopBar';

export const ONBOARDING_STORAGE_KEY = 'fo4ide.onboarding.v1.done';

export interface TourStep {
  readonly id: string;
  readonly title: string;
  readonly body: string;
  readonly tip?: string;
  readonly targetView: ShellTab;
  readonly anchorSelector?: string;
  readonly fallbackAnchorSelector?: string;
  readonly actionKind?: 'open-load-game' | 'open-settings';
  readonly actionLabel?: string;
}

export const TOUR_STEPS: readonly TourStep[] = [
  {
    id: 'welcome-setup',
    title: 'Welcome to FO4IDE: First-Time Setup',
    body: 'Start by loading your Fallout 4 game or modlist. Click Load Game / Mods to pick either your Mod Organizer 2 folder or your vanilla Fallout 4 Data folder in one place.',
    tip: 'FO4IDE remembers your folder choice for next time.',
    targetView: 'home',
    anchorSelector: '[data-tour="load-game"]',
    actionKind: 'open-load-game',
    actionLabel: 'Choose Game / Mods Folder',
  },
  {
    id: 'quick-search',
    title: 'Quick Search (Ctrl + K)',
    body: 'Search across everything from the top bar. Type a tool name, EditorID, FormID, or field name to jump straight to it.',
    tip: 'Press Ctrl + K anytime from any workspace to focus the search bar.',
    targetView: 'home',
    anchorSelector: '[data-tour="command-search"]',
  },
  {
    id: 'tools-tabs',
    title: 'Tools Menu & Docked Tabs',
    body: 'Open any FO4IDE workspace from the Tools menu or the cards below. Every tool opens as a tab at the top and keeps your unsaved work when you switch tabs.',
    targetView: 'home',
    anchorSelector: '[data-tour="tools-launcher"]',
  },
  {
    id: 'records-page',
    title: 'Records & Conflict Browser',
    body: 'Browse every loaded plugin, inspect overriding records in Conflict mode, scan for crash risks (broken FormLinks), and edit fields safely in memory before saving.',
    tip: 'You can also reload or switch your MO2 / Data folder anytime from Load Game / Mods.',
    targetView: 'records',
    anchorSelector: '[data-tour="records-actions"]',
  },
  {
    id: 'cell-page',
    title: '3D Cell Viewer',
    body: 'Inspect interior and exterior cells in 3D, click placed references, review lighting and terrain, and make worldspace edits visually.',
    targetView: 'cell',
  },
  {
    id: 'nif-page',
    title: 'NIF 3D, Animations & World Tools',
    body: 'Check mesh geometry, textures, materials, UVs, and Havok collisions here. Companion World & 3D tools (Animation HKX, LODGen, and Previs) live in the Tools menu.',
    targetView: 'nif',
  },
  {
    id: 'papyrus-page',
    title: 'Papyrus, Blueprints & Quest Editors',
    body: 'Compile or decompile Papyrus scripts here. Use Blueprint for visual node scripting, and Editors to build quests, branching dialogue, and scenes.',
    targetView: 'papyrus',
  },
  {
    id: 'archive-page',
    title: 'Archives, SWF Interfaces & Audio',
    body: 'Browse and extract BA2/BSA archives, inspect or edit Scaleform SWF menus in SWF / AS3, and preview or convert FUZ and xWMA audio in Audio.',
    targetView: 'archive',
  },
  {
    id: 'save-cleaner-page',
    title: 'Save Cleaner & Diagnostics',
    body: 'Open Fallout 4 .fos savegames to inspect script instances and clean orphaned data safely. Use Debug Tools for diagnostics and suite runs.',
    targetView: 'save-cleaner',
  },
  {
    id: 'settings-finish',
    title: 'Settings, Updates & Replay Tour',
    body: 'Configure auto-detected game paths, your AI assistant, and app updates in Settings. Need a refresher later? Open Help (?) or click Guided Tour on Home.',
    targetView: 'home',
    anchorSelector: '[data-tour="settings-btn"]',
    actionKind: 'open-settings',
    actionLabel: 'Open Settings',
  },
];
