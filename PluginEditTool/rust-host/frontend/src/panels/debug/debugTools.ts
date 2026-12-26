import { getDebugTools } from '../../core/backend';
import { errorText } from '../../core/errors';

export type DiagStatus = 'pass' | 'fail' | 'skip' | 'unsupported' | 'unverified' | 'error';
export type EvidenceKind = 'structural' | 'real-game-data' | 'independent-reference' | 'observed-in-game';

export interface DiagSide {
  label: string;
  source: string;
  value: string;
}

export interface DiagResult {
  id: string;
  title: string;
  status: DiagStatus;
  evidence: EvidenceKind[];
  left: DiagSide | null;
  right: DiagSide | null;
  diffs: string[];
  detail: string;
  durationMs: number;
  outputs: string[];
}

export interface DiagContext {
  versions: { fo4ide: string; radicleAbi: string; commit: string };
  dataDir: string;
  mo2Profile: string;
  loadOrder: string[];
  assetRootsLowToHigh: string[];
  settings: Record<string, string>;
  gameBuild: string;
}

export interface DiagSummary {
  total: number;
  pass: number;
  fail: number;
  skip: number;
  unsupported: number;
  unverified: number;
  error: number;
  structuralOnly: number;
}

export type RunVerdict = 'fail' | 'cancelled' | 'unverified' | 'incomplete' | 'structural' | 'pass' | 'empty';

export interface RunRecord {
  runId: string;
  toolId: string;
  title: string;
  groupId: string;
  at: string;
  suiteId: string;
  results: DiagResult[];
  error: string;
  cancelled: boolean;
}

export interface NotRun {
  toolId: string;
  title: string;
  reason: string;
}

export interface SessionSummary extends DiagSummary {
  runs: number;
  notRun: number;
  verdicts: Record<RunVerdict, number>;
}

export interface DiagReportInput {
  context: DiagContext | null;
  results: DiagResult[];
  toolId?: string;
  error?: string;
  cancelled?: boolean;
  generatedAt?: string;
  runs?: RunRecord[];
  notRun?: NotRun[];
}

export const DIAG_STATUSES: readonly DiagStatus[] = ['pass', 'fail', 'skip', 'unsupported', 'unverified', 'error'];
export const EVIDENCE_KINDS: readonly EvidenceKind[] = ['structural', 'real-game-data', 'independent-reference', 'observed-in-game'];
export const STATUS_ORDER: readonly DiagStatus[] = ['fail', 'error', 'unverified', 'pass', 'skip', 'unsupported'];
export const CANCELLED_NOTE = 'Run was cancelled: results are partial';
export const STRUCTURAL_LABEL = 'structural only - not proof the game accepts it';
export const BANNER = 'Parser/structural checks do not prove Fallout 4 accepts a file. '
  + 'In-game behaviour is unverified unless an observed-in-game result is shown.';

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value);
const text = (value: unknown): string => (typeof value === 'string' ? value : '');
const num = (value: unknown): number => (typeof value === 'number' && Number.isFinite(value) ? value : 0);
const strings = (value: unknown): string[] =>
  Array.isArray(value) ? value.map(item => (typeof item === 'string' ? item : JSON.stringify(item))) : [];

function sideValue(value: unknown): string {
  if (typeof value === 'string') return value;
  if (value === undefined || value === null) return '';
  return typeof value === 'object' ? JSON.stringify(value) : String(value);
}

function parseSide(value: unknown): DiagSide | null {
  if (!isRecord(value)) return null;
  return { label: text(value.label), source: text(value.source), value: sideValue(value.value) };
}

function statusOf(value: unknown): DiagStatus {
  const lower = text(value).toLowerCase();
  return (DIAG_STATUSES as readonly string[]).includes(lower) ? lower as DiagStatus : 'unverified';
}

const MALFORMED: DiagResult = {
  id: '(no id)', title: '(no id)', status: 'unverified', evidence: [], left: null, right: null, diffs: [],
  detail: 'malformed row', durationMs: 0, outputs: [],
};

