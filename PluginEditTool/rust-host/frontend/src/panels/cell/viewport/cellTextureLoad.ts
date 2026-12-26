import * as THREE from 'three';
import type { NifEffectParams, ShapeMaterialData } from '../../nif/nifGeo';
import { getCell } from '../../../core/backend';
import { sourceModelPath } from './posedPath';

export interface ShapeTextureRef { slot: number; path: string }

export interface ShapeLike {
  textureClamp?: number;
  textures?: ShapeTextureRef[];
  bgsmPath?: string;
  material?: ShapeMaterialData;
}

export interface ShapeMapPaths {
  diffuse?: string;
  normal?: string;
  smoothSpec?: string;
  glow?: string;
}

export interface ShapeMaterialPlan {
  side: 'front' | 'double';
  alphaTest?: number;
  transparent: boolean;
  opacity: number;
  roughness: number;
  metalness: number;
  emissive?: [number, number, number];
  emissiveIntensity: number;
  roughnessFromMap: boolean;
}

export const DEFAULT_ROUGHNESS = 0.8;
export const DEFAULT_METALNESS = 0.1;
export const GLOW_WITHOUT_EMIT_INTENSITY = 0.15;
export const EMISSIVE_INTENSITY_MAX = 2;

const clamp01 = (value: number) => Math.min(1, Math.max(0, value));

function nonEmpty(path: string | undefined): string | undefined {
  return path && path.trim() !== '' ? path : undefined;
}

export function shapeMapPaths(shape: ShapeLike): ShapeMapPaths {
  const material = shape.material;
  const slot = (index: number) => nonEmpty(shape.textures?.find(t => t.slot === index)?.path);
  if (material) {
    return {
      diffuse: nonEmpty(material.diffuse) ?? slot(0),
      normal: nonEmpty(material.normal) ?? slot(1),
      smoothSpec: nonEmpty(material.smoothSpec),
      glow: nonEmpty(material.glow),
    };
  }
  return {
    diffuse: slot(0),
    normal: slot(1),
  };
}

export function shapeMaterialPlan(shape: ShapeLike, hasSmoothSpecMap: boolean): ShapeMaterialPlan {
  const material = shape.material;
  const side: 'front' | 'double' = material ? (material.twoSided ? 'double' : 'front') : 'double';

  const alphaTest = material?.alphaTest
    ? Math.min(0.99, Math.max(0.01, material.alphaTestRef / 255))
    : undefined;
  const opacity = material && material.alpha > 0 ? clamp01(material.alpha) : 1;
  const transparent = Boolean(material?.alphaBlend) && alphaTest === undefined;

  const smoothness = material?.smoothness ?? 0;
  const scalarRoughness = material && smoothness > 0 ? clamp01(1 - smoothness) : DEFAULT_ROUGHNESS;
  const roughnessFromMap = hasSmoothSpecMap;

  let emissive: [number, number, number] | undefined;
  let emissiveIntensity = 1;
  if (material?.emitEnabled) {
    emissive = [...material.emittanceColor] as [number, number, number];
    emissiveIntensity = material.emittanceMult > 0
      ? Math.min(EMISSIVE_INTENSITY_MAX, material.emittanceMult)
      : 1;
  } else if (material && nonEmpty(material.glow)) {
    emissive = [1, 1, 1];
    emissiveIntensity = GLOW_WITHOUT_EMIT_INTENSITY;
  }

  return {
    side,
    alphaTest,
    transparent,
    opacity,
    roughness: roughnessFromMap ? 1 : scalarRoughness,
    metalness: DEFAULT_METALNESS,
    emissive,
    emissiveIntensity,
    roughnessFromMap,
  };
}

export interface TextureTiling { tileU: boolean; tileV: boolean }

export const TILE_BOTH: TextureTiling = { tileU: true, tileV: true };

export function shapeTextureTiling(shape: ShapeLike): TextureTiling {
  const material = shape.material;
  if (material && (material.tileU !== undefined || material.tileV !== undefined)) {
    return { tileU: material.tileU !== false, tileV: material.tileV !== false };
  }
  const mode = shape.textureClamp;
  if (mode === undefined || !Number.isInteger(mode) || mode < 0 || mode > 3) return TILE_BOTH;
  return { tileU: (mode & 2) !== 0, tileV: (mode & 1) !== 0 };
}

