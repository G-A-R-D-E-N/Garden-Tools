import { text } from './rpcCompatPick';
import { recordTreeRoute } from './rpcCompatRecordTree';

export const UNPORTED_TARGETS = new Set<string>();

const WORKSPACE_RECORD_CALLS = new Set<string>([
  'InsertFormLinkListElement',
  'RemoveFormLinkListElement',
  'DescribeElement',
  'AddElement',
  'AddLinkedElement',
  'RemoveElement',
  'MoveElement',
  'ClearElement',
  'ResetElement',
  'ChangeElementMember',
  'RemoveElementFromSelected',
  'CopyElementToSelected',
  'SetFurnitureMarkers',
  'CleanPlugin',
  'RemoveIdenticalToMaster',
  'CleanPluginsBatch',
]);

export type CompatResolution =
  | { kind: 'call'; target: string; method: string; args: unknown[] }
  | { kind: 'local'; value: unknown }
  | { kind: 'unported'; message: string };

const BACKEND_TO_TARGET: Record<string, string> = {
  // diagnostics
  CheckForErrors: 'diagnostics',
  GetProblems: 'diagnostics',
  CheckEslEligibility: 'diagnostics',
  FindUnreachable: 'diagnostics',
  CheckCircularLeveledLists: 'diagnostics',
  ScanLoadOrderHealth: 'diagnostics',
  // records
  GetReferencedBy: 'records',
  // cell menu
  CreateInteriorCell: 'cell',
  DuplicateInteriorCell: 'cell',
  CreateWorldspace: 'cell',
  DeleteCell: 'cell',
  // quest (reads + edits with matching positional signatures)
  GetQuestStages: 'quest',
  GetQuestObjectives: 'quest',
  GetQuestAliases: 'quest',
  GetQuestFragments: 'quest',
  SetQuestStages: 'quest',
  SetQuestObjectives: 'quest',
  SetQuestAliases: 'quest',
  GetDialogue: 'quest',
  GetScene: 'quest',
  GetPackageProcedure: 'quest',
  GetPackageFragments: 'quest',
  AddPackageProcedure: 'quest',
  RemovePackageProcedure: 'quest',
  CreateDialogueBranch: 'quest',
  CreateDialogueTopic: 'quest',
  SetDialogueBranchStart: 'quest',
  CreateInfo: 'quest',
  SetInfo: 'quest',
  RemoveInfo: 'quest',
  CreateScene: 'quest',
  SetScene: 'quest',
  AddScenePhase: 'quest',
  SetScenePhase: 'quest',
  RemoveScenePhase: 'quest',
  AddSceneActor: 'quest',
  SetSceneActor: 'quest',
  RemoveSceneActor: 'quest',
  AddSceneAction: 'quest',
  SetSceneAction: 'quest',
  RemoveSceneAction: 'quest',
  MoveScenePhase: 'quest',
  MoveSceneAction: 'quest',
  GetConditionsAt: 'quest',
  SetConditionsAt: 'quest',
  GetConditionFunctions: 'quest',
  GetConditionRunOnTypes: 'quest',
  GetConditionFunctionParams: 'quest',
  CheckQuest: 'quest',
  GetQuestScript: 'quest',
};

const BACKEND_TO_DIAGNOSTICS: Record<string, string> = {
  GetHistory: 'GetRecordHistory',
  GetDependencies: 'GetRecordDependencies',
  GetUseInfo: 'GetRecordUseInfo',
  ScanLoadOrderHealth: 'ScanLoadOrderHealth',
};

type Route = (target: string, method: string, args: unknown[]) => CompatResolution | undefined;

const call = (target: string, method: string, args: unknown[]): CompatResolution => ({ kind: 'call', target, method, args });
const unported = (message: string): CompatResolution => ({ kind: 'unported', message });

/** Archive/audio file dialogs and Open folder onto existing host dialog/shell RPCs. */
const dialogRoute: Route = (target, method, args) => {
  const single = ((target === 'fomod' || target === 'modProject') && method === 'BrowseForFolder') || (target === 'material' && method === 'OpenFolder');
  if (target !== 'archive' && target !== 'audio' && !single) return undefined;
  switch (method) {
    case 'BrowseForFile':
      return call('settings', 'BrowseFile', [text(args[0], 'Open file'), text(args[1]), '']);
    case 'BrowseForFolder':
      return call('settings', 'BrowseFolder', [text(args[0], 'Select folder'), '']);
    case 'BrowseForSave':
      return call('material', 'BrowseForSave', args);
    case 'OpenFolder':
      return call('papyrus', 'OpenFolder', args);
    default:
      return undefined;
  }
};

/** NIF writes as [output argument, overwrite argument]. */
const NIF_SAVE_ARGS = new Map<string, readonly [number, number]>([
  ['ApplyEdits', [2, 4]], ['ApplyConnectPoints', [2, 3]], ['CreateTextureSet', [3, 5]],
  ['BlockOp', [6, 8]], ['VertexColorSet', [9, 11]], ['SkinEdit', [1, 11]], ['SkinToolOp', [1, 4]], ['UvTransform', [8, 9]],
  ['ClothApply', [1, 4]], ['ClothAttach', [2, 3]], ['ClothGenerate', [4, 5]],
]);

