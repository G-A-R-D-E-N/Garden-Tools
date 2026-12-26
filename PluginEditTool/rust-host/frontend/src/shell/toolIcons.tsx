import type { ReactNode } from 'react';
import {
  Archive as ArchiveIcon,
  ArrowDownAZ,
  Box,
  Boxes,
  Bug,
  Car,
  Clock,
  Crosshair,
  Eye,
  GraduationCap,
  FlaskConical,
  FileCog,
  FileSearch,
  Files,
  GitCompare,
  HeartPulse,
  Home,
  Images,
  Languages,
  Library,
  type LucideIcon,
  Megaphone,
  Tag,
  Layers3,
  LayoutTemplate,
  ClipboardCheck,
  ListChecks,
  Mic,
  Mountain,
  FolderGit2,
  Music,
  Palette,
  PackageCheck,
  PackageOpen,
  PackageSearch,
  Pencil,
  ScanSearch,
  ScrollText,
  Settings,
  Shirt,
  ShieldCheck,
  SlidersHorizontal,
  Workflow,
  Wrench,
} from 'lucide-react';
import type { ToolCategoryId, TopMenuItemId } from './shellNav';

const TOOL_ICONS: Record<TopMenuItemId, LucideIcon> = {
  home: Home,
  records: Files,
  cell: Boxes,
  nif: Box,
  'slider-studio': SlidersHorizontal,
  vehicle: Car,
  cloth: Shirt,
  swf: LayoutTemplate,
  blueprint: Workflow,
  papyrus: ScrollText,
  archive: ArchiveIcon,
  'asset-pipeline': PackageSearch,
  'texture-scan': ScanSearch,
  'image-tools': Images,
  'mod-export': PackageCheck,
  creations: Megaphone,
  'save-cleaner': ShieldCheck,
  audio: Music,
  voice: Mic,
  fomod: PackageOpen,
  'mod-manager': Library,
  'mod-project': FolderGit2,
  materials: Palette,
  hkx: Clock,
  'weapon-fit': Crosshair,
  lod: Mountain,
  editors: Pencil,
  'apply-script': FlaskConical,
  'patch-rules': SlidersHorizontal,
  'mod-groups': Layers3,
  'patch-tools': GitCompare,
  localization: Languages,
  innr: Tag,
  'item-sorter': ArrowDownAZ,
  'patcher-ini': FileCog,
  previs: Eye,
  'load-order-health': HeartPulse,
  'crash-log': Bug,
  tutorial: GraduationCap,
  'papyrus-log': FileSearch,
  'debug-tools': Wrench,
  'debug-checks': ListChecks,
  'load-order-report': ClipboardCheck,
  settings: Settings,
};

export function renderToolIcon(id: TopMenuItemId, size = 14): ReactNode {
  const Icon = TOOL_ICONS[id];
  return <Icon size={size} strokeWidth={1.75} />;
}

export function categoryAccentCss(category: ToolCategoryId | 'core'): string {
  switch (category) {
    case 'world-3d': return 'var(--cat-world)';
    case 'records-data': return 'var(--cat-records)';
    case 'scripts-ui': return 'var(--cat-scripts)';
    case 'assets-audio': return 'var(--cat-assets)';
    case 'diagnostics': return 'var(--cat-diag)';
    case 'learn': return 'var(--accent-color)';
    case 'core': return 'var(--accent-color)';
  }
}