export interface Disposable { dispose(): void }

export interface TextureLease<T extends Disposable> {
  readonly promise: Promise<T | null>;
  release(): void;
}

export interface TextureCache<T extends Disposable> {
  acquire(key: string): Promise<T | null>;
  acquireLease(key: string): TextureLease<T>;
  release(key: string): void;
  dispose(): void;
  readonly isDisposed: boolean;
  readonly size: number;
  readonly bytes: number;
}

export interface TextureCacheOptions<T extends Disposable> {
  maxCount: number;
  maxBytes: number;
  concurrency: number;
  load: (key: string) => Promise<T | null>;
  sizeOf: (value: T) => number;
  priority?: (key: string) => number;
  negativeTtlMs?: number;
  now?: () => number;
}

export const CELL_TEXTURE_CACHE_MAX = 2048;
export const CELL_TEXTURE_CACHE_MAX_BYTES = 256 * 1024 * 1024;
export const CELL_TEXTURE_CONCURRENCY = 4;
export const CELL_TEXTURE_MAX_DIMENSION = 1024;
export const CELL_TEXTURE_SECONDARY_MAX_DIMENSION = 512;
export const CELL_TEXTURE_NEGATIVE_MAX = 4096;
export const CELL_TEXTURE_NEGATIVE_TTL_MS = 60_000;

interface Entry<T> { value: T | null; bytes: number; refs: number }
interface Flight<T> { promise: Promise<T | null>; refs: number; entry?: Entry<T> }
interface Waiter { priority: number; wake: () => void }

function createSlotQueue(limit: number, priority: ((key: string) => number) | undefined) {
  const concurrency = Math.max(1, Math.floor(limit));
  const priorityOf = priority ?? (() => 0);
  const waiting: Waiter[] = [];
  let active = 0;
  const take = (key: string) => new Promise<void>(resolve => {
    if (active < concurrency) {
      active++;
      resolve();
    } else {
      waiting.push({ priority: priorityOf(key), wake: () => { active++; resolve(); } });
    }
  });
  const free = () => {
    active--;
    if (waiting.length === 0) return;
    let best = 0;
    for (let i = 1; i < waiting.length; i++) {
      if (waiting[i].priority > waiting[best].priority) best = i;
    }
    const [next] = waiting.splice(best, 1);
    next.wake();
  };
  return { take, free };
}

function createMissMemory(ttlMs: number | undefined, clock: (() => number) | undefined) {
  const negatives = new Map<string, number>();
  const negativeTtl = Math.max(0, ttlMs ?? CELL_TEXTURE_NEGATIVE_TTL_MS);
  const now = clock ?? Date.now;
  const remember = (key: string) => {
    negatives.delete(key);
    negatives.set(key, now() + negativeTtl);
    while (negatives.size > CELL_TEXTURE_NEGATIVE_MAX) {
      const oldest = negatives.keys().next();
      if (oldest.done) break;
      negatives.delete(oldest.value);
    }
  };
  const has = (key: string): boolean => {
    const expiry = negatives.get(key);
    if (expiry === undefined) return false;
    if (expiry > now()) return true;
    negatives.delete(key);
    return false;
  };
  return { remember, has, clear: () => negatives.clear() };
}