/** An empty output, or the input itself, is a save in place; the host wants both spelled out. */
const nifSaveRoute: Route = (target, method, args) => {
  const slots = target === 'nif' ? NIF_SAVE_ARGS.get(method) : undefined;
  if (!slots) return undefined;
  const [out, overwrite] = slots;
  if (args[out] && args[out] !== args[0]) return undefined;
  const sent = [...args];
  sent[out] = args[0];
  sent[overwrite] = true;
  return call(target, method, sent);
};

/** Classic record field writes -> workspace.SetRecordField(plugin, formKey, path, value, index?). */
function setFieldCall(args: unknown[]): CompatResolution {
  const fieldPath = text(args[2]);
  if (fieldPath === 'EDID') return call('workspace', 'SetRecordEditorId', [args[0], args[1], args[3]]);
  const indexed = /^(.*)\[(\d+)\]$/.exec(fieldPath);
  const callArgs: unknown[] = [args[0], args[1], indexed ? indexed[1] : fieldPath, args[3]];
  if (indexed) callArgs.push(Number(indexed[2]));
  return call('workspace', 'SetRecordField', callArgs);
}

const recordWriteRoute: Route = (target, method, args) => {
  const recordHost = target === 'backend' || target === 'plugin';
  if (recordHost && method === 'SetField') return setFieldCall(args);
  if (recordHost && WORKSPACE_RECORD_CALLS.has(method)) return call('workspace', method, args);
  return undefined;
};

type ListCellsRequest = {
  kind?: string; query?: string; limit?: number; offset?: number; worldspace?: string;
  plugin?: string; parentGroup?: string; sortBy?: string; sortDir?: string;
};

function listCellsOptions(req: ListCellsRequest, offset: number): Record<string, unknown> {
  const options: Record<string, unknown> = {};
  if (offset > 0) options.offset = offset;
  for (const key of ['worldspace', 'plugin', 'parentGroup'] as const) {
    const value = text(req[key]).trim();
    if (value) options[key] = value;
  }
  const sortBy = text(req.sortBy).trim();
  if (sortBy && sortBy !== 'relevance') options.sortBy = sortBy;
  const sortDir = text(req.sortDir).trim();
  if (sortDir === 'desc') options.sortDir = sortDir;
  return options;
}

/** cell.ListCells({ query, kind, ..., limit }) -> cell.ListCells(filter, query, limit[, options]) */
const listCellsRoute: Route = (target, method, args) => {
  if (target !== 'cell' || method !== 'ListCells') return undefined;
  if (!args[0] || typeof args[0] !== 'object' || Array.isArray(args[0])) return undefined;
  const req = args[0] as ListCellsRequest;
  const limit = typeof req.limit === 'number' && Number.isFinite(req.limit) ? req.limit : 250;
  const offset = typeof req.offset === 'number' && req.offset > 0 ? req.offset : 0;
  const options = listCellsOptions(req, offset);
  // The host ignores the options argument, so a filtered or sorted page needs every row (20000 is its cap).
  const wholeList = ['worldspace', 'plugin', 'parentGroup', 'sortBy', 'sortDir'].some(key => key in options);
  const rows = wholeList ? 20000 : offset + limit;
  const callArgs: unknown[] = [text(req.kind).trim() || 'all', text(req.query), rows];
  if (Object.keys(options).length > 0) callArgs.push(JSON.stringify(options));
  return call('cell', 'ListCells', callArgs);
};

const queryRoute: Route = (target, method, args) => {
  // cell.GetPlugins() expects JSON string[] of loaded plugin filenames -> backend.GetActivePlugins
  if (target === 'cell' && method === 'GetPlugins') return call('backend', 'GetActivePlugins', []);
  // diagnostics.AnalyzeCrashLog(logPath, text) -> diagnostics.AnalyzeCrashReport(rawInput, checkBa2)
  if (target === 'diagnostics' && method === 'AnalyzeCrashLog') {
    const log = text(args[1]);
    return call('diagnostics', 'AnalyzeCrashReport', [log.trim() ? log : text(args[0]), false]);
  }
  return undefined;
};

const backendRoute: Route = (target, method, args) => {
  if (target !== 'backend') return undefined;
  // backend.SearchRecords(query, typeFilter, ..., limit=args[8]) -> records.SearchRecords(text, sig, limit)
  if (method === 'SearchRecords') {
    // The plain search takes text, types and a limit only; the filter panel sends every argument so its pages agree.
    if (args.length > 9 || args.slice(2, 8).some(Boolean)) return call('records', 'SearchRecordsFiltered', args);
    const limit = typeof args[8] === 'number' && Number.isFinite(args[8]) ? args[8] : 200;
    return call('records', 'SearchRecords', [text(args[0]), text(args[1]), limit]);
  }
  if (method === 'GetRecordTree') return recordTreeRoute(args);
  if (BACKEND_TO_DIAGNOSTICS[method]) return call('diagnostics', BACKEND_TO_DIAGNOSTICS[method], args);
  const mapped = BACKEND_TO_TARGET[method];
  return mapped ? call(mapped, method, args) : undefined;
};

const ROUTES: Route[] = [
  dialogRoute, nifSaveRoute,recordWriteRoute, listCellsRoute, queryRoute,
  backendRoute,
];

export function resolveCompatCall(target: string, method: string, args: unknown[]): CompatResolution {
  if (UNPORTED_TARGETS.has(target)) {
    return unported(`${target}.${method} is not migrated to the Rust host yet.`);
  }
  for (const route of ROUTES) {
    const resolved = route(target, method, args);
    if (resolved) return resolved;
  }
  return call(target, method, args);
}
