export type ShellWorkspace = 'home' | 'records' | 'save-cleaner' | 'debug-tools';

export type OverlayToolId =
  | 'cell'
  | 'nif'
  | 'slider-studio'
  | 'vehicle'
  | 'cloth'
  | 'swf'
  | 'blueprint'
  | 'papyrus'
  | 'archive'
  | 'asset-pipeline'
  | 'texture-scan'
  | 'image-tools'
  | 'mod-export'
  | 'creations'
  | 'audio'
  | 'voice'
  | 'fomod'
  | 'mod-manager'
  | 'mod-project'
  | 'materials'
  | 'hkx'
  | 'weapon-fit'
  | 'lod'
  | 'editors'
  | 'apply-script'
  | 'patch-rules'
  | 'mod-groups'
  | 'patch-tools'
  | 'localization'
  | 'innr'
  | 'item-sorter'
  | 'patcher-ini'
  | 'previs'
  | 'load-order-health'
  | 'crash-log'
  | 'tutorial'
  | 'papyrus-log'
  | 'debug-checks'
  | 'load-order-report';

export type TopMenuItemId = ShellWorkspace | OverlayToolId | 'settings';

export type WorkbenchTabId = Exclude<TopMenuItemId, 'home' | 'settings'>;

export type TopMenuItemKind = 'workspace' | 'overlay' | 'settings';

export type ToolCategoryId =
  | 'world-3d'
  | 'records-data'
  | 'scripts-ui'
  | 'assets-audio'
  | 'diagnostics'
  | 'learn';

export interface ToolCategoryMeta {
  readonly id: ToolCategoryId;
  readonly label: string;
  readonly description: string;
  readonly accentVar: string;
}

export const TOOL_CATEGORIES: readonly ToolCategoryMeta[] = [
  {
    id: 'world-3d',
    label: 'World & 3D',
    description: 'Inspect cells, meshes, animations, LOD bakes, and previs culling',
    accentVar: '--cat-world',
  },
  {
    id: 'records-data',
    label: 'Records & Data',
    description: 'Browse plugins, edit forms, resolve conflicts, run scripts, and manage localization',
    accentVar: '--cat-records',
  },
  {
    id: 'scripts-ui',
    label: 'Scripts & UI',
    description: 'Author Papyrus scripts, Blueprints, SWF HUDs, quests, and dialogue',
    accentVar: '--cat-scripts',
  },
  {
    id: 'assets-audio',
    label: 'Assets & Audio',
    description: 'Browse BA2/BSA archives and convert xWMA or FUZ voice audio',
    accentVar: '--cat-assets',
  },
  {
    id: 'diagnostics',
    label: 'Diagnostics',
    description: 'Clean savegames, run runtime diagnostics, and verify real-data checks',
    accentVar: '--cat-diag',
  },
  {
    id: 'learn',
    label: 'Learn',
    description: 'Step-by-step Fallout 4 modding lessons that use this tool',
    accentVar: '--accent-color',
  },
];

export interface TopMenuItem {
  readonly id: TopMenuItemId;
  readonly label: string;
  readonly title: string;
  readonly shortDesc: string;
  readonly kind: TopMenuItemKind;
  readonly category: ToolCategoryId | 'core';
  readonly keywords: readonly string[];
  readonly requiresDebugChecks?: boolean;
}

