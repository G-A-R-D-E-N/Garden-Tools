import type { ShellTab } from './TopBar';

export const ONBOARDING_STORAGE_KEY = 'fo4ide.onboarding.v1.done';

export interface TourStep {
  readonly id: string;
  readonly shortLabel?: string;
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
    shortLabel: 'Game & Mods',
    title: 'Welcome to FO4IDE: First-Time Setup',
    body: 'Connect your Mod Organizer 2 instance or your Fallout 4 Data folder so FO4IDE can load your plugins, masters, and assets.',
    tip: 'FO4IDE remembers your folder choice for next time, and you can switch profiles anytime from the top bar.',
    targetView: 'home',
    actionKind: 'open-load-game',
    actionLabel: 'Choose Game / Mods Folder',
  },
  {
    id: 'quick-search',
    shortLabel: 'Navigation',
    title: 'Quick Search (Ctrl + K) & Docked Tabs',
    body: 'Press Ctrl + K from anywhere to jump straight to a tool, EditorID, FormID, or field. Every workspace opens as a docked tab and keeps unsaved edits safely in memory until you save.',
    tip: 'Use the Tools menu in the top bar whenever you want to open another workspace side by side.',
    targetView: 'home',
  },
  {
    id: 'workspaces',
    shortLabel: 'Workspaces',
    title: 'Everything Built Into One Studio',
    body: 'FO4IDE combines record editing, 3D worldspace & navmesh editing, asset viewers, and scripting in a single native app.',
    targetView: 'home',
  },
  {
    id: 'settings-finish',
    shortLabel: 'Ready',
    title: 'Settings, AI / MCP & You Are Ready',
    body: 'Configure external tools, OpenCode or MCP automation, and automatic updates in Settings. Need a refresher later? Open Help (?) or click Guided Tour on Home.',
    targetView: 'home',
    actionKind: 'open-settings',
    actionLabel: 'Open Settings',
  },
];
