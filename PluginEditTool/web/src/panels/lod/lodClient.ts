import { getLod } from '../../core/backend';

export interface LodWorld {
  name: string;
  southwestX: number;
  southwestY: number;
  stride: number;
  levelMin: number;
  levelMax: number;
}

export interface LodTilePlan {
  world: string;
  kind: string;
  level: number;
  x: number;
  y: number;
  inputs: number;
  rebuild: boolean;
}

export interface LodPlan {
  plan: LodTilePlan[];
  ledger: string;
  commit: string;
}

export const isNumber = (value: unknown): value is number => typeof value === 'number' && Number.isFinite(value);

export const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value);

export function hostFailure(text: string): string | null {
  return text.startsWith('Error:') ? text.slice('Error:'.length).trim() : null;
}

export interface LodCandidateSkip {
  reason: string;
  count: number;
}

export interface LodCandidates {
  world: string;
  level: number;
  tiles: number;
  referencesSeen: number;
  included: number;
  skipped: LodCandidateSkip[];
}

export function parseCandidates(text: string): LodCandidates {
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  const parsed: unknown = JSON.parse(text);
  if (!isRecord(parsed)) throw new Error('LOD candidates: expected an object');
  const counts = isRecord(parsed.counts) ? parsed.counts : {};
  const rawSkipped = isRecord(counts.skipped) ? counts.skipped : {};
  const skipped = Object.entries(rawSkipped)
    .filter((entry): entry is [string, number] => isNumber(entry[1]) && entry[1] > 0)
    .map(([reason, count]): LodCandidateSkip => ({ reason, count }));
  const raw = Array.isArray(parsed.candidates) ? parsed.candidates : [];
  for (const [index, entry] of raw.entries()) {
    if (!isRecord(entry) || typeof entry.reference !== 'string' || entry.reference.length === 0) {
      throw new Error('LOD candidates: entry ' + String(index) + ' is missing its reference');
    }
  }
  return {
    world: typeof parsed.world === 'string' ? parsed.world : '',
    level: isNumber(parsed.level) ? parsed.level : 0,
    tiles: isNumber(parsed.tiles) ? parsed.tiles : 0,
    referencesSeen: isNumber(counts.referencesSeen) ? counts.referencesSeen : 0,
    included: isNumber(counts.included) ? counts.included : 0,
    skipped,
  };
}

export async function listCandidates(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  world: string,
  level: number,
): Promise<LodCandidates> {
  return parseCandidates(await lodHost().Candidates(pluginPaths, dataDir, archivePaths, world, level));
}

export function describeCandidates(candidates: LodCandidates): string {
  return String(candidates.included) + ' of ' + String(candidates.referencesSeen) + ' reference(s) enter ' +
    String(candidates.tiles) + ' tile(s)';
}

export function parseWorlds(text: string): LodWorld[] {
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  const parsed: unknown = JSON.parse(text);
  if (!Array.isArray(parsed)) throw new Error('LOD worlds: expected an array');
  return parsed.map((entry: unknown, index: number) => {
    if (!isRecord(entry) || typeof entry.name !== 'string' || !isNumber(entry.stride)) {
      throw new Error('LOD worlds: entry ' + String(index) + ' is missing name or stride');
    }
    return {
      name: entry.name,
      southwestX: isNumber(entry.southwestX) ? entry.southwestX : 0,
      southwestY: isNumber(entry.southwestY) ? entry.southwestY : 0,
      stride: entry.stride,
      levelMin: isNumber(entry.levelMin) ? entry.levelMin : 0,
      levelMax: isNumber(entry.levelMax) ? entry.levelMax : 0,
    };
  });
}