export function createTextureCache<T extends Disposable>(options: TextureCacheOptions<T>): TextureCache<T> {
  const maxCount = Math.max(1, Math.floor(options.maxCount));
  const maxBytes = Math.max(0, options.maxBytes);
  const entries = new Map<string, Entry<T>>();
  const flights = new Map<string, Flight<T>>();
  const legacyReleases = new Map<string, (() => void)[]>();
  const misses = createMissMemory(options.negativeTtlMs, options.now);
  const slots = createSlotQueue(options.concurrency, options.priority);
  let totalBytes = 0;
  let disposed = false;

  const evict = () => {
    for (const [key, entry] of entries) {
      if (entries.size <= maxCount && totalBytes <= maxBytes) break;
      if (entry.refs > 0) continue;
      entries.delete(key);
      totalBytes -= entry.bytes;
      entry.value?.dispose();
    }
  };

  const run = async (key: string): Promise<T | null> => {
    await slots.take(key);
    if (disposed || !flights.get(key)?.refs) {
      slots.free();
      flights.delete(key);
      return null;
    }
    let value: T | null;
    let failed = false;
    try {
      value = await options.load(key);
    } catch {
      value = null;
      failed = true;
    } finally {
      slots.free();
    }
    const flight = flights.get(key);
    flights.delete(key);
    if (disposed || !flight?.refs) {
      value?.dispose();
      return null;
    }
    if (!value) {
      if (!failed) misses.remember(key);
      return null;
    }
    const bytes = Math.max(0, options.sizeOf(value));
    const entry: Entry<T> = { value, bytes, refs: flight.refs };
    flight.entry = entry;
    entries.set(key, entry);
    totalBytes += bytes;
    evict();
    return value;
  };

  const noopRelease = () => {};

  const acquireLease = (key: string): TextureLease<T> => {
    if (disposed) return { promise: Promise.resolve(null), release: noopRelease };
    const hit = entries.get(key);
    if (hit) {
      hit.refs++;
      entries.delete(key);
      entries.set(key, hit);
      let released = false;
      return {
        promise: Promise.resolve(hit.value),
        release: () => {
          if (released) return;
          released = true;
          hit.refs = Math.max(0, hit.refs - 1);
          if (entries.get(key) === hit) evict();
        },
      };
    }
    if (misses.has(key)) return { promise: Promise.resolve(null), release: noopRelease };
    let flight = flights.get(key);
    if (!flight) {
      flight = { promise: Promise.resolve(null), refs: 0 };
      flights.set(key, flight);
      flight.promise = run(key);
    }
    const ownedFlight = flight;
    ownedFlight.refs++;
    let released = false;
    return {
      promise: ownedFlight.promise,
      release: () => {
        if (released) return;
        released = true;
        if (ownedFlight.entry) {
          ownedFlight.entry.refs = Math.max(0, ownedFlight.entry.refs - 1);
          if (entries.get(key) === ownedFlight.entry) evict();
        } else {
          ownedFlight.refs = Math.max(0, ownedFlight.refs - 1);
        }
      },
    };
  };

  return {
    get isDisposed() { return disposed; },
    get size() { return entries.size; },
    get bytes() { return totalBytes; },
    acquire(key: string): Promise<T | null> {
      const lease = acquireLease(key);
      const list = legacyReleases.get(key);
      if (list) list.push(lease.release);
      else legacyReleases.set(key, [lease.release]);
      return lease.promise;
    },
    acquireLease,
    release(key: string): void {
      const list = legacyReleases.get(key);
      if (!list || list.length === 0) return;
      const releaseLease = list.shift()!;
      if (list.length === 0) legacyReleases.delete(key);
      releaseLease();
    },
    dispose(): void {
      disposed = true;
      for (const entry of entries.values()) entry.value?.dispose();
      entries.clear();
      legacyReleases.clear();
      misses.clear();
      totalBytes = 0;
    },
  };
}


export function reconstructNormalZ(rgba: Uint8ClampedArray): void {
  for (let i = 0; i + 3 < rgba.length; i += 4) {
    const x = rgba[i] / 255 * 2 - 1;
    const yDirectX = rgba[i + 1] / 255 * 2 - 1;
    const yOpenGL = -yDirectX;
    const z = Math.sqrt(Math.max(0, 1 - x * x - yOpenGL * yOpenGL));
    rgba[i + 1] = 255 - rgba[i + 1];
    rgba[i + 2] = Math.round((z * 0.5 + 0.5) * 255);
    rgba[i + 3] = 255;
  }
}

export function glossToRoughnessInPlace(rgba: Uint8ClampedArray): void {
  for (let i = 0; i + 3 < rgba.length; i += 4) {
    rgba[i + 1] = 255 - rgba[i + 1];
  }
}

export function estimateTextureBytes(width: number, height: number): number {
  return width * height * 4 * (4 / 3);
}

export type PixelTransform = (rgba: Uint8ClampedArray) => void;

export function fitSize(width: number, height: number, maxDimension: number): { width: number; height: number } {
  const longest = Math.max(width, height);
  if (!(longest > maxDimension) || !(maxDimension > 0)) return { width, height };
  const scale = maxDimension / longest;
  return {
    width: Math.max(1, Math.round(width * scale)),
    height: Math.max(1, Math.round(height * scale)),
  };
}