export const TOP_MENU_ITEMS: readonly TopMenuItem[] = [
  {
    id: 'home',
    label: 'Home',
    title: 'FO4IDE Home dashboard and workspace launcher',
    shortDesc: 'Studio overview and launcher across all modding workspaces',
    kind: 'workspace',
    category: 'core',
    keywords: ['hub', 'launcher', 'start', 'overview'],
  },
  {
    id: 'records',
    label: 'Records',
    title: 'Records: plugins, search, conflicts and record editor',
    shortDesc: 'Plugin tree, conflict matrix, and structured form editor',
    kind: 'workspace',
    category: 'records-data',
    keywords: ['esp', 'esm', 'esl', 'plugins', 'conflicts', 'forms'],
  },
  {
    id: 'cell',
    label: 'Cell Viewer',
    title: 'Cell Viewer (3D view with placed-reference, navmesh, and cell edits)',
    shortDesc: 'Interactive 3D scene viewport for interior/exterior cells and built-in navmesh editing',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['3d', 'worldspace', 'refr', 'placed', 'scene', 'navmesh', 'navm', 'pathing'],
  },
  {
    id: 'nif',
    label: 'NIF 3D',
    title: 'NIF (author / inspect / verify / fix)',
    shortDesc: 'Inspect geometry, materials, collisions, and UVs in NIF meshes',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['mesh', '3d', 'geometry', 'collision', 'bhk', 'uv'],
  },
  {
    id: 'slider-studio',
    label: 'Slider Studio',
    title: 'Slider Studio (body sliders and outfit conform)',
    shortDesc: 'Move body sliders, preview the change, and conform an outfit to the slid body',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['bodyslide', 'outfit', 'osp', 'osd', 'tri', 'morph', 'conform', 'body'],
  },
  {
    id: 'vehicle',
    label: 'Vehicle Maker',
    title: 'Vehicle Maker (model to drivable vehicle)',
    shortDesc: 'Split a model into wheels and parts, place seats and export a vehicle',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['car', 'truck', 'drive', 'wheel', 'seat', 'nif'],
  },
  {
    id: 'cloth',
    label: 'Cloth',
    title: 'Cloth (pins, constraints, capsules and preview)',
    shortDesc: 'Edit the cloth inside a NIF and preview how it moves',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['physics', 'havok', 'hcl', 'simulation', 'cape', 'pin', 'capsule'],
  },
  {
    id: 'swf',
    label: 'SWF / AS3',
    title: 'Interface (SWF / ActionScript 3)',
    shortDesc: 'Inspect and edit Scaleform SWF HUDs and ActionScript 3 UI',
    kind: 'overlay',
    category: 'scripts-ui',
    keywords: ['interface', 'hud', 'menu', 'actionscript', 'scaleform'],
  },
  {
    id: 'blueprint',
    label: 'Blueprint',
    title: 'Blueprint (node graph that compiles to Papyrus)',
    shortDesc: 'Visual node graph that compiles directly to Papyrus scripts',
    kind: 'overlay',
    category: 'scripts-ui',
    keywords: ['nodes', 'graph', 'visual', 'scripting', 'papyrus'],
  },
  {
    id: 'papyrus',
    label: 'Papyrus',
    title: 'Papyrus (compile / decompile)',
    shortDesc: 'Compile, decompile, type-check, and browse Papyrus scripts',
    kind: 'overlay',
    category: 'scripts-ui',
    keywords: ['psc', 'pex', 'script', 'compiler', 'decompile'],
  },
  {
    id: 'archive',
    label: 'Archives',
    title: 'Archive (BA2/BSA browse / extract)',
    shortDesc: 'Search, preview, and extract files from BA2 and BSA archives',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['ba2', 'bsa', 'extract', 'textures', 'assets'],
  },
  {
    id: 'texture-scan',
    label: 'Texture Scan',
    title: 'Texture Scan (find DDS textures that crash or misbehave)',
    shortDesc: 'Check loose DDS files and BA2 textures for formats, sizes, mips and headers the game cannot load',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['dds', 'textures', 'ba2', 'mipmaps', 'crash', 'bc7', 'normal map'],
  },
  {
    id: 'image-tools',
    label: 'Image Tools',
    title: 'Image Tools (resize, convert, reduce colours and build palettes)',
    shortDesc: 'Resize and convert DDS or PNG images, report their colours and generate palette-swap textures',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['dds', 'png', 'resize', 'quantize', 'palette', 'gradient', 'remap', 'colour', 'color'],
  },
  {
    id: 'mod-export',
    label: 'Export Mod',
    title: 'Export Mod (tracked changes, compile scripts, pack BA2 or loose files)',
    shortDesc: 'Review tracked edits, compile Papyrus scripts, and export as BA2 archives or loose files',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['export', 'pack', 'ba2', 'loose', 'mod', 'release', 'compile', 'changes'],
  },
  {
    id: 'creations',
    label: 'Creation Posts',
    title: 'Creation Posts (draft Discord, Reddit and wiki posts about Fallout 4 Creations)',
    shortDesc: 'Fetch the public Creations listing and draft announcement posts from your templates',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['creations', 'bethesda', 'discord', 'reddit', 'wiki', 'announce', 'post'],
  },
  {
    id: 'save-cleaner',
    label: 'Save Cleaner',
    title: 'Save Cleaner (inspect and clean Fallout 4 save files)',
    shortDesc: 'Inspect savegame scripts and safely remove orphaned instances',
    kind: 'workspace',
    category: 'diagnostics',
    keywords: ['fos', 'savegame', 'orphaned', 'scripts', 'clean'],
  },
  {
    id: 'audio',
    label: 'Audio',
    title: 'Audio (convert to/from xWMA, merge/split fuz)',
    shortDesc: 'Preview and convert WAV, xWMA, and FUZ voice packages',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['xwma', 'fuz', 'lip', 'wav', 'voice', 'sound'],
  },
  {
    id: 'voice',
    label: 'Voice Studio',
    title: 'Voice Studio (record, add effects, browse game voice lines, build weapon sounds)',
    shortDesc: 'Record lines, process sounds in bulk, browse voice files, and build gun and laser sounds',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['record', 'microphone', 'effects', 'voice lines', 'gun', 'laser', 'dialogue'],
  },
  {
    id: 'fomod',
    label: 'FOMOD Builder',
    title: 'FOMOD Builder (installer steps, options and flags for a mod folder)',
    shortDesc: 'Build and check FOMOD installers, then preview the install steps',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['fomod', 'installer', 'package', 'moduleconfig', 'mod manager', 'info.xml'],
  },
  {
    id: 'mod-manager',
    label: 'Mod Manager',
    title: 'Mod Manager (install, order, deploy and launch mods; mass BA2; Creation Kit jobs)',
    shortDesc: 'Manage mod profiles, deploy them into the game, pack archives and run Creation Kit jobs',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['mods', 'profile', 'load order', 'deploy', 'launch', 'archlist', 'achlist', 'previs', 'precombine', 'creation kit'],
  },
  {
    id: 'mod-project',
    label: 'Mod Project',
    title: 'Mod Project (build, pack, deploy and version a mod folder)',
    shortDesc: 'Plugin source files, build, BA2 packing, deploy and git for one mod folder',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['yaml', 'build', 'deploy', 'undeploy', 'compile', 'ba2', 'git', 'source'],
  },
  {
    id: 'materials',
    label: 'Materials',
    title: 'Materials (open and edit a BGSM or BGEM file)',
    shortDesc: 'Open a BGSM or BGEM material on its own, edit its fields, and save',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['bgsm', 'bgem', 'material', 'shader', 'texture', 'tiling'],
  },
  {
    id: 'hkx',
    label: 'Animation',
    title: 'Animation (HKX skeleton and clip timeline)',
    shortDesc: 'Preview Havok HKX skeletons, bone rigs, and clip timelines',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['havok', 'skeleton', 'bones', 'timeline', 'rig'],
  },
  {
    id: 'weapon-fit',
    label: 'Weapon Fit',
    title: 'Weapon Fit (align a scope, or fit a new weapon to vanilla animations)',
    shortDesc: 'Offset a scope or sight with an aiming preview, or fit a new weapon to a vanilla one',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['scope', 'sight', 'ads', 'weapon', 'align', 'clipping'],
  },
  {
    id: 'lod',
    label: 'LODGen',
    title: 'LODGen (worldspace LOD bake plan and tile preview)',
    shortDesc: 'Configure worldspace LOD bake plans and inspect terrain tiles',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['terrain', 'object', 'bto', 'btr', 'worldspace'],
  },
  {
    id: 'asset-pipeline',
    label: 'Asset Pipeline',
    title: 'Asset pipeline (collect the assets of a plugin into a BA2 pair, batch NIF and DDS optimizer)',
    shortDesc: 'Find missing assets, pack a mod into BA2s, and fix NIFs and DDS mips in bulk',
    kind: 'overlay',
    category: 'assets-audio',
    keywords: ['assets', 'ba2', 'pack', 'missing', 'mips', 'dds', 'nif', 'lint', 'optimize', 'collect'],
  },
  {
    id: 'editors',
    label: 'Editors',
    title: 'Editors (quest, dialogue and scene)',
    shortDesc: 'Author quests, branching dialogue trees, and AI scene timelines',
    kind: 'overlay',
    category: 'scripts-ui',
    keywords: ['quest', 'dialogue', 'topic', 'scene', 'story'],
  },
  {
    id: 'apply-script',
    label: 'Apply Script',
    title: 'Apply Script (run a JavaScript script over records, xEdit style)',
    shortDesc: 'Run sandboxed scripts over records with dry run, stop, and a log',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['script', 'javascript', 'automation', 'batch', 'xedit', 'bulk'],
  },
  {
    id: 'patch-rules',
    label: 'Patch Rules',
    title: 'Patch Rules (saved filter and action rules that build a patch plugin)',
    shortDesc: 'Multiply or set values, change keywords, rename and add leveled entries across the load order with a preview',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['patch', 'rules', 'synthesis', 'xedit', 'multiply', 'keyword', 'rename', 'bulk', 'leveled'],
  },
  {
    id: 'mod-groups',
    label: 'ModGroups',
    title: 'ModGroups (plugin sets whose members do not conflict with each other)',
    shortDesc: 'Named plugin sets that hide conflicts between their members, kept per profile',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['modgroups', 'conflicts', 'hide', 'crc', 'xedit', 'compatibility'],
  },
  {
    id: 'patch-tools',
    label: 'Patch Tools',
    title: 'Patch tools (delta patch and batch change referencing records)',
    shortDesc: 'Build a delta patch from two plugin versions and repoint references from a list',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['delta', 'patch', 'update', 'referencing', 'remap', 'csv', 'xedit'],
  },
  {
    id: 'localization',
    label: 'Localization',
    title: 'Localization (browse and edit string tables)',
    shortDesc: 'Browse, edit, and import/export STRINGS, DLSTRINGS, and ILSTRINGS tables',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['strings', 'translation', 'dlstrings', 'ilstrings'],
  },
  {
    id: 'innr',
    label: 'Item Naming',
    title: 'Item naming rules (merge INNR records from several plugins into a patch, export and import JSON)',
    shortDesc: 'Merge instance naming rules across plugins into a patch, with JSON export and import',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['innr', 'naming', 'instance', 'rules', 'merge', 'patch', 'json'],
  },
  {
    id: 'item-sorter',
    label: 'Item Sorter',
    title: 'Item Sorter (tag item names so inventory sorters can group them)',
    shortDesc: 'Preview and build a patch that prefixes item names with a category tag',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['inventory', 'sort', 'tag', 'names', 'full', 'junk', 'weapon', 'armor', 'aid'],
  },
  {
    id: 'patcher-ini',
    label: 'Patcher INIs',
    title: 'Patcher INIs (RobCo Patcher, SPID and Base Object Swapper configs)',
    shortDesc: 'Write and check RobCo, SPID and Base Object Swapper INIs against your load order',
    kind: 'overlay',
    category: 'records-data',
    keywords: ['ini', 'robco', 'spid', 'distr', 'swap', 'bos', 'distributor', 'swapper'],
  },
  {
    id: 'previs',
    label: 'Previs',
    title: 'Previs report (read-only: which cells this load order broke)',
    shortDesc: 'Audit broken precombined geometry and previsibines in load order',
    kind: 'overlay',
    category: 'world-3d',
    keywords: ['precombine', 'precombined', 'vis', 'culling', 'broken'],
  },
  {
    id: 'load-order-report',
    label: 'Load order report',
    title: 'Load order report (masters, missing assets, NIF and DDS problems, plugin and archive counts)',
    shortDesc: 'One-pass health check of the loaded load order with severity-sorted findings',
    kind: 'overlay',
    category: 'diagnostics',
    keywords: ['masters', 'esl', 'light', 'limit', 'missing', 'assets', 'lint', 'dds', 'health'],
  },
  {
    id: 'load-order-health',
    label: 'Load Order Health',
    title: 'Load Order Health (ESL eligibility, ITM and UDR cleaning across the whole load order)',
    shortDesc: 'Scan every plugin for ESL eligibility and cleaning needs, then flag or clean in batches',
    kind: 'overlay',
    category: 'diagnostics',
    keywords: ['esl', 'light', 'itm', 'udr', 'clean', 'eslify', 'pact', 'batch', 'plugins'],
  },
  {
    id: 'crash-log',
    label: 'Crash Log',
    title: 'Crash log (read a Buffout or Crash Logger log against the loaded load order)',
    shortDesc: 'Find the records, meshes and plugins a crash log points at',
    kind: 'overlay',
    category: 'diagnostics',
    keywords: ['crash', 'buffout', 'crashlogger', 'log', 'exception', 'ctd'],
  },
  {
    id: 'debug-tools',
    label: 'Debug Tools',
    title: 'Debug tools (diagnostics with evidence labels, suites, run history and capability inventory)',
    shortDesc: 'Suite runner, run history, and host capability diagnostics',
    kind: 'workspace',
    category: 'diagnostics',
    keywords: ['diagnostics', 'suites', 'capabilities', 'logs'],
  },
  {
    id: 'papyrus-log',
    label: 'Script Log',
    title: 'Papyrus log (group Papyrus.0.log errors, resolve scripts and records, report loose scripts that shadow archives)',
    shortDesc: 'Read a Papyrus log and find loose scripts overriding archive copies',
    kind: 'overlay',
    category: 'diagnostics',
    keywords: ['papyrus', 'log', 'errors', 'stack', 'pex', 'scripts', 'shadow', 'loose', 'none'],
  },
  {
    id: 'debug-checks',
    label: 'Debug Checks',
    title: 'Debug checks (run the real-data checks on the installed game data)',
    shortDesc: 'Execute live game-data verification checks against installed files',
    kind: 'overlay',
    category: 'diagnostics',
    keywords: ['verify', 'real-data', 'tests', 'checks'],
    requiresDebugChecks: true,
  },
  {
    id: 'tutorial',
    label: 'Tutorial',
    title: 'Tutorial (Fallout 4 modding lessons for beginners)',
    shortDesc: 'Learn plugins, records, conflicts, scripts and packaging step by step',
    kind: 'overlay',
    category: 'learn',
    keywords: ['learn', 'lesson', 'lessons', 'guide', 'beginner', 'howto', 'help', 'walkthrough'],
  },
  {
    id: 'settings',
    label: 'Settings',
    title: 'Open FO4IDE Settings',
    shortDesc: 'Configure game paths, MO2 integration, editor prefs, and updates',
    kind: 'settings',
    category: 'core',
    keywords: ['preferences', 'config', 'paths', 'updates'],
  },
];