export function parsePlan(text: string): LodPlan {
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  const parsed: unknown = JSON.parse(text);
  if (!isRecord(parsed)) throw new Error('LOD plan: expected an object');
  const rawPlan = Array.isArray(parsed.plan) ? parsed.plan : [];
  const plan = rawPlan.map((entry: unknown, index: number) => {
    if (!isRecord(entry) || typeof entry.world !== 'string' || !isNumber(entry.level)) {
      throw new Error('LOD plan: entry ' + String(index) + ' is missing world or level');
    }
    return {
      world: entry.world,
      kind: typeof entry.kind === 'string' ? entry.kind : 'terrain',
      level: entry.level,
      x: isNumber(entry.x) ? entry.x : 0,
      y: isNumber(entry.y) ? entry.y : 0,
      inputs: isNumber(entry.inputs) ? entry.inputs : 0,
      rebuild: entry.rebuild === true,
    };
  });
  return {
    plan,
    ledger: typeof parsed.ledger === 'string' ? parsed.ledger : '',
    commit: typeof parsed.commit === 'string' ? parsed.commit : '',
  };
}

export function lodHost() {
  const lod = getLod();
  if (!lod) throw new Error('LOD host is unavailable');
  return lod;
}

export async function loadWorlds(pluginPaths: string, dataDir: string, archivePaths: string): Promise<LodWorld[]> {
  return parseWorlds(await lodHost().Worlds(pluginPaths, dataDir, archivePaths));
}

export async function planRebakes(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  ledgerText: string,
): Promise<LodPlan> {
  return parsePlan(await lodHost().Plan(pluginPaths, dataDir, archivePaths, ledgerText));
}

export async function commitLedger(ledgerText: string, commitText: string): Promise<string> {
  const text = await lodHost().Commit(ledgerText, commitText);
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  return text;
}

export async function previewTile(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  world: string,
  level: number,
  x: number,
  y: number,
  object: boolean,
): Promise<string> {
  const text = await lodHost().Preview(pluginPaths, dataDir, archivePaths, world, level, x, y, object);
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  return text;
}

export function sameWorld(a: string, b: string): boolean {
  return a.toLowerCase() === b.toLowerCase();
}

export function describeProgress(total: number, rebuilt: number): string {
  if (total <= 0) return 'no tiles';
  return String(rebuilt) + ' of ' + String(total) + ' tile(s) need a rebake';
}

export function levelOptions(world: LodWorld | null): number[] {
  if (!world) return [];
  const highest = world.levelMax > 0 ? world.levelMax : Math.max(world.levelMin, 4);
  let level = 4;
  while (level < world.levelMin) level *= 2;
  const levels: number[] = [];
  for (; level <= highest; level *= 2) levels.push(level);
  return levels.length > 0 ? levels : [Math.max(world.levelMin, 4)];
}

export function tilesFor(plan: LodPlan | null, world: string, level: number): LodTilePlan[] {
  if (!plan || !world) return [];
  return plan.plan.filter(tile => sameWorld(tile.world, world) && tile.level === level);
}

export function tileKey(tile: LodTilePlan): string {
  return `${tile.kind}:${tile.level}:${tile.x}:${tile.y}`;
}

export interface LodVerifyTile {
  world: string;
  kind: string;
  level: number;
  x: number;
  y: number;
  state: string;
  local: string;
  ledger: string;
  bytes: number;
  inArchive: boolean;
}

export interface LodVerifyTexture {
  world: string;
  kind: string;
  map: string;
  state: string;
  ledger: string;
  bytes: number;
}

export interface LodVerifyReport {
  missing: number;
  partial: number;
  ok: number;
  stale: number;
  unverified: number;
  empty: number;
  texturesOk: number;
  texturesMissing: number;
  texturesStale: number;
  texturesUnverified: number;
  tiles: LodVerifyTile[];
  textures: LodVerifyTexture[];
}