export function parseDiagResults(value: unknown): DiagResult[] {
  if (!Array.isArray(value)) return [];
  const results: DiagResult[] = [];
  for (const row of value) {
    const id = isRecord(row) ? text(row.id) : '';
    const title = isRecord(row) ? text(row.title) : '';
    if (!isRecord(row) || (!id && !title)) {
      results.push({ ...MALFORMED });
      continue;
    }
    const detail = text(row.detail);
    const evidence = strings(row.evidence).filter((kind): kind is EvidenceKind =>
      (EVIDENCE_KINDS as readonly string[]).includes(kind) && (kind !== 'observed-in-game' || detail.trim().length > 0));
    results.push({
      id: id || title, title: title || id, status: statusOf(row.status), evidence,
      left: parseSide(row.left), right: parseSide(row.right), diffs: strings(row.diffs),
      detail, durationMs: num(row.durationMs), outputs: strings(row.outputs),
    });
  }
  return results;
}

export const isStructuralOnly = (result: DiagResult): boolean =>
  result.status === 'pass' && result.evidence.every(kind => kind === 'structural');

export function summarise(results: DiagResult[]): DiagSummary {
  const summary: DiagSummary = { total: results.length, pass: 0, fail: 0, skip: 0, unsupported: 0, unverified: 0, error: 0, structuralOnly: 0 };
  for (const result of results) {
    summary[result.status] += 1;
    if (isStructuralOnly(result)) summary.structuralOnly += 1;
  }
  return summary;
}

export const VERDICT_LABELS: Record<RunVerdict, string> = {
  fail: 'FAIL', cancelled: 'CANCELLED', unverified: 'UNVERIFIED', incomplete: 'INCOMPLETE', structural: 'PASS (structural only)',
  pass: 'PASS', empty: 'NO RESULTS',
};

export const VERDICT_ORDER: readonly RunVerdict[] = ['fail', 'cancelled', 'unverified', 'incomplete', 'structural', 'pass', 'empty'];

export function runVerdict(run: Pick<RunRecord, 'results' | 'error' | 'cancelled'>): RunVerdict {
  const sum = summarise(run.results);
  if (run.error || sum.fail > 0 || sum.error > 0) return 'fail';
  if (run.cancelled) return 'cancelled';
  if (sum.unverified > 0) return 'unverified';
  if (sum.skip > 0 || sum.unsupported > 0) return 'incomplete';
  if (sum.pass === 0) return 'empty';
  return sum.structuralOnly === sum.pass ? 'structural' : 'pass';
}

export function aggregateVerdict(runs: RunRecord[], notRun: NotRun[]): RunVerdict {
  if (runs.length === 0) return 'empty';
  const worst = VERDICT_ORDER.find(verdict => verdict !== 'empty' && runs.some(run => runVerdict(run) === verdict)) ?? 'empty';
  const green = worst === 'pass' || worst === 'structural';
  return green && (notRun.length > 0 || runs.some(run => runVerdict(run) === 'empty')) ? 'incomplete' : worst;
}

export const flattenRuns = (runs: RunRecord[]): DiagResult[] =>
  runs.flatMap(run => run.results.map(result => ({ ...result, id: `${run.toolId}:${result.id}`, title: `[${run.title}] ${result.title}` })));

export function summariseRuns(runs: RunRecord[], notRun: NotRun[] = []): SessionSummary {
  const verdicts: Record<RunVerdict, number> = { fail: 0, cancelled: 0, unverified: 0, incomplete: 0, structural: 0, pass: 0, empty: 0 };
  for (const run of runs) verdicts[runVerdict(run)] += 1;
  return { ...summarise(flattenRuns(runs)), runs: runs.length, notRun: notRun.length, verdicts };
}

export function sessionReport(context: DiagContext | null, runs: RunRecord[], notRun: NotRun[], label: string): DiagReportInput {
  const ran = new Set(runs.map(run => run.toolId));
  const unrun = [...new Map(notRun.filter(item => !ran.has(item.toolId)).map(item => [item.toolId, item] as const)).values()];
  return {
    context, results: flattenRuns(runs), toolId: label, runs, notRun: unrun,
    error: runs.filter(run => run.error).map(run => `${run.title}: ${run.error}`).join('; '),
    cancelled: runs.some(run => run.cancelled),
  };
}

