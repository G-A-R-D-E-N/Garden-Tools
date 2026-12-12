import type { HkxHost } from '../../core/backend';
import './hkxHost';
import { readObjects } from './io/hkxObjects';
import {
  extractAnimationAsset,
  looseFilePath,
  readAnimationIndex,
  type HkxAnimationProvider,
  type HkxIndexSources,
} from './animation/hkxAnimationIndexClient';
import { readProjectChain } from './skeleton/hkxChainClient';

export type HkxDetectedKind = 'animation' | 'skeleton' | 'ragdoll' | 'behavior' | 'character' | 'project' | 'unknown';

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
  if (!host.ExtractAnimationAsset) return undefined;
  try {
    const extracted = await extractAnimationAsset(host, sources, assetPath);
    return extracted.path || undefined;
  } catch {
    return undefined;
  }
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

  let classes: string[] = [];
  if (host.InspectObjects) {
    try {
      const view = await readObjects(host, trimmed, '', false, 64);
      classes = view.classes ?? [];
    } catch {
      classes = [];
    }
  }

  const kind = detectHkxKindFromClasses(classes, trimmed);
  const result: HkxAutoFillResult = {
    kind,
    openedPath: trimmed,
    filledFields: [],
    warnings: [],
    summary: '',
  };

  if (kind === 'skeleton') result.skeletonPath = trimmed;
  else if (kind === 'animation') result.animationPath = trimmed;
  else if (kind === 'ragdoll') result.ragdollPath = trimmed;
  else if (kind === 'behavior') result.behaviorPath = trimmed;
  else if (kind === 'project' || kind === 'character') result.projectPath = trimmed;

  const sources: HkxIndexSources = { dataFolder, mo2Folder, profile: '' };
  const hasGameSources = dataFolder !== '' || mo2Folder !== '';

  if (host.ProjectChain && hasGameSources) {
    try {
      const chain = await readProjectChain(host, trimmed, sources);
      for (const link of chain.links) {
        if (!link.exists || !link.resolved) continue;
        const role = link.role.toLowerCase();
        if (role.includes('skeleton') && !result.skeletonPath) result.skeletonPath = link.resolved;
        else if (role.includes('ragdoll') && !result.ragdollPath) result.ragdollPath = link.resolved;
        else if (role.includes('mapper') && !result.mapperPath) result.mapperPath = link.resolved;
        else if ((role.includes('behavior') || role.includes('behaviour')) && !result.behaviorPath) result.behaviorPath = link.resolved;
        else if (role.includes('project') && !result.projectPath) result.projectPath = link.resolved;
      }
      if (!result.animationPath && chain.animations.length > 0) {
        const firstAnim = chain.animations.find(a => a.exists && a.resolved);
        if (firstAnim) result.animationPath = firstAnim.resolved;
      }
    } catch (err) {
      result.warnings.push(`ProjectChain lookup failed: ${err instanceof Error ? err.message : String(err)}`);
    }
  }

  if (host.AnimationIndex && hasGameSources) {
    try {
      const reply = await readAnimationIndex(host, {
        dataFolder,
        mo2Folder,
        profile: '',
        kind: '',
        project: '',
        race: '',
        character: '',
        query: '',
        resolvePath: trimmed,
        offset: 0,
        limit: 25,
        refresh: false,
      });
      const actor = reply.actor;
      if (actor) {
        if (!result.skeletonPath && actor.skeleton) {
          result.skeletonPath = await resolveAssetPath(host, sources, actor.skeleton_provider, actor.skeleton);
        }
        if (!result.skeletonNifPath && actor.skeleton_nif) {
          result.skeletonNifPath = await resolveAssetPath(host, sources, actor.skeleton_nif_provider, actor.skeleton_nif);
        }
        if (!result.bodyNifPath && actor.body) {
          result.bodyNifPath = await resolveAssetPath(host, sources, actor.body_provider, actor.body);
          if (result.bodyNifPath) {
            result.bodyTextureRoot = textureRootFor(actor.body_provider, dataFolder);
          }
        }
      }
      if (!result.animationPath && kind !== 'animation') {
        const firstAnim = reply.entries.find(e => e.kind === 'animation');
        if (firstAnim) {
          result.animationPath = await resolveAssetPath(host, sources, firstAnim.provider, firstAnim.path);
        }
      }
    } catch (err) {
      result.warnings.push(`AnimationIndex lookup failed: ${err instanceof Error ? err.message : String(err)}`);
    }
  }

  if (!result.skeletonPath && options.currentSkeleton?.trim()) {
    result.skeletonPath = options.currentSkeleton.trim();
  }
  if (!result.animationPath && options.currentAnimation?.trim()) {
    result.animationPath = options.currentAnimation.trim();
  }

  if (result.skeletonPath) result.filledFields.push('Skeleton');
  if (result.animationPath) result.filledFields.push('Animation');
  if (result.ragdollPath) result.filledFields.push('Ragdoll');
  if (result.projectPath) result.filledFields.push('Project');
  if (result.behaviorPath) result.filledFields.push('Behavior');
  if (result.bodyNifPath) result.filledFields.push('Body mesh');

  const label = kind === 'unknown' ? 'HKX file' : `${kind} HKX`;
  const autoList = result.filledFields.length > 0 ? `Auto-filled: ${result.filledFields.join(', ')}.` : 'Opened file.';
  const warnSuffix = result.warnings.length > 0 ? ` (${result.warnings.join('; ')})` : '';
  result.summary = `Detected ${label}. ${autoList}${warnSuffix}`;
  return result;
}