export function parseVerify(text: string): LodVerifyReport {
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  const parsed: unknown = JSON.parse(text);
  if (!isRecord(parsed)) throw new Error('LOD verify: expected an object');
  const count = (value: unknown) => (isNumber(value) ? value : 0);
  const rawTiles = Array.isArray(parsed.tiles) ? parsed.tiles : [];
  const tiles = rawTiles.filter(isRecord).map((tile, index): LodVerifyTile => {
    if (typeof tile.world !== 'string' || typeof tile.state !== 'string') {
      throw new Error('LOD verify: tile ' + String(index) + ' is missing world or state');
    }
    return {
      world: tile.world,
      kind: typeof tile.kind === 'string' ? tile.kind : 'terrain',
      level: count(tile.level),
      x: count(tile.x),
      y: count(tile.y),
      state: tile.state,
      local: typeof tile.local === 'string' ? tile.local : 'unknown',
      ledger: typeof tile.ledger === 'string' ? tile.ledger : 'stale',
      bytes: count(tile.bytes),
      inArchive: tile.inArchive === true,
    };
  });
  const rawTextures = Array.isArray(parsed.textures) ? parsed.textures : [];
  const textures = rawTextures.filter(isRecord).map((texture, index): LodVerifyTexture => {
    if (typeof texture.world !== 'string' || typeof texture.map !== 'string') {
      throw new Error('LOD verify: texture ' + String(index) + ' is missing world or map');
    }
    return {
      world: texture.world,
      kind: typeof texture.kind === 'string' ? texture.kind : 'texture',
      map: texture.map,
      state: typeof texture.state === 'string' ? texture.state : 'unknown',
      ledger: typeof texture.ledger === 'string' ? texture.ledger : 'stale',
      bytes: count(texture.bytes),
    };
  });
  return {
    missing: count(parsed.missing),
    partial: count(parsed.partial),
    ok: count(parsed.ok),
    stale: count(parsed.stale),
    unverified: count(parsed.unverified),
    empty: count(parsed.empty),
    texturesOk: count(parsed.texturesOk),
    texturesMissing: count(parsed.texturesMissing),
    texturesStale: count(parsed.texturesStale),
    texturesUnverified: count(parsed.texturesUnverified),
    tiles,
    textures,
  };
}

export async function verifyTiles(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  ledgerText: string,
): Promise<LodVerifyReport> {
  return parseVerify(await lodHost().Verify(pluginPaths, dataDir, archivePaths, ledgerText));
}

export async function verifyWorldTiles(pluginPaths: string, dataDir: string, archivePaths: string, world: string,
                                       ledgerText: string): Promise<LodVerifyReport> {
  return parseVerify(await lodHost().VerifyWorld(pluginPaths, dataDir, archivePaths, world, ledgerText));
}

export function describeVerify(report: LodVerifyReport): string {
  const parts = [String(report.ok) + ' ok'];
  if (report.missing > 0) parts.push(String(report.missing) + ' missing');
  if (report.partial > 0) parts.push(String(report.partial) + ' partial');
  if (report.stale > 0) parts.push(String(report.stale) + ' stale');
  if (report.unverified > 0) parts.push(String(report.unverified) + ' unverified');
  if (report.empty > 0) parts.push(String(report.empty) + ' empty');
  if (report.texturesMissing > 0) parts.push(String(report.texturesMissing) + ' atlas map(s) missing');
  if (report.texturesStale > 0) parts.push(String(report.texturesStale) + ' atlas map(s) stale');
  return parts.join(', ');
}

export function verifyProblems(report: LodVerifyReport): LodVerifyTile[] {
  return report.tiles.filter(tile => tile.state !== 'ok' && tile.state !== 'empty' && tile.state !== 'shipped');
}

export interface LodGeneratedTile {
  world: string;
  kind: string;
  level: number;
  x: number;
  y: number;
  status: string;
  bytes: number;
  error: string;
}

export interface LodObjectDrop {
  reason: string;
  count: number;
}

export interface LodGeneratedTexture {
  world: string;
  kind: string;
  map: string;
  side: number;
  status: string;
  bytes: number;
  error: string;
}