export function textureBytes(texture: THREE.Texture): number {
  const image = texture.image as { naturalWidth?: number; naturalHeight?: number; width?: number; height?: number } | undefined;
  return estimateTextureBytes(image?.naturalWidth ?? image?.width ?? 0, image?.naturalHeight ?? image?.height ?? 0);
}

export function applyTextureTiling(tex: THREE.Texture, tiling: TextureTiling): void {
  tex.wrapS = tiling.tileU ? THREE.RepeatWrapping : THREE.ClampToEdgeWrapping;
  tex.wrapT = tiling.tileV ? THREE.RepeatWrapping : THREE.ClampToEdgeWrapping;
}

export type TextureKind = 'plain' | 'normal' | 'gloss';

export function textureKey(kind: TextureKind, tiling: TextureTiling, rel: string): string {
  return `${kind}|${tiling.tileU ? 1 : 0}${tiling.tileV ? 1 : 0}|${rel.toLowerCase()}`;
}

export function parseTextureKey(key: string): { kind: string; tiling: TextureTiling; rel: string } {
  const first = key.indexOf('|');
  const second = key.indexOf('|', first + 1);
  const tag = key.slice(first + 1, second);
  return {
    kind: key.slice(0, first),
    tiling: { tileU: tag[0] !== '0', tileV: tag[1] !== '0' },
    rel: key.slice(second + 1),
  };
}

async function decodeTexture(
  url: string,
  transform: PixelTransform | undefined,
  colorSpace: THREE.ColorSpace,
  tiling: TextureTiling,
  maxDimension: number,
): Promise<THREE.Texture> {
  const image = new Image();
  image.src = url;
  await image.decode();
  const { width, height } = fitSize(image.naturalWidth, image.naturalHeight, maxDimension);
  let tex: THREE.Texture;
  if (!transform && width === image.naturalWidth && height === image.naturalHeight) {
    tex = new THREE.Texture(image);
  } else {
    const canvas = document.createElement('canvas');
    canvas.width = width;
    canvas.height = height;
    const context = canvas.getContext('2d', transform ? { willReadFrequently: true } : undefined);
    if (!context) throw new Error('2d canvas unavailable');
    context.imageSmoothingQuality = 'high';
    context.drawImage(image, 0, 0, width, height);
    if (!transform) {
      tex = new THREE.CanvasTexture(canvas);
    } else {
      await new Promise<void>(resolve => setTimeout(resolve, 0));
      const pixels = context.getImageData(0, 0, width, height);
      canvas.width = 0;
      canvas.height = 0;
      transform(pixels.data);
      tex = new THREE.DataTexture(new Uint8Array(pixels.data.buffer), width, height, THREE.RGBAFormat);
    }
  }
  tex.flipY = false;
  tex.colorSpace = colorSpace;
  applyTextureTiling(tex, tiling);
  tex.generateMipmaps = true;
  tex.minFilter = THREE.LinearMipmapLinearFilter;
  tex.magFilter = THREE.LinearFilter;
  tex.anisotropy = 4;
  tex.needsUpdate = true;
  return tex;
}

export function loadPlainTexture(
  url: string,
  colorSpace: THREE.ColorSpace,
  tiling: TextureTiling = TILE_BOTH,
): Promise<THREE.Texture> {
  return decodeTexture(url, undefined, colorSpace, tiling, CELL_TEXTURE_MAX_DIMENSION);
}

export function loadTransformedTexture(
  url: string,
  transform: PixelTransform,
  colorSpace: THREE.ColorSpace,
  tiling: TextureTiling = TILE_BOTH,
): Promise<THREE.Texture> {
  return decodeTexture(url, transform, colorSpace, tiling, CELL_TEXTURE_SECONDARY_MAX_DIMENSION);
}

export interface CellTextureReport {
  materialNotFound: number;
  noPath: Map<string, number>;
  missing: Map<string, number>;
}

export const TEXTURE_REPORT_TOP = 10;

export function createTextureReport(): CellTextureReport {
  return { materialNotFound: 0, noPath: new Map(), missing: new Map() };
}

