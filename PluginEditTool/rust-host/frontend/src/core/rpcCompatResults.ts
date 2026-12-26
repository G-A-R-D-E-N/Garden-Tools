import { adaptCellList, type CellListRequest } from './rpcCompatCells';
import { adaptClassicReply } from './rpcCompatClassicReplies';
import { adaptCrashReport } from './rpcCompatCrash';
import {
  adaptCellProperties, adaptMaterialInspect, adaptResolveAsset, adaptSaveAnalysis,
} from './rpcCompatEditors';
import { adaptQuestFragments, adaptQuestStructureFallback } from './rpcCompatQuest';
import {
  adaptActivePlugins, adaptConflictMatrix, adaptRecordsGrid, adaptRecordsOfType, adaptSearchHits,
} from './rpcCompatRecords';
import { adaptRecordTree } from './rpcCompatRecordTree';

const RECORD_WRITE_STATUS_METHODS = new Set<string>([
  'SetRecordField',
  'SetRecordEditorId',
  'SetRecordString',
  'SetRecordFormLink',
  'SetRecordFlag',
  'SetRecordFlags',
  'InsertFormLinkListElement',
  'RemoveFormLinkListElement',
  'AddListItem',
  'AddLinkedElement',
  'AddSubrecord',
  'RemoveSubrecord',
]);

/**
 * Targets whose classic frontend host interfaces type JSON responses as
 * `Promise<string>` (and call `JSON.parse()` or `.startsWith()`), whereas
 * `crates/fo4ide-host` returns structured JSON objects/arrays.
 */
const JSON_STRING_TARGETS = new Set<string>([
  'archive',
  'audio',
  'cell',
  'destructible',
  'graph',
  'blueprint',
  'lod',
  'masters',
  'material',
  'nif',
  'records',
  'strings',
]);

const JSON_STRING_METHODS = new Set<string>([
  'diagnostics.GetRecordHistory',
  'diagnostics.GetRecordDependencies',
  'diagnostics.GetRecordUseInfo',
  'appInterop.GetPlugins',
  'appInterop.RefreshTree',
  'appInterop.GetChildren',
  'appInterop.ScanBrokenRefs',
  'appInterop.ScanConflicts',
  'backend.GetActivePlugins',
  'backend.GetRecordTypeIndex',
  'backend.GetPluginRecordTypes',
  'backend.GetRecordsGrid',
  'backend.GetRecordsOfType',
  'backend.GetContainmentPath',
  'backend.GetConflicts',
  'backend.GetEditablePlugins',
  'backend.GetLoadOrderSummary',
  'backend.ResolveFormKeyLabels',
  'backend.ComparePluginTo',
  'backend.CreateRecord',
  'backend.SavePlugin',
  'diagnostics.CheckForErrors',
  'diagnostics.GetProblems',
  'diagnostics.ScanLoadOrderHealth',
  'papyrus.Analyze',
  'papyrus.CheckText',
  'papyrus.Complete',
  'papyrus.References',
  'papyrus.Rename',
  'papyrus.SignatureHelp',
  'papyrus.SymbolAt',
  'papyrus.WorkspaceSymbols',
  'hkx.EditBehaviorGraph',
  'hkx.ReadBehaviorAuthoring',
  'hkx.ValidateBehaviorGraph',
  'hkx.SubgraphManifest',
  'hkx.SubgraphSweep',
  'hkx.SubgraphDiff',
  'hkx.CrashSubgraph',
  'hkx.ModlistScan',
  'hkx.AnimationIndex',
  'hkx.ExtractAnimationAsset',
  'hkx.CharacterCheck',
  'hkx.CharacterSavePlan',
  'hkx.CharacterSave',
  'settings.GetSettings',
  'settings.SaveSettings',
  'swf.AbcBlocks',
  'swf.AbcText',
  'swf.ActionTags',
  'swf.ArchiveSwfs',
  'swf.Characters',
  'swf.Frame',
  'swf.FrameLabels',
  'swf.PlacementMatrix',
  'swf.Placements',
  'swf.ReadEditText',
  'swf.State',
  'swf.Timeline',
]);

interface ResultCall {
  target: string;
  method: string;
  value: unknown;
  originalTarget?: string;
  originalMethod?: string;
  originalArgs?: unknown[];
}

/** Returns `undefined` to let the next adapter look at the call. */
type Adapter = (call: ResultCall) => unknown;

const backendReads: Adapter = ({ target, method, value, originalTarget, originalMethod, originalArgs }) => {
  if (target === 'backend' && originalMethod === 'GetRecordTree') return adaptRecordTree(value, originalArgs);
  if ((target === 'backend' || target === 'plugin') && method === 'GetConflictMatrix') {
    return adaptConflictMatrix(value, originalArgs?.[0]);
  }
  if (target !== 'backend') return undefined;
  if (method === 'GetRecordsOfType') return adaptRecordsOfType(value);
  const forCellViewer = originalTarget === 'cell' && originalMethod === 'GetPlugins';
  if (method === 'GetActivePlugins' && !forCellViewer) return adaptActivePlugins(value);
  return undefined;
};