export interface LodGenerateReport {
  apply: boolean;
  cancelled: boolean;
  written: number;
  wouldWrite: number;
  unsupportedCandidates: number;
  objectDrops: LodObjectDrop[];
  failed: number;
  unreadableWorlds: number;
  empty: number;
  atlasEntries: number;
  atlasMissingTextures: number;
  atlasClampedShapes: number;
  objectMissingMeshes: number;
  objectDroppedTriangles: number;
  texturesWritten: number;
  texturesSkipped: number;
  terrainTexturesWritten: number;
  terrainTexturesSkipped: number;
  terrainTexturesEmpty: number;
  objectsSkipped: string;
  textures: LodGeneratedTexture[];
  tiles: LodGeneratedTile[];
}

export interface LodGenerateResult {
  report: LodGenerateReport;
  ledger: string;
}

export function parseGenerate(text: string): LodGenerateResult {
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  const parsed: unknown = JSON.parse(text);
  if (!isRecord(parsed) || !isRecord(parsed.report)) throw new Error('LOD generate: expected a report');
  if (typeof parsed.ledger !== 'string') throw new Error('LOD generate: expected a ledger');
  const raw = parsed.report;
  const count = (value: unknown) => (isNumber(value) ? value : 0);
  const objectDrops = (isRecord(raw.objectDrops) ? Object.entries(raw.objectDrops) : [])
    .filter((entry): entry is [string, number] => isNumber(entry[1]) && entry[1] > 0)
    .map(([reason, value]): LodObjectDrop => ({ reason, count: value }));
  const rawTextures = Array.isArray(raw.textures) ? raw.textures : [];
  const textures = rawTextures.filter(isRecord).map((texture): LodGeneratedTexture => ({
    world: typeof texture.world === 'string' ? texture.world : '',
    kind: typeof texture.kind === 'string' ? texture.kind : 'texture',
    map: typeof texture.map === 'string' ? texture.map : 'atlas',
    side: count(texture.side),
    status: typeof texture.status === 'string' ? texture.status : 'unknown',
    bytes: count(texture.bytes),
    error: typeof texture.error === 'string' ? texture.error : '',
  }));
  const rawTiles = Array.isArray(raw.tiles) ? raw.tiles : [];
  const tiles = rawTiles.filter(isRecord).map((tile): LodGeneratedTile => ({
    world: typeof tile.world === 'string' ? tile.world : '',
    kind: typeof tile.kind === 'string' ? tile.kind : 'terrain',
    level: count(tile.level),
    x: count(tile.x),
    y: count(tile.y),
    status: typeof tile.status === 'string' ? tile.status : 'unknown',
    bytes: count(tile.bytes),
    error: typeof tile.error === 'string' ? tile.error : '',
  }));
  return {
    report: {
      apply: raw.apply === true,
      cancelled: raw.cancelled === true,
      written: count(raw.written),
      wouldWrite: count(raw.wouldWrite),
      unsupportedCandidates: count(raw.unsupportedCandidates),
      objectDrops,
      failed: count(raw.failed),
      unreadableWorlds: count(raw.unreadableWorlds),
      empty: count(raw.empty),
      atlasEntries: count(raw.atlasEntries),
      atlasMissingTextures: count(raw.atlasMissingTextures),
      atlasClampedShapes: count(raw.atlasClampedShapes),
      objectMissingMeshes: count(raw.objectMissingMeshes),
      objectDroppedTriangles: count(raw.objectDroppedTriangles),
      texturesWritten: count(raw.texturesWritten),
      texturesSkipped: count(raw.texturesSkipped),
      terrainTexturesWritten: count(raw.terrainTexturesWritten),
      terrainTexturesSkipped: count(raw.terrainTexturesSkipped),
      terrainTexturesEmpty: count(raw.terrainTexturesEmpty),
      objectsSkipped: typeof raw.objectsSkipped === 'string' ? raw.objectsSkipped : '',
      textures,
      tiles,
    },
    ledger: parsed.ledger,
  };
}

export async function generateTiles(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  ledgerText: string,
  apply: boolean,
): Promise<LodGenerateResult> {
  return parseGenerate(await lodHost().Generate(pluginPaths, dataDir, archivePaths, ledgerText, apply));
}