export function snapshotTextureReport(report: CellTextureReport): CellTextureReport {
  return {
    materialNotFound: report.materialNotFound,
    noPath: new Map(report.noPath),
    missing: new Map(report.missing),
  };
}

function bump(counts: Map<string, number>, key: string): void {
  counts.set(key, (counts.get(key) ?? 0) + 1);
}

export function countMaterialNotFound(report: CellTextureReport): void {
  report.materialNotFound++;
}

export function countNoPath(report: CellTextureReport, shaderType: string): void {
  bump(report.noPath, shaderType);
}

export function countMissing(report: CellTextureReport, path: string): void {
  bump(report.missing, path);
}

export function topMissing(report: CellTextureReport, limit = TEXTURE_REPORT_TOP): [string, number][] {
  return [...report.missing.entries()]
    .sort(([pathA, countA], [pathB, countB]) => countB - countA || pathA.localeCompare(pathB))
    .slice(0, limit);
}

export function formatTextureReport(report: CellTextureReport): string[] {
  const lines: string[] = [];
  if (report.materialNotFound > 0) {
    const n = report.materialNotFound;
    lines.push(`${n} material${n === 1 ? '' : 's'} not found (bgsm path set, no material resolved)`);
  }
  const shaders = [...report.noPath.entries()].sort(([a], [b]) => a.localeCompare(b));
  for (const [shaderType, n] of shaders) {
    lines.push(`${n} shape${n === 1 ? '' : 's'} with no diffuse path, shader ${shaderType}`);
  }
  const top = topMissing(report);
  if (top.length > 0) {
    lines.push(`Missing textures, top ${top.length} of ${report.missing.size}:`);
    for (const [path, n] of top) lines.push(`  ${path} (x${n})`);
  }
  return lines;
}

export const EFFECT_DEFAULT_ALPHA = 0.15;
export const EFFECT_FLAG = 'cellEffect';
export const EFFECT_PENDING_FLAG = 'cellEffectPendingTexture';
const EFFECT_HIDEABLE_FLAG = 'cellEffectHideable';
const EFFECT_HIDDEN_FLAG = 'cellEffectHiddenByUser';

export function syncEffectMaterialVisibility(mat: THREE.Material): void {
  if (mat.userData[EFFECT_FLAG] !== true) return;
  mat.visible = !mat.userData[EFFECT_PENDING_FLAG] && !mat.userData[EFFECT_HIDDEN_FLAG];
}
const ALPHA_DST_ZERO = 0;

export interface EffectFalloff {
  startAngle: number;
  stopAngle: number;
  startOpacity: number;
  stopOpacity: number;
}

export interface EffectMaterialPlan {
  colour: [number, number, number];
  opacity: number;
  blend: boolean;
  additive: boolean;
  twoSided: boolean;
  vertexAlpha: boolean;
  falloff: EffectFalloff | null;
  hideable: boolean;
}

export function effectMaterialPlan(effect: NifEffectParams | undefined): EffectMaterialPlan {
  if (!effect) {
    return {
      colour: [1, 1, 1], opacity: EFFECT_DEFAULT_ALPHA, blend: true, additive: true, twoSided: true, vertexAlpha: false,
      falloff: null, hideable: true,
    };
  }
  const [r, g, b, a] = effect.baseColor;
  const scale = Number.isFinite(effect.baseColorScale) ? effect.baseColorScale : 1;
  // Constraint: an effect shape with no alpha blending writes depth and covers what is behind it.
  const blend = effect.alphaBlend !== false;
  const additive = blend && (effect.alphaDstBlend ?? ALPHA_DST_ZERO) === ALPHA_DST_ZERO;
  // Constraint: blended glass, windows and decks are surfaces of the building and are never hidden.
  const hideable = blend && (additive || !!effect.softEffect || !!effect.paletteColor || !!effect.paletteAlpha);
  return {
    colour: [clamp01(r * scale), clamp01(g * scale), clamp01(b * scale)],
    opacity: clamp01(a),
    blend,
    additive,
    hideable,
    twoSided: effect.twoSided === true,
    vertexAlpha: effect.vertexAlpha === true,
    falloff: effect.useFalloff
      ? {
        startAngle: effect.falloffStartAngle,
        stopAngle: effect.falloffStopAngle,
        startOpacity: effect.falloffStartOpacity,
        stopOpacity: effect.falloffStopOpacity,
      }
      : null,
  };
}

