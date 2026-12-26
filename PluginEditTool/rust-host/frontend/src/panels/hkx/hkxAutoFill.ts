import type { HkxHost } from '../../core/backend';
import './hkxHost';
import { readObjects } from './io/hkxObjects';
import {
  extractAnimationAsset,
  looseFilePath,
  readAnimationIndex,
  type HkxAnimationActor,
  type HkxAnimationProvider,
  type HkxExtractedAsset,
  type HkxIndexSources,
} from './animation/hkxAnimationIndexClient';
import { actorBodyMesh, readActorBodies, rememberExtracted } from './animation/useAnimationIndex';
import { readProjectChain } from './skeleton/hkxChainClient';

export type HkxDetectedKind = 'animation' | 'skeleton' | 'ragdoll' | 'behavior' | 'character' | 'project' | 'unknown';

export interface HkxBodyFile {
  path: string;
  textureRoot: string;
}

export interface HkxAutoFillResult {
  kind: HkxDetectedKind;
  openedPath: string;
  skeletonPath?: string;
  animationPath?: string;
  ragdollPath?: string;
  mapperPath?: string;
  projectPath?: string;
  behaviorPath?: string;
  skeletonNifPath?: string;
  bodyNifPath?: string;
  bodyTextureRoot?: string;
  folderBody?: () => Promise<HkxBodyFile | undefined>;
  filledFields: string[];
  warnings: string[];
  summary: string;
}

const ANIMATION_CLIP_CLASSES = new Set([
  'hkasplinecompressedanimation',
  'hkainterleaveduncompressedanimation',
  'hkaquantizedanimation',
  'hkapredictivecompressedanimation',
  'hkaanimation',
]);

export function detectHkxKindFromClasses(classes: readonly string[], filePath: string): HkxDetectedKind {
  const lowerClasses = classes.map(c => c.toLowerCase());
  const has = (needle: string) => lowerClasses.some(c => c.includes(needle));
  const hasClip = lowerClasses.some(c => ANIMATION_CLIP_CLASSES.has(c));
  const lowerPath = filePath.toLowerCase();
  const base = lowerPath.split(/[\\/]/).pop() ?? lowerPath;

  if (has('hkbprojectdata') || has('hkbprojectstringdata')) return 'project';
  if (has('hkbcharacterdata') || has('hkbcharacterstringdata')) return 'character';
  if (has('hkbbehaviorgraph')) return 'behavior';
  if (hasClip) return 'animation';
  if (has('hkprigidbody') || has('hkpconstraintinstance') || has('hkaragdollinstance')) return 'ragdoll';
  if (has('hkaskeleton')) return 'skeleton';

  if (base.includes('ragdoll')) return 'ragdoll';
  if (base.includes('skeleton')) return 'skeleton';
  if (base.includes('behavior') || base.includes('behaviour')) return 'behavior';
  if (base.includes('character')) return 'character';
  if (base.includes('project')) return 'project';
  if (lowerPath.includes('animations') || lowerPath.endsWith('.hkx')) return 'animation';
  return 'unknown';
}

function textureRootFor(provider: HkxAnimationProvider | null, fallbackDataFolder: string): string {
  if (provider?.origin === 'loose' && provider.source) return provider.source;
  return fallbackDataFolder;
}

async function resolveAssetPath(
  host: HkxHost,
  sources: HkxIndexSources,
  provider: HkxAnimationProvider | null,
  assetPath: string | null,
): Promise<string | undefined> {
  if (!assetPath) return undefined;
  const loose = looseFilePath(provider, assetPath);
  if (loose) return loose;
  return (await extractAsset(host, sources, assetPath))?.path;
}

async function extractAsset(host: HkxHost, sources: HkxIndexSources, assetPath: string): Promise<HkxExtractedAsset | undefined> {
  if (!host.ExtractAnimationAsset) return undefined;
  try {
    const reply = await extractAnimationAsset(host, sources, assetPath);
    rememberExtracted(reply);
    return reply;
  } catch {
    return undefined;
  }
}

async function readClasses(host: HkxHost, path: string): Promise<string[]> {
  if (!host.InspectObjects) return [];
  try {
    const view = await readObjects(host, path, '', false, 64);
    return view.classes ?? [];
  } catch {
    return [];
  }
}

function openedResult(kind: HkxDetectedKind, path: string): HkxAutoFillResult {
  const result: HkxAutoFillResult = {
    kind,
    openedPath: path,
    filledFields: [],
    warnings: [],
    summary: '',
  };
  if (kind === 'skeleton') result.skeletonPath = path;
  else if (kind === 'animation') result.animationPath = path;
  else if (kind === 'ragdoll') result.ragdollPath = path;
  else if (kind === 'behavior') result.behaviorPath = path;
  else if (kind === 'project' || kind === 'character') result.projectPath = path;
  return result;
}

function applyChainLink(result: HkxAutoFillResult, linkRole: string, resolved: string): void {
  const role = linkRole.toLowerCase();
  if (role.includes('skeleton') && !result.skeletonPath) result.skeletonPath = resolved;
  else if (role.includes('ragdoll') && !result.ragdollPath) result.ragdollPath = resolved;
  else if (role.includes('mapper') && !result.mapperPath) result.mapperPath = resolved;
  else if ((role.includes('behavior') || role.includes('behaviour')) && !result.behaviorPath) result.behaviorPath = resolved;
  else if (role.includes('project') && !result.projectPath) result.projectPath = resolved;
}