export async function generateWorldTiles(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  world: string,
  ledgerText: string,
  apply: boolean,
): Promise<LodGenerateResult> {
  return parseGenerate(await lodHost().GenerateWorld(pluginPaths, dataDir, archivePaths, world, ledgerText, apply));
}

export interface LodScopedProgress {
  done: number;
  total: number;
  kind: string;
  level: number;
}

export function parseProgress(text: string): LodScopedProgress {
  const failure = hostFailure(text);
  if (failure !== null) throw new Error(failure);
  const parsed: unknown = JSON.parse(text);
  if (!isRecord(parsed)) throw new Error('LOD progress: expected an object');
  const count = (value: unknown) => (isNumber(value) ? value : 0);
  return {
    done: count(parsed.done),
    total: count(parsed.total),
    kind: typeof parsed.kind === 'string' ? parsed.kind : '',
    level: count(parsed.level),
  };
}

export function describeScopedProgress(progress: LodScopedProgress): string {
  const kind = progress.kind.length > 0 ? ' (' + progress.kind + ')' : '';
  return String(progress.done) + ' of ' + String(progress.total) + ' tile(s) processed' + kind;
}

export async function generateScopedTiles(
  pluginPaths: string,
  dataDir: string,
  archivePaths: string,
  world: string,
  ledgerText: string,
  apply: boolean,
  levelMin: number,
  levelMax: number,
): Promise<LodGenerateResult> {
  return parseGenerate(await lodHost().GenerateScoped(pluginPaths, dataDir, archivePaths, world, ledgerText, apply,
                                                      levelMin, levelMax));
}

export function adoptGenerated(plan: LodPlan, result: LodGenerateResult): LodPlan {
  const written = result.report.tiles.filter(tile => tile.status === 'written');
  return {
    plan: plan.plan.map(tile => (written.some(done =>
      sameWorld(done.world, tile.world) && done.kind === tile.kind && done.level === tile.level &&
      done.x === tile.x && done.y === tile.y) ? { ...tile, rebuild: false } : tile)),
    ledger: result.ledger,
    commit: '',
  };
}

export function describeGenerate(report: LodGenerateReport): string {
  const unsupported = String(report.unsupportedCandidates) + ' unsupported object(s)';
  const parts = report.apply
    ? [String(report.written) + ' tile(s) written', String(report.failed) + ' failed (' + unsupported + ')']
    : [String(report.wouldWrite) + ' tile(s) would be written (' + unsupported + ')'];
  if (!report.apply || report.unreadableWorlds > 0) {
    parts.push(String(report.unreadableWorlds) + ' unreadable world(s)');
  }
  if (report.empty > 0) parts.push(String(report.empty) + ' empty tile(s)');
  if (report.objectsSkipped.length > 0) parts.push('object tiles skipped (' + report.objectsSkipped + ')');
  if (report.cancelled) parts.push('cancelled after ' + String(report.written) + ' tile(s)');
  const mapsWritten = report.texturesWritten + report.terrainTexturesWritten;
  const mapsSkipped = report.texturesSkipped + report.terrainTexturesSkipped;
  if (mapsWritten > 0) parts.push(String(mapsWritten) + ' texture map(s) written');
  if (mapsSkipped > 0) parts.push(String(mapsSkipped) + ' texture map(s) skipped');
  if (report.objectMissingMeshes > 0) parts.push(String(report.objectMissingMeshes) + ' missing mesh(es)');
  if (report.atlasMissingTextures > 0) parts.push(String(report.atlasMissingTextures) + ' missing atlas source(s)');
  if (report.atlasClampedShapes > 0) parts.push(String(report.atlasClampedShapes) + ' clamped shape(s)');
  if (report.objectDroppedTriangles > 0) parts.push(String(report.objectDroppedTriangles) + ' triangle(s) dropped');
  return parts.join(', ');
}
