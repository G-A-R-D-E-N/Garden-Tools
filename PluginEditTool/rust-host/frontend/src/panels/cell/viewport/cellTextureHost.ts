import * as THREE from 'three';
import type { NifGeo } from '../../nif/nifGeo';
import type { TerrainTextures } from './cellTerrain';
import {
  createTextureCache, CELL_TEXTURE_CACHE_MAX, CELL_TEXTURE_CACHE_MAX_BYTES, CELL_TEXTURE_CONCURRENCY, EFFECT_FLAG,
  EFFECT_PENDING_FLAG, glossToRoughnessInPlace, reconstructNormalZ, syncEffectMaterialVisibility, type TextureCache,
  loadPlainTexture, loadTransformedTexture, parseTextureKey, textureBytes, textureKey, type TextureKind,
  type TextureTiling, TILE_BOTH, countMaterialNotFound, countMissing, countNoPath, createTextureReport,
  snapshotTextureReport, type CellTextureReport, formatTextureReport,
} from './cellTextureLoad';

export type CellTextureStats = {
  ok: number;
  noPath: number;
  resolveFail: number;
  decodeFail: number;
  firstFailure: string | null;
  report: CellTextureReport;
};

export function textureStatsLog(s: CellTextureStats): { key: string; lines: string[] } | null {
  const failed = s.resolveFail + s.decodeFail;
  const details = formatTextureReport(s.report);
  if (failed === 0 && s.noPath === 0 && details.length === 0) return null;
  const line = `Textures: ${s.ok} loaded, ${s.resolveFail} not found, ${s.decodeFail} failed to decode, `
    + `${s.noPath} shape${s.noPath === 1 ? '' : 's'} with no texture path`
    + (s.firstFailure ? `. First failure: ${s.firstFailure}` : '');
  const key = [`${s.resolveFail}|${s.decodeFail}|${s.noPath}|${s.firstFailure ?? ''}`, ...details].join('\n');
  return { key, lines: [`${failed > 0 ? '⚠' : 'ℹ'} ${line}`, ...details.map(d => `    ${d}`)] };
}

type TexOutcome = 'ok' | 'resolveFail' | 'decodeFail';
type TexSink = {
  loadTexture?: (modelPath: string, relTexPath: string) => Promise<string>;
  onOutcome: (outcome: TexOutcome, relTexPath: string, modelPath: string) => void;
};
export type TexHost = {
  cache: TextureCache<THREE.Texture>;
  models: Map<string, string>;
  sink: TexSink | null;
};

export function createTexHost(): TexHost {
  const host: TexHost = {
    models: new Map(),
    sink: null,
    cache: createTextureCache<THREE.Texture>({
      maxCount: CELL_TEXTURE_CACHE_MAX,
      maxBytes: CELL_TEXTURE_CACHE_MAX_BYTES,
      concurrency: CELL_TEXTURE_CONCURRENCY,
      priority: key => (key.startsWith('plain|') ? 1 : 0),
      sizeOf: textureBytes,
      load: async key => {
        const { kind, tiling, rel } = parseTextureKey(key);
        const model = host.models.get(key) ?? '';
        const sink = host.sink;
        const fetchUrl = sink?.loadTexture;
        if (!sink || !fetchUrl) throw new Error('No viewer is waiting for this texture');
        let url: string;
        try {
          url = await fetchUrl(model, rel);
        } catch (error) {
          sink.onOutcome('resolveFail', rel, model);
          throw error;
        }
        if (!url) {
          sink.onOutcome('resolveFail', rel, model);
          return null;
        }
        try {
          const tex = kind === 'normal'
            ? await loadTransformedTexture(url, reconstructNormalZ, THREE.NoColorSpace, tiling)
            : kind === 'gloss'
              ? await loadTransformedTexture(url, glossToRoughnessInPlace, THREE.NoColorSpace, tiling)
              : await loadPlainTexture(url, THREE.SRGBColorSpace, tiling);
          sink.onOutcome('ok', rel, model);
          return tex;
        } catch {
          sink.onOutcome('decodeFail', rel, model);
          return null;
        }
      },
    }),
  };
  return host;
}

export type MapSlot = 'map' | 'normalMap' | 'roughnessMap' | 'emissiveMap';

export type CellTextureBinding = {
  requestMap: (target: THREE.MeshStandardMaterial, slot: MapSlot, modelPath: string, rel: string,
    kind: TextureKind, tiling: TextureTiling) => void;
  requestDecal: (target: THREE.MeshBasicMaterial, texPath: string) => void;
  noteShape: (shape: NifGeo['shapes'][number], hasDiffuse: boolean) => void;
  terrain: TerrainTextures;
  scope: () => CellTextureBinding;
  // A scope that keeps applying textures after this binding is released, until its own release.
  detached: () => CellTextureBinding;
  release: () => void;
};