const resolveAsset: Adapter = ({ target, method, value }) =>
  target === 'nif' && method === 'ResolveAsset' ? adaptResolveAsset(value) : undefined;

/** Rust copy and record-write status objects -> the classic message string. */
const statusMessage: Adapter = ({ target, method, value }) => {
  if (typeof value !== 'object') return undefined;
  const message = (value as { message?: unknown }).message;
  const writer = target === 'backend' || target === 'workspace';
  if (writer && (method === 'CopyAsOverride' || method === 'DeepCopyAsOverride') && typeof message === 'string') {
    return message;
  }
  if (!(writer || target === 'plugin') || !RECORD_WRITE_STATUS_METHODS.has(method) || Array.isArray(value)) {
    return undefined;
  }
  return typeof message === 'string' ? message : 'Saved.';
};

const recordsGrid: Adapter = ({ target, method, value }) =>
  target === 'backend' && method === 'GetRecordsGrid' ? adaptRecordsGrid(value) : undefined;

const cellListRequest = ({ originalTarget, originalMethod, originalArgs }: ResultCall): CellListRequest | null => {
  const first = originalArgs?.[0];
  if (originalTarget !== 'cell' || originalMethod !== 'ListCells') return null;
  return first && typeof first === 'object' && !Array.isArray(first) ? first as CellListRequest : null;
};

const objectReads: Adapter = call => {
  const { target, method, value } = call;
  if (target === 'records' && method === 'SearchRecords' && typeof value === 'object') return adaptSearchHits(value);
  if (target === 'cell' && method === 'ListCells' && typeof value === 'object') {
    return adaptCellList(value, cellListRequest(call));
  }
  return undefined;
};

const editorReads: Adapter = ({ target, method, value }) => {
  if (typeof value !== 'object') return undefined;
  if (target === 'material' && method === 'Inspect') return adaptMaterialInspect(value);
  if (target === 'cell' && (method === 'GetCellProperties' || method === 'GetWorldProperties')) {
    return adaptCellProperties(value);
  }
  if (target === 'save' && method === 'AnalyzeSave') return adaptSaveAnalysis(value);
  if (target === 'diagnostics' && method === 'AnalyzeCrashReport') return adaptCrashReport(value);
  return undefined;
};

/** Rust quest bare arrays -> wrapped classic shapes. */
const questArrays: Adapter = ({ target, method, value }) => {
  if (target !== 'quest') return undefined;
  if (method === 'GetQuestFragments') return adaptQuestFragments(value);
  if (!Array.isArray(value)) return undefined;
  if (method === 'GetQuestStages') return adaptQuestStructureFallback(method, { stages: value }) ?? undefined;
  if (method === 'GetQuestObjectives') return adaptQuestStructureFallback(method, { objectives: value }) ?? undefined;
  if (method === 'GetQuestAliases') return adaptQuestStructureFallback(method, { aliases: value }) ?? undefined;
  return undefined;
};

const classicReplies: Adapter = ({ target, method, value, originalArgs }) =>
  typeof value === 'object' ? adaptClassicReply(`${target}.${method}`, value, originalArgs) : undefined;

/** Run for any value, including a string reply. */
const ANY_VALUE_ADAPTERS: Adapter[] = [backendReads, resolveAsset, statusMessage, recordsGrid];
/** Run only once a string reply has been passed through. */
const STRUCTURED_ADAPTERS: Adapter[] = [objectReads, editorReads, questArrays, classicReplies];

function firstAdapted(adapters: Adapter[], call: ResultCall): unknown {
  for (const adapt of adapters) {
    const adapted = adapt(call);
    if (adapted !== undefined) return adapted;
  }
  return undefined;
}

export function normalizeRpcResult(
  target: string,
  method: string,
  value: unknown,
  originalTarget?: string,
  originalMethod?: string,
  originalArgs?: unknown[],
): unknown {
  if (value === null || value === undefined) return value;
  const call: ResultCall = { target, method, value, originalTarget, originalMethod, originalArgs };
  const early = firstAdapted(ANY_VALUE_ADAPTERS, call);
  if (early !== undefined) return early;
  if (typeof value === 'string') return value;
  const adapted = firstAdapted(STRUCTURED_ADAPTERS, call);
  if (adapted !== undefined) return adapted;
  if (JSON_STRING_TARGETS.has(target) || JSON_STRING_METHODS.has(`${target}.${method}`)) {
    return JSON.stringify(value);
  }
  return value;
}