const COLOUR_BLOCK = [
  '#ifdef USE_COLOR',
  '  diffuseColor.rgb *= vColor.rgb;',
  '  #ifdef USE_COLOR_ALPHA',
  '    diffuseColor.a *= mix(1.0, vColor.a, fxVertexAlpha);',
  '  #endif',
  '#endif',
].join('\n');

function falloffBlock(): string {
  return [
    'float fxNdotV = clamp(abs(dot(normalize(fxViewNormal), normalize(-fxViewPos))), 0.0, 1.0);',
    'float fxDenom = fxFalloff.y - fxFalloff.x;',
    'float fxT = clamp((fxNdotV - fxFalloff.x) / (abs(fxDenom) < 0.0001 ? 0.0001 : fxDenom), 0.0, 1.0);',
    'diffuseColor.a *= mix(fxFalloff.z, fxFalloff.w, fxT);',
  ].join('\n');
}

function patchEffectShader(shader: THREE.WebGLProgramParametersWithUniforms, plan: EffectMaterialPlan): void {
  const falloff = plan.falloff;
  shader.uniforms.fxVertexAlpha = { value: plan.vertexAlpha ? 1 : 0 };
  shader.uniforms.fxFalloff = {
    value: falloff
      ? new THREE.Vector4(falloff.startAngle, falloff.stopAngle, falloff.startOpacity, falloff.stopOpacity)
      : new THREE.Vector4(0, 1, 1, 1),
  };
  const varyings = 'varying vec3 fxViewNormal;\nvarying vec3 fxViewPos;';
  shader.vertexShader = shader.vertexShader
    .replace('#include <common>', `#include <common>\n${varyings}`)
    .replace('#include <project_vertex>', '#include <project_vertex>\nfxViewPos = mvPosition.xyz;\nfxViewNormal = normalMatrix * normal;');
  shader.fragmentShader = shader.fragmentShader
    .replace('#include <common>', `#include <common>\n${varyings}\nuniform float fxVertexAlpha;\nuniform vec4 fxFalloff;`)
    .replace('#include <color_fragment>', COLOUR_BLOCK)
    .replace('#include <opaque_fragment>', `${falloff ? falloffBlock() : ''}\n#include <opaque_fragment>`);
}

export function makeCellEffectMaterial(effect: NifEffectParams | undefined): THREE.MeshBasicMaterial {
  const plan = effectMaterialPlan(effect);
  const mat = new THREE.MeshBasicMaterial({
    color: new THREE.Color().setRGB(...plan.colour),
    opacity: plan.opacity,
    transparent: plan.blend,
    depthWrite: !plan.blend,
    toneMapped: false,
    side: plan.twoSided ? THREE.DoubleSide : THREE.FrontSide,
    blending: plan.additive ? THREE.AdditiveBlending : THREE.NormalBlending,
  });
  mat.userData[EFFECT_FLAG] = true;
  mat.userData[EFFECT_HIDEABLE_FLAG] = plan.hideable;
  mat.customProgramCacheKey = () => (plan.falloff ? 'cell-effect-falloff' : 'cell-effect');
  mat.onBeforeCompile = shader => patchEffectShader(shader, plan);
  return mat;
}

export function setCellEffectsVisible(root: THREE.Object3D, visible: boolean): void {
  root.traverse(obj => {
    if (!(obj instanceof THREE.Mesh)) return;
    const mat = obj.material;
    if (!Array.isArray(mat) && mat.userData[EFFECT_FLAG] === true) {
      mat.userData[EFFECT_HIDDEN_FLAG] = !visible && mat.userData[EFFECT_HIDEABLE_FLAG] === true;
      syncEffectMaterialVisibility(mat);
    }
  });
}

export function isMeshPickable(mesh: THREE.Mesh): boolean {
  return mesh.visible && (Array.isArray(mesh.material) || mesh.material.visible);
}

export async function loadCellTexture(modelPath: string, relTexPath: string): Promise<string> {
  const c = getCell();
  if (!c) throw new Error('The cell host is not connected');
  return c.GetTexture(sourceModelPath(modelPath), relTexPath);
}
