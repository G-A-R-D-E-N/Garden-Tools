import type { ReactNode } from 'react';
import {
  Archive as ArchiveIcon,
  ArrowDownAZ,
  Box,
  Boxes,
  Bug,
  Clock,
  Eye,
  GraduationCap,
  FlaskConical,
  FileCog,
  FileSearch,
  Files,
  GitCompare,
  HeartPulse,
  Home,
  Languages,
  Tag,
  Layers3,
  LayoutTemplate,
  ClipboardCheck,
  ListChecks,
  Mountain,
  Music,
  Palette,
  PackageCheck,
  PackageOpen,
  PackageSearch,
  Pencil,
  Route,
  ScanSearch,
  ScrollText,
  Settings,
  ShieldCheck,
  SlidersHorizontal,
  Workflow,
  Wrench,
} from 'lucide-react';
import type { ToolCategoryId, TopMenuItemId } from './shellNav';

export function renderToolIcon(id: TopMenuItemId, size = 14): ReactNode {
  const props = { size, strokeWidth: 1.75 };
  switch (id) {
    case 'home': return <Home {...props} />;
    case 'records': return <Files {...props} />;
    case 'cell': return <Boxes {...props} />;
    case 'nif': return <Box {...props} />;
    case 'slider-studio': return <SlidersHorizontal {...props} />;
    case 'swf': return <LayoutTemplate {...props} />;
    case 'blueprint': return <Workflow {...props} />;
    case 'papyrus': return <ScrollText {...props} />;
    case 'archive': return <ArchiveIcon {...props} />;
    case 'asset-pipeline': return <PackageSearch {...props} />;
    case 'texture-scan': return <ScanSearch {...props} />;
    case 'mod-export': return <PackageCheck {...props} />;
    case 'save-cleaner': return <ShieldCheck {...props} />;
    case 'audio': return <Music {...props} />;
    case 'fomod': return <PackageOpen {...props} />;
    case 'materials': return <Palette {...props} />;
    case 'hkx': return <Clock {...props} />;
    case 'lod': return <Mountain {...props} />;
    case 'editors': return <Pencil {...props} />;
    case 'apply-script': return <FlaskConical {...props} />;
    case 'patch-rules': return <SlidersHorizontal {...props} />;
    case 'mod-groups': return <Layers3 {...props} />;
    case 'patch-tools': return <GitCompare {...props} />;
    case 'localization': return <Languages {...props} />;
    case 'innr': return <Tag {...props} />;
    case 'item-sorter': return <ArrowDownAZ {...props} />;
    case 'patcher-ini': return <FileCog {...props} />;
    case 'previs': return <Eye {...props} />;
    case 'load-order-health': return <HeartPulse {...props} />;
    case 'navmesh': return <Route {...props} />;
    case 'crash-log': return <Bug {...props} />;
    case 'tutorial': return <GraduationCap {...props} />;
    case 'papyrus-log': return <FileSearch {...props} />;
    case 'debug-tools': return <Wrench {...props} />;
    case 'debug-checks': return <ListChecks {...props} />;
    case 'load-order-report': return <ClipboardCheck {...props} />;
    case 'settings': return <Settings {...props} />;
  }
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