function createStatsReporter(
  onTextureStats: ((stats: CellTextureStats) => void) | undefined,
  isCancelled: () => boolean,
) {
  const stats: CellTextureStats = {
    ok: 0, noPath: 0, resolveFail: 0, decodeFail: 0, firstFailure: null, report: createTextureReport(),
  };
  let timer: ReturnType<typeof setTimeout> | undefined;
  const report = () => {
    if (!onTextureStats || timer) return;
    timer = setTimeout(() => {
      timer = undefined;
      if (!isCancelled()) onTextureStats({ ...stats, report: snapshotTextureReport(stats.report) });
    }, 300);
  };
  const onOutcome: TexSink['onOutcome'] = (outcome, relTexPath, modelPath) => {
    if (outcome === 'ok') stats.ok++;
    else if (outcome === 'resolveFail') stats.resolveFail++;
    else stats.decodeFail++;
    if (outcome === 'resolveFail') countMissing(stats.report, relTexPath);
    if (outcome !== 'ok') stats.firstFailure ??= modelPath ? `${relTexPath} (nif: ${modelPath})` : relTexPath;
    report();
  };
  const stop = () => {
    if (timer) clearTimeout(timer);
  };
  return { stats, report, onOutcome, stop };
}

type BindingSession = { host: TexHost; reporter: ReturnType<typeof createStatsReporter> };

function createChildBinding(session: BindingSession, cancelled: () => boolean): CellTextureBinding {
  const scoped: (() => void)[] = [];
  return createBinding(session, scoped, () => {
    for (const release of scoped.splice(0)) release();
  }, cancelled);
}

function createBinding(
  session: BindingSession, releases: (() => void)[], releaseAll: () => void, cancelled: () => boolean,
): CellTextureBinding {
  const { host, reporter: { stats, report } } = session;
  let released = false;
  const acquire = (key: string, modelPath: string, apply: (tex: THREE.Texture | null) => void) => {
    if (!host.models.has(key)) host.models.set(key, modelPath);
    const lease = host.cache.acquireLease(key);
    releases.push(lease.release);
    lease.promise.then(tex => {
      if (!cancelled() && !released) apply(tex);
    });
  };
  return {
    requestMap: (target, slot, modelPath, rel, kind, tiling) => {
      acquire(textureKey(kind, tiling, rel), modelPath, tex => {
        if (tex) {
          target[slot] = tex;
          if (slot === 'map' && !target.userData[EFFECT_FLAG]) target.color.setHex(0xffffff);
          target.needsUpdate = true;
        }
        if (slot === 'map' && target.userData[EFFECT_PENDING_FLAG]) {
          target.userData[EFFECT_PENDING_FLAG] = false;
          syncEffectMaterialVisibility(target);
        }
      });
    },
    requestDecal: (target, texPath) => {
      acquire(textureKey('plain', TILE_BOTH, texPath), '', tex => {
        if (!tex) return;
        target.map = tex;
        target.visible = true;
        target.needsUpdate = true;
      });
    },
    noteShape: (shape, hasDiffuse) => {
      if (shape.bgsmPath && !shape.material) {
        countMaterialNotFound(stats.report);
        report();
      }
      if (!hasDiffuse) {
        stats.noPath++;
        countNoPath(stats.report, shape.shaderType ?? '(unknown)');
        report();
      }
    },
    terrain: {
      acquire: path => {
        const key = textureKey('plain', TILE_BOTH, path);
        if (!host.models.has(key)) host.models.set(key, '');
        return host.cache.acquire(key);
      },
      acquireLease: path => {
        const key = textureKey('plain', TILE_BOTH, path);
        if (!host.models.has(key)) host.models.set(key, '');
        return host.cache.acquireLease(key);
      },
      release: path => host.cache.release(textureKey('plain', TILE_BOTH, path)),
    },
    scope: () => createChildBinding(session, () => cancelled() || released),
    detached: () => createChildBinding(session, () => false),
    release: () => {
      released = true;
      releaseAll();
    },
  };
}

export function bindCellTextures(
  host: TexHost,
  loadTexture: ((modelPath: string, relTexPath: string) => Promise<string>) | undefined,
  onTextureStats: ((stats: CellTextureStats) => void) | undefined,
  isCancelled: () => boolean,
): CellTextureBinding {
  const held: (() => void)[] = [];
  const reporter = createStatsReporter(onTextureStats, isCancelled);
  const sink: TexSink = { loadTexture, onOutcome: reporter.onOutcome };
  host.sink = sink;
  return createBinding({ host, reporter }, held, () => {
    reporter.stop();
    for (const release of held.splice(0)) release();
    if (host.sink === sink) host.sink = null;
  }, isCancelled);
}