async function applyProjectChain(host: HkxHost, path: string, sources: HkxIndexSources, result: HkxAutoFillResult): Promise<void> {
  try {
    const chain = await readProjectChain(host, path, sources);
    for (const link of chain.links) {
      if (link.exists && link.resolved) applyChainLink(result, link.role, link.resolved);
    }
    if (!result.animationPath && chain.animations.length > 0) {
      const firstAnim = chain.animations.find(a => a.exists && a.resolved);
      if (firstAnim) result.animationPath = firstAnim.resolved;
    }
  } catch (err) {
    result.warnings.push(`ProjectChain lookup failed: ${err instanceof Error ? err.message : String(err)}`);
  }
}

async function applyRecordedBody(host: HkxHost, sources: HkxIndexSources, folder: string, result: HkxAutoFillResult): Promise<void> {
  const races = await readActorBodies(folder).catch(() => null);
  const mesh = races ? actorBodyMesh(races, folder) : null;
  if (!mesh) return;
  const extracted = await extractAsset(host, sources, mesh);
  if (!extracted) return;
  result.bodyNifPath = extracted.path;
  result.bodyTextureRoot = textureRootFor(extracted.provider, sources.dataFolder);
}

async function applyActor(host: HkxHost, sources: HkxIndexSources, actor: HkxAnimationActor, result: HkxAutoFillResult): Promise<void> {
  if (!result.skeletonPath && actor.skeleton) {
    result.skeletonPath = await resolveAssetPath(host, sources, actor.skeleton_provider, actor.skeleton);
  }
  if (!result.skeletonNifPath && actor.skeleton_nif) {
    result.skeletonNifPath = await resolveAssetPath(host, sources, actor.skeleton_nif_provider, actor.skeleton_nif);
  }
  const folderBody = async () => {
    const path = await resolveAssetPath(host, sources, actor.body_provider, actor.body);
    return path ? { path, textureRoot: textureRootFor(actor.body_provider, sources.dataFolder) } : undefined;
  };
  if (!result.bodyNifPath) {
    await applyRecordedBody(host, sources, actor.actor_root, result);
    if (result.bodyNifPath && actor.body) result.folderBody = folderBody;
  }
  if (!result.bodyNifPath) {
    const body = await folderBody();
    result.bodyNifPath = body?.path;
    result.bodyTextureRoot = body?.textureRoot;
  }
}

async function applyAnimationIndex(host: HkxHost, path: string, sources: HkxIndexSources, result: HkxAutoFillResult): Promise<void> {
  try {
    const reply = await readAnimationIndex(host, {
      dataFolder: sources.dataFolder,
      mo2Folder: sources.mo2Folder,
      profile: '',
      kind: '',
      project: '',
      race: '',
      character: '',
      query: '',
      resolvePath: path,
      offset: 0,
      limit: 25,
      refresh: false,
    });
    if (reply.actor) await applyActor(host, sources, reply.actor, result);
    if (!result.animationPath && result.kind !== 'animation') {
      const firstAnim = reply.entries.find(e => e.kind === 'animation');
      if (firstAnim) {
        result.animationPath = await resolveAssetPath(host, sources, firstAnim.provider, firstAnim.path);
      }
    }
  } catch (err) {
    result.warnings.push(`AnimationIndex lookup failed: ${err instanceof Error ? err.message : String(err)}`);
  }
}

function summarize(result: HkxAutoFillResult): void {
  if (result.skeletonPath) result.filledFields.push('Skeleton');
  if (result.animationPath) result.filledFields.push('Animation');
  if (result.ragdollPath) result.filledFields.push('Ragdoll');
  if (result.projectPath) result.filledFields.push('Project');
  if (result.behaviorPath) result.filledFields.push('Behavior');
  if (result.bodyNifPath) result.filledFields.push('Body mesh');

  const label = result.kind === 'unknown' ? 'HKX file' : `${result.kind} HKX`;
  const autoList = result.filledFields.length > 0 ? `Auto-filled: ${result.filledFields.join(', ')}.` : 'Opened file.';
  const warnSuffix = result.warnings.length > 0 ? ` (${result.warnings.join('; ')})` : '';
  result.summary = `Detected ${label}. ${autoList}${warnSuffix}`;
}

export async function autoFillFromHkxFile(
  host: HkxHost,
  filePath: string,
  options: {
    dataFolder?: string;
    mo2Folder?: string;
    currentSkeleton?: string;
    currentAnimation?: string;
  } = {},
): Promise<HkxAutoFillResult> {
  const trimmed = filePath.trim();
  const dataFolder = (options.dataFolder ?? '').trim();
  const mo2Folder = (options.mo2Folder ?? '').trim();

  const classes = await readClasses(host, trimmed);
  const result = openedResult(detectHkxKindFromClasses(classes, trimmed), trimmed);

  const sources: HkxIndexSources = { dataFolder, mo2Folder, profile: '' };
  const hasGameSources = dataFolder !== '' || mo2Folder !== '';

  if (host.ProjectChain && hasGameSources) await applyProjectChain(host, trimmed, sources, result);
  if (host.AnimationIndex && hasGameSources) await applyAnimationIndex(host, trimmed, sources, result);

  if (!result.skeletonPath && options.currentSkeleton?.trim()) {
    result.skeletonPath = options.currentSkeleton.trim();
  }
  if (!result.animationPath && options.currentAnimation?.trim()) {
    result.animationPath = options.currentAnimation.trim();
  }

  summarize(result);
  return result;
}