export const HOME_FEATURED_IDS: readonly TopMenuItemId[] = [
  'records',
  'cell',
  'nif',
  'swf',
  'blueprint',
  'papyrus',
  'archive',
  'save-cleaner',
];

export function visibleTopMenuItems(debugChecksOn: boolean): TopMenuItem[] {
  return TOP_MENU_ITEMS.filter(item => !item.requiresDebugChecks || debugChecksOn);
}

export function isWorkspaceId(id: TopMenuItemId): id is ShellWorkspace {
  return id === 'home' || id === 'records' || id === 'save-cleaner' || id === 'debug-tools';
}

export function getMenuItem(id: TopMenuItemId): TopMenuItem | undefined {
  return TOP_MENU_ITEMS.find(item => item.id === id);
}

export function getCategoryMeta(category: ToolCategoryId): ToolCategoryMeta | undefined {
  return TOOL_CATEGORIES.find(cat => cat.id === category);
}

export function toolsByCategory(
  debugChecksOn: boolean,
): Array<{ category: ToolCategoryMeta; items: TopMenuItem[] }> {
  const visible = visibleTopMenuItems(debugChecksOn);
  return TOOL_CATEGORIES.map(category => ({
    category,
    items: visible.filter(item => item.category === category.id),
  })).filter(group => group.items.length > 0);
}

export function filterToolItems(query: string, debugChecksOn: boolean): TopMenuItem[] {
  const needle = query.trim().toLowerCase();
  const visible = visibleTopMenuItems(debugChecksOn).filter(item => item.id !== 'home');
  if (!needle) return visible;
  const score = (item: TopMenuItem): number => {
    const label = item.label.toLowerCase();
    if (label === needle) return 0;
    if (label.startsWith(needle)) return 1;
    if (label.includes(needle)) return 2;
    if (item.keywords.some(kw => kw.toLowerCase().includes(needle))) return 3;
    if (item.title.toLowerCase().includes(needle) || item.shortDesc.toLowerCase().includes(needle)) return 4;
    return -1;
  };
  return visible
    .map((item, idx) => ({ item, idx, rank: score(item) }))
    .filter(entry => entry.rank >= 0)
    .sort((a, b) => a.rank - b.rank || a.idx - b.idx)
    .map(entry => entry.item);
}