const SECRET_WORDS = 'token|secret|password|passwd|cookie|authorization|api[_-]?key|session[_-]?id|private[_-]?key|credential';
const SECRET_KEY = new RegExp(SECRET_WORDS, 'i');
const KEY_VALUE = new RegExp(`((?:${SECRET_WORDS})[\\w-]*["']?\\s*[:=]\\s*)("[^"]*"|'[^']*'|[^\\s,;&}]+)`, 'gi');
const WINDOWS_PROFILE = /[A-Za-z]:[\\/]+Users[\\/]+[^\\/"'<>|,;\r\n]+/gi;
const UNC_PROFILE = /\\\\[^\\\s"'<>|]+\\[^\\\s"'<>|]+\\(?:Users|home)\\[^\\/"'<>|,;\r\n]+/gi;
const POSIX_PROFILE = /(^|[\s"'=([<,;:/])\/(?:Users|home)\/[^/\s"']+/g;
const BEARER = /\bBearer\s+[A-Za-z0-9._~+/=-]+/gi;
const HEADER_LINE = /\b((?:Set-|Proxy-)?(?:Cookie|Authorization)["']?\s*:\s*)[^\r\n]*/gi;
const JWT = /\beyJ[\w-]{8,}\.[\w-]{8,}\.[\w-]*/g;
const URL_TOKEN = /([?&#]t=)[^&\s#"']+/gi;
const REDACTED = '[redacted]';
const PROFILE = '%USERPROFILE%';

export function redactText(value: string): string {
  return value
    .replace(UNC_PROFILE, PROFILE)
    .replace(WINDOWS_PROFILE, PROFILE)
    .replace(POSIX_PROFILE, `$1${PROFILE}`)
    .replace(BEARER, `Bearer ${REDACTED}`)
    .replace(HEADER_LINE, `$1${REDACTED}`)
    .replace(JWT, REDACTED)
    .replace(URL_TOKEN, `$1${REDACTED}`)
    .replace(KEY_VALUE, `$1${REDACTED}`);
}

export const redactSetting = (key: string, value: string): string =>
  SECRET_KEY.test(key) ? REDACTED : redactText(value);

const SECTION_TITLES: Record<DiagStatus, string> = {
  fail: 'FAILED', error: 'ERRORS', unverified: 'UNVERIFIED', pass: 'PASSED',
  skip: 'SKIPPED (not passed)', unsupported: 'UNSUPPORTED (not passed)',
};

function sideLine(name: string, side: DiagSide | null): string {
  return side ? `  ${name}: ${side.label} [${side.source}] = ${side.value}` : `  ${name}: (none)`;
}

function resultLines(result: DiagResult): string[] {
  const lines = [`[${result.status.toUpperCase()}] ${result.title} (${result.id})`,
    `  evidence: ${result.evidence.join(', ') || '(none)'}`];
  if (isStructuralOnly(result)) lines.push(`  ${STRUCTURAL_LABEL}`);
  if (result.left || result.right) lines.push(sideLine('left', result.left), sideLine('right', result.right));
  if (result.diffs.length > 0) lines.push('  diffs:', ...result.diffs.map(diff => `    - ${diff}`));
  if (result.detail) lines.push(`  detail: ${result.detail}`);
  if (result.outputs.length > 0) lines.push('  outputs:', ...result.outputs.map(path => `    - ${path}`));
  if (result.durationMs > 0) lines.push(`  duration: ${result.durationMs} ms`);
  return lines;
}

function contextLines(context: DiagContext | null): string[] {
  if (!context) return ['Context: (not loaded)'];
  const lines = [
    `FO4IDE version: ${context.versions.fo4ide || '(unknown)'}`,
    `Build commit: ${context.versions.commit || '(unknown)'}`,
    `Radicle ABI: ${context.versions.radicleAbi || '(unknown)'}`,
    `Game build: ${context.gameBuild || '(unknown)'}`,
    `Fallout 4 data dir: ${context.dataDir || '(unknown)'}`,
    `MO2 profile: ${context.mo2Profile || '(none)'}`,
    `Load order (${context.loadOrder.length}):`,
    ...context.loadOrder.map((name, index) => `  ${index + 1}. ${name}`),
    `Asset roots, low to high priority (${context.assetRootsLowToHigh.length}):`,
    ...context.assetRootsLowToHigh.map((root, index) => `  ${index + 1}. ${root}`),
    'Settings:',
  ];
  const keys = Object.keys(context.settings).sort();
  lines.push(...(keys.length > 0 ? keys.map(key => `  ${key}: ${redactSetting(key, context.settings[key])}`) : ['  (none)']));
  return lines;
}

export function diagReportText(input: DiagReportInput): string {
  const { context, results } = input;
  const summary = summarise(results);
  const lines = [
    'FO4IDE diagnostic report',
    `Generated: ${input.generatedAt ?? new Date().toISOString()}`,
    ...(input.toolId ? [`Checks run: ${input.toolId}`] : []),
    BANNER, '', '== Context ==', ...contextLines(context), '',
    '== Summary ==',
    `Passed: ${summary.pass} (structural only: ${summary.structuralOnly})`,
    `Failed: ${summary.fail}`, `Errors: ${summary.error}`, `Unverified: ${summary.unverified}`,
    `Skipped: ${summary.skip}`, `Unsupported: ${summary.unsupported}`,
  ];
  if (input.cancelled) lines.push(CANCELLED_NOTE);
  if (input.error) lines.push(`Run error: ${input.error}`);
  if (input.runs) {
    lines.push('', `== RUNS (${input.runs.length}) ==`,
      ...input.runs.map(run => `[${VERDICT_LABELS[runVerdict(run)]}] ${run.title} (${run.toolId}) run ${run.runId}`));
  }
  if (input.notRun && input.notRun.length > 0) {
    lines.push('', `== NOT RUN (${input.notRun.length}) ==`, 'Tools that did not run are not passes.',
      ...input.notRun.map(item => `- ${item.title} (${item.toolId}): ${item.reason}`));
  }
  for (const status of STATUS_ORDER) {
    const rows = results.filter(result => result.status === status);
    if (rows.length === 0) continue;
    lines.push('', `== ${SECTION_TITLES[status]} (${rows.length}) ==`);
    for (const row of rows) lines.push(...resultLines(row));
  }
  return redactText(lines.join('\n'));
}

export function diagReportJson(input: DiagReportInput): string {
  const grouped = Object.fromEntries(STATUS_ORDER.map(status => [status,
    input.results.filter(result => result.status === status)
      .map(result => ({ ...result, structuralOnly: isStructuralOnly(result) }))]));
  const report = {
    generatedAt: input.generatedAt ?? new Date().toISOString(),
    banner: BANNER,
    toolId: input.toolId ?? '',
    error: input.error ?? '',
    cancelled: input.cancelled === true,
    note: input.cancelled ? CANCELLED_NOTE : '',
    context: input.context,
    summary: summarise(input.results),
    runs: (input.runs ?? []).map(run => ({ runId: run.runId, toolId: run.toolId, title: run.title, verdict: runVerdict(run), error: run.error, cancelled: run.cancelled })),
    notRun: input.notRun ?? [],
    results: grouped,
  };
  return JSON.stringify(report, (key, value: unknown) => {
    if (SECRET_KEY.test(key) && value !== null && typeof value !== 'boolean') return REDACTED;
    return typeof value === 'string' ? redactText(value) : value;
  }, 2);
}

export type ParamKind = 'plugin' | 'asset' | 'dir' | 'text';
export type InventoryStatus = 'integrated' | 'available' | 'gap';

export interface ToolParam {
  name: string;
  label: string;
  kind: ParamKind;
  required: boolean;
}

export interface ToolInfo {
  id: string;
  title: string;
  description: string;
  readOnly: boolean;
  writes: boolean;
  needsOutputDir: boolean;
  expensive: boolean;
  cancellable: boolean;
  available: boolean;
  unavailableReason: string;
  evidence: EvidenceKind[];
  params: ToolParam[];
}

export interface ToolGroup {
  id: string;
  title: string;
  tools: ToolInfo[];
}

export interface InventoryRow {
  area: string;
  capability: string;
  status: InventoryStatus;
  toolId: string;
  note: string;
}

export interface ToolList {
  groups: ToolGroup[];
  inventory: InventoryRow[];
}

export interface ToolProgress {
  done: number;
  total: number;
  text: string;
}

export interface ToolStatus {
  active: boolean;
  cancelled: boolean;
  runId: string;
  toolId: string;
  progress: ToolProgress;
  results: DiagResult[];
  error: string;
  finishedAt?: string;
}

const idText = (value: unknown): string => (typeof value === 'number' && Number.isFinite(value) ? String(value) : text(value));
const records = (value: unknown): Record<string, unknown>[] => (Array.isArray(value) ? value.filter(isRecord) : []);

const PARAM_KINDS: readonly string[] = ['plugin', 'asset', 'dir', 'text'];
const INVENTORY_STATUSES: readonly string[] = ['integrated', 'available', 'gap'];

function parseJson(raw: string, what: string): Record<string, unknown> {
  let parsed: unknown;
  try {
    parsed = JSON.parse(raw);
  } catch {
    throw new Error(`${what}: the host did not return JSON`);
  }
  if (!isRecord(parsed)) throw new Error(`${what}: expected an object`);
  return parsed;
}

export function parseContext(raw: string): DiagContext {
  const parsed = parseJson(raw, 'Debug tools context');
  const versions = isRecord(parsed.versions) ? parsed.versions : {};
  const settings: Record<string, string> = {};
  if (isRecord(parsed.settings)) {
    for (const [key, value] of Object.entries(parsed.settings)) settings[key] = typeof value === 'string' ? value : JSON.stringify(value);
  }
  return {
    versions: { fo4ide: text(versions.fo4ide), radicleAbi: text(versions.radicleAbi), commit: text(versions.commit) },
    dataDir: text(parsed.dataDir),
    mo2Profile: text(parsed.mo2Profile),
    loadOrder: strings(parsed.loadOrder),
    assetRootsLowToHigh: strings(parsed.assetRootsLowToHigh),
    settings,
    gameBuild: text(parsed.gameBuild),
  };
}

function parseTool(row: Record<string, unknown>): ToolInfo {
  const writes = row.writes === true;
  return {
    id: text(row.id),
    title: text(row.title) || text(row.id),
    description: text(row.description),
    readOnly: row.readOnly === true && !writes,
    writes,
    needsOutputDir: row.needsOutputDir === true,
    expensive: row.expensive === true,
    cancellable: row.cancellable === true,
    available: row.available === true,
    unavailableReason: text(row.unavailableReason),
    evidence: strings(row.evidence).filter((kind): kind is EvidenceKind => (EVIDENCE_KINDS as readonly string[]).includes(kind)),
    params: records(row.params).map(param => ({
      name: text(param.name),
      label: text(param.label) || text(param.name),
      kind: (PARAM_KINDS.includes(text(param.kind)) ? text(param.kind) : 'text') as ParamKind,
      required: param.required === true,
    })).filter(param => param.name.length > 0),
  };
}

export function parseToolList(raw: string): ToolList {
  const parsed = parseJson(raw, 'Debug tools list');
  return {
    groups: records(parsed.groups).map(group => ({
      id: text(group.id),
      title: text(group.title) || text(group.id),
      tools: records(group.tools).map(parseTool).filter(tool => tool.id.length > 0),
    })),
    inventory: records(parsed.inventory).map(row => ({
      area: text(row.area),
      capability: text(row.capability),
      status: (INVENTORY_STATUSES.includes(text(row.status)) ? text(row.status) : 'gap') as InventoryStatus,
      toolId: text(row.toolId),
      note: text(row.note),
    })),
  };
}

export function parseToolStatus(raw: string): ToolStatus {
  const parsed = parseJson(raw, 'Debug tools status');
  const progress = isRecord(parsed.progress) ? parsed.progress : {};
  return {
    active: parsed.active === true,
    runId: idText(parsed.runId),
    cancelled: parsed.cancelled === true,
    toolId: text(parsed.toolId),
    progress: { done: num(progress.done), total: num(progress.total), text: text(progress.text) },
    results: parseDiagResults(parsed.results),
    error: text(parsed.error),
    finishedAt: text(parsed.finishedAt),
  };
}

export function parseRunId(raw: string): string {
  const runId = idText(parseJson(raw, 'Debug tools start').runId);
  if (!runId) throw new Error('Debug tools start: the host returned no runId');
  return runId;
}

export function debugToolsHost() {
  const host = getDebugTools();
  if (!host) throw new Error('Debug tools are not available: this FO4IDE host has no debugTools object');
  return host;
}

export async function debugToolsProblem(): Promise<string> {
  try {
    const host = getDebugTools();
    if (!host) return 'this FO4IDE host has no debugTools object';
    await host.Status();
    return '';
  } catch (e) {
    return errorText(e);
  }
}

export const loadContext = async () => parseContext(await debugToolsHost().Context());
export const loadList = async () => parseToolList(await debugToolsHost().List());
export const loadStatus = async () => parseToolStatus(await debugToolsHost().Status());
export const startRun = async (toolId: string, params: Record<string, string>) =>
  parseRunId(await debugToolsHost().Start(toolId, JSON.stringify(params)));
export const cancelRun = async (): Promise<boolean> =>
  parseJson(await debugToolsHost().Cancel(), 'Debug tools cancel').cancelled === true;

const normPath = (value: string) => value.trim().replace(/\\/g, '/').replace(/^\/\/[?.]\/UNC\//i, '//').replace(/^\/\/[?.]\//, '').replace(/\/+/g, '/').replace(/\/$/, '').toLowerCase();

export function insideDir(path: string, dir: string): boolean {
  const target = normPath(path);
  const root = normPath(dir);
  return root.length > 0 && (target === root || target.startsWith(`${root}/`));
}

const isAbsolutePath = (path: string) => /^[A-Za-z]:[\\/]/.test(path) || /^\\\\[^\\]/.test(path) || path.startsWith('/');

export function outputDirProblem(path: string, dataDir: string): string {
  if (!isAbsolutePath(path)) return 'the output folder must be an absolute path (drive letter, UNC or leading /)';
  if (path.split(/[\\/]+/).includes('..')) return "the output folder must not contain '..'";
  if (!dataDir.trim()) return 'the Fallout 4 Data folder is unknown, so the output folder cannot be checked';
  if (insideDir(path, dataDir)) return 'the output folder must not be the Fallout 4 Data folder';
  return '';
}

export const isDryRun = (tool: ToolInfo): boolean => /dry[\s._-]?run/i.test(`${tool.id} ${tool.title}`);

export function filterGroups(groups: ToolGroup[], query: string): ToolGroup[] {
  const needle = query.trim().toLowerCase();
  if (!needle) return groups;
  const has = (value: string) => value.toLowerCase().includes(needle);
  return groups
    .map(group => (has(group.title) || has(group.id) ? group
      : { ...group, tools: group.tools.filter(tool => has(tool.id) || has(tool.title) || has(tool.description)) }))
    .filter(group => group.tools.length > 0);
}

export interface SuitePlan {
  tools: ToolInfo[];
  notRun: NotRun[];
}

export function planSuite(tools: ToolInfo[], blockReason: (tool: ToolInfo) => string, includeExpensive: boolean): SuitePlan {
  const plan: SuitePlan = { tools: [], notRun: [] };
  for (const tool of tools) {
    const skip = (reason: string) => plan.notRun.push({ toolId: tool.id, title: tool.title, reason });
    if (tool.writes || !tool.readOnly) skip('writes or is not read-only: a suite never runs it');
    else if (tool.needsOutputDir) skip('needs an output folder: run it by hand');
    else if (blockReason(tool)) skip(blockReason(tool));
    else if (tool.expensive && !includeExpensive) skip('expensive: tick "Include expensive tools" to run it');
    else plan.tools.push(tool);
  }
  return plan;
}

export interface QueueHooks {
  start: (tool: ToolInfo) => Promise<RunRecord | null>;
  stopped: () => boolean;
}

export interface QueueOutcome {
  records: RunRecord[];
  notRun: NotRun[];
  stopped: boolean;
}

export async function runQueue(tools: ToolInfo[], hooks: QueueHooks): Promise<QueueOutcome> {
  const outcome: QueueOutcome = { records: [], notRun: [], stopped: false };
  const rest = (from: number, reason: string, byStop = false) => {
    const left = tools.slice(from);
    for (const tool of left) outcome.notRun.push({ toolId: tool.id, title: tool.title, reason });
    if (byStop && left.length > 0) outcome.stopped = true;
  };
  for (let i = 0; i < tools.length; i += 1) {
    if (hooks.stopped()) { rest(i, 'the queue was cancelled before this tool started', true); break; }
    let record: RunRecord | null;
    try {
      record = await hooks.start(tools[i]);
    } catch (e) {
      outcome.notRun.push({ toolId: tools[i].id, title: tools[i].title, reason: `could not start: ${errorText(e)}` });
      continue;
    }
    if (!record) { rest(i, 'the run did not report back, so the queue stopped'); break; }
    outcome.records.push(record);
    if (record.cancelled) { rest(i + 1, 'the previous tool was cancelled, so the queue stopped', true); break; }
  }
  return outcome;
}

export const SAMPLE_PATHS: Record<string, readonly string[]> = {
  nif: [
    'Meshes\\Architecture\\Buildings\\BldConcWall01.nif',
    'Meshes\\Props\\WoodCrate01.nif',
    'Meshes\\Actors\\Character\\CharacterAssets\\MaleHead.nif',
  ],
  dds: [
    'Textures\\Architecture\\Buildings\\BldConcWall01_d.DDS',
    'Textures\\Interface\\Objects\\PipBoy01_d.DDS',
  ],
  pex: [
    'Scripts\\ObjectReference.pex',
    'Scripts\\Actor.pex',
    'Scripts\\Quest.pex',
  ],
  strings: [
    'Strings\\Fallout4_en.STRINGS',
    'Strings\\Fallout4_en.DLSTRINGS',
    'Strings\\Fallout4_en.ILSTRINGS',
  ],
  sound: [
    'Sound\\FX\\UI\\UI_PipBoy_OK.wav',
    'Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\0001D2A8_1.fuz',
  ],
  asset: [
    'Meshes\\Architecture\\Buildings\\BldConcWall01.nif',
    'Textures\\Architecture\\Buildings\\BldConcWall01_d.DDS',
    'Scripts\\ObjectReference.pex',
    'Strings\\Fallout4_en.STRINGS',
  ],
};

export function sampleBucket(toolId: string, param: ToolParam): string {
  if (toolId === 'nif.verify' || toolId === 'nif.roundtrip' || /\bnif\b/i.test(param.label)) return 'nif';
  if (toolId === 'dds.inspect' || /\bdds\b/i.test(param.label)) return 'dds';
  if (toolId === 'pex.inspect' || /\bpex\b/i.test(param.label)) return 'pex';
  if (toolId === 'strings.inspect' || /\bstring/i.test(param.label)) return 'strings';
  if (toolId === 'audio.inspect' || /\bsound\b|\baudio\b/i.test(param.label)) return 'sound';
  return 'asset';
}

function defaultPlugin(loadOrder: string[]): string {
  if (loadOrder.length === 0) return '';
  const fallout4 = loadOrder.find(name => name.toLowerCase() === 'fallout4.esm');
  return fallout4 ?? loadOrder[0];
}

function defaultParamValue(tool: ToolInfo, param: ToolParam, context: DiagContext | null): string {
  if (!param.required) return '';
  if (param.kind === 'plugin') return defaultPlugin(context?.loadOrder ?? []);
  if (param.name === 'world' || /worldspace/i.test(param.label)) return 'Commonwealth';
  if (param.name === 'cell' || /cell form key/i.test(param.label)) return '0000DD6B:Fallout4.esm';
  if (param.name === 'family') return 'KEYM';
  if (param.kind === 'asset') return SAMPLE_PATHS[sampleBucket(tool.id, param)]?.[0] ?? '';
  return '';
}

export function mergeDefaultValues(
  prev: Record<string, string>,
  tools: ToolInfo[],
  context: DiagContext | null,
): Record<string, string> {
  let next: Record<string, string> | null = null;
  for (const tool of tools) {
    for (const param of tool.params) {
      const key = `${tool.id}|${param.name}`;
      if (prev[key] !== undefined) continue;
      const fallback = defaultParamValue(tool, param, context);
      if (!fallback) continue;
      if (!next) next = { ...prev };
      next[key] = fallback;
    }
  }
  return next ?? prev;
}

export function formatElapsed(seconds: number): string {
  if (seconds < 60) return `${seconds}s`;
  const mins = Math.floor(seconds / 60);
  const rem = seconds % 60;
  return `${mins}m ${String(rem).padStart(2, '0')}s`;
}
