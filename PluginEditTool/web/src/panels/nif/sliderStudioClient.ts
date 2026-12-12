import type { NifHost } from '../../core/backend';
import type { NifGeo, NifShapeGeo } from './nifGeo';

export interface SliderWeight {
  name: string;
  weight: number;
}

declare module '../../core/hosts/nif' {
  interface NifHost {
    SliderList(nifPath: string, ospPath: string, osdPath: string, triPath: string, set: string): Promise<string>;
    SliderApply(nifPath: string, outNif: string, ospPath: string, osdPath: string, triPath: string, set: string,
                sliders: SliderWeight[], dryRun: boolean, overwrite: boolean, expectedSource: string,
                geometry: boolean): Promise<string>;
    SliderConform(outfitPath: string, outNif: string, bodyPath: string, bodyBlock: number, blocks: number[] | null,
                  mode: string, offset: number, maxDistance: number, ospPath: string, osdPath: string, triPath: string,
                  set: string, sliders: SliderWeight[] | null, dryRun: boolean, overwrite: boolean,
                  expectedSource: string, geometry: boolean): Promise<string>;
    SliderPresets(presetPath: string): Promise<string>;
    SliderPresetWeights(nifPath: string, presetPath: string, preset: string, size: PresetSize, ospPath: string,
                        osdPath: string, triPath: string, set: string): Promise<string>;
    SliderSavePreset(presetPath: string, name: string, size: PresetSize, set: string, sliders: SliderWeight[],
                     overwrite: boolean, otherSliders: SliderWeight[] | null, groups: string[] | null): Promise<string>;
    SliderCategories(path: string): Promise<string>;
    SliderBatchBuild(ospPaths: string[], sets: string[], shapeDataDir: string, dataDir: string, presetPath: string,
                     preset: string, size: PresetSize, dryRun: boolean, overwrite: boolean): Promise<string>;
  }
}

export type PresetSize = 'big' | 'small';
export type SliderKind = 'morph' | 'uv' | 'zap';

export interface SliderFiles {
  osp: string;
  osd: string;
  tri: string;
  set: string;
}

export const NO_FILES: SliderFiles = { osp: '', osd: '', tri: '', set: '' };

export interface StudioShape {
  block: number;
  name: string;
  vertices: number;
  type: string;
}

export interface StudioSlider {
  name: string;
  source: 'osp' | 'tri';
  shapes: string[];
  small: number;
  big: number;
  kind: SliderKind;
  invert: boolean;
  hidden: boolean;
  usable: boolean;
  refusal: string;
}

export interface SliderListing {
  shapes: StudioShape[];
  sets: string[];
  set: string;
  sliders: StudioSlider[];
}

export interface ShapeChange {
  block: number;
  name: string;
  moved: number;
  maxMove: number;
  beforeMin: number[];
  beforeMax: number[];
  afterMin: number[];
  afterMax: number[];
  uvMoved: number;
  zappedVertices: number;
  removedTriangles: number;
}

export interface StudioReport {
  dryRun: boolean;
  saved: string;
  moved: number;
  removedTriangles: number;
  shapes: ShapeChange[];
  geometry: NifGeo | null;
}

export interface PresetValue {
  name: string;
  small: number | null;
  big: number | null;
}

export interface SliderPreset {
  name: string;
  set: string;
  groups: string[];
  sliders: PresetValue[];
}

export interface CategorySlider {
  name: string;
  display: string;
}

export interface SliderCategory {
  name: string;
  hidden: boolean;
  sliders: CategorySlider[];
}

export interface CategoryListing {
  categories: SliderCategory[];
  files: string[];
  failed: { file: string; error: string }[];
}

export interface PresetSaveChoice {
  presetPath: string;
  name: string;
  set: string;
  small: SliderWeight[];
  big: SliderWeight[];
  groups: string[] | null;
  overwrite: boolean;
}

export interface PresetWeights {
  weights: SliderWeight[];
  unknown: string[];
  skipped: string[];
}

export interface BatchSet {
  osp: string;
  set: string;
  output: string;
  ok: boolean;
  error: string;
  moved: number;
}

export interface BatchReport {
  dryRun: boolean;
  built: number;
  failed: number;
  missingSets: string[];
  sets: BatchSet[];
}

export interface BatchChoice {
  osps: string[];
  sets: string[];
  shapeData: string;
  dataDir: string;
  presetPath: string;
  preset: string;
  size: PresetSize;
  overwrite: boolean;
}

export type ConformMode = 'push_out' | 'snap';

export interface ConformChoice {
  bodyPath: string;
  bodyBlock: number;
  blocks: number[] | null;
  mode: ConformMode;
  offset: number;
  maxDistance: number;
  files: SliderFiles;
  weights: SliderWeight[];
}

const list = <T>(value: unknown): T[] => (Array.isArray(value) ? (value as T[]) : []);
const text = (value: unknown): string => (typeof value === 'string' ? value : '');
const num = (value: unknown): number => (typeof value === 'number' && Number.isFinite(value) ? value : 0);
const triple = (value: unknown): number[] => list<unknown>(value).map(num);
const maybe = (value: unknown): number | null => (typeof value === 'number' && Number.isFinite(value) ? value : null);
const kindOf = (value: unknown): SliderKind => (value === 'uv' ? 'uv' : value === 'zap' ? 'zap' : 'morph');

function parseObject(raw: string): Record<string, unknown> {
  let parsed: unknown;
  try {
    parsed = JSON.parse(raw);
  } catch {
    throw new Error('the slider studio answered with something that is not JSON');
  }
  if (typeof parsed !== 'object' || parsed === null || Array.isArray(parsed)) {
    throw new Error('the slider studio answered with something that is not an object');
  }
  const body = parsed as Record<string, unknown>;
  if (typeof body.error === 'string') throw new Error(body.error);
  return body;
}

export function parseListing(raw: string): SliderListing {
  const body = parseObject(raw);
  return {
    shapes: list<Record<string, unknown>>(body.shapes).map(s => ({
      block: num(s.block), name: text(s.name), vertices: num(s.vertices), type: text(s.type),
    })),
    sets: list<unknown>(body.sets).map(text),
    set: text(body.set),
    sliders: list<Record<string, unknown>>(body.sliders).map(s => ({
      name: text(s.name),
      source: s.source === 'tri' ? 'tri' : 'osp',
      shapes: list<unknown>(s.shapes).map(text),
      small: num(s.small),
      big: num(s.big),
      kind: kindOf(s.kind),
      invert: s.invert === true,
      hidden: s.hidden === true,
      usable: s.usable === true,
      refusal: text(s.refusal),
    })),
  };
}

export function parseGeometry(value: unknown): NifGeo | null {
  if (typeof value !== 'object' || value === null || !Array.isArray((value as { shapes?: unknown }).shapes)) return null;
  return value as NifGeo;
}

export function parseStudioReport(raw: string): StudioReport {
  const body = parseObject(raw);
  return {
    geometry: parseGeometry(body.geometry),
    dryRun: body.dry_run === true,
    saved: text(body.saved),
    moved: num(body.moved),
    removedTriangles: num(body.removed_triangles),
    shapes: list<Record<string, unknown>>(body.shapes).map(s => ({
      block: num(s.block),
      name: text(s.name),
      moved: num(s.moved),
      maxMove: num(s.max_move),
      beforeMin: triple(s.before_min),
      beforeMax: triple(s.before_max),
      afterMin: triple(s.after_min),
      afterMax: triple(s.after_max),
      uvMoved: num(s.uv_moved),
      zappedVertices: num(s.zapped_vertices),
      removedTriangles: num(s.removed_triangles),
    })),
  };
}

const weightList = (value: unknown): SliderWeight[] =>
  list<Record<string, unknown>>(value).map(w => ({ name: text(w.name), weight: num(w.weight) }));

export function parsePresets(raw: string): SliderPreset[] {
  return list<Record<string, unknown>>(parseObject(raw).presets).map(p => ({
    name: text(p.name),
    set: text(p.set),
    groups: list<unknown>(p.groups).map(text).filter(g => g !== ''),
    sliders: list<Record<string, unknown>>(p.sliders).map(v => ({ name: text(v.name), small: maybe(v.small), big: maybe(v.big) })),
  }));
}

export function parseCategories(raw: string): CategoryListing {
  const body = parseObject(raw);
  return {
    categories: list<Record<string, unknown>>(body.categories).map(c => ({
      name: text(c.name),
      hidden: c.hidden === true,
      sliders: list<Record<string, unknown>>(c.sliders).map(v => ({ name: text(v.name), display: text(v.display) }))
        .filter(v => v.name !== ''),
    })),
    files: list<unknown>(body.files).map(text),
    failed: list<Record<string, unknown>>(body.failed).map(f => ({ file: text(f.file), error: text(f.error) })),
  };
}

export function parsePresetWeights(raw: string): PresetWeights {
  const body = parseObject(raw);
  return { weights: weightList(body.weights), unknown: list<unknown>(body.unknown).map(text), skipped: list<unknown>(body.skipped).map(text) };
}

export function parseBatchReport(raw: string): BatchReport {
  const body = parseObject(raw);
  return {
    dryRun: body.dry_run === true,
    built: num(body.built),
    failed: num(body.failed),
    missingSets: list<unknown>(body.missing_sets).map(text),
    sets: list<Record<string, unknown>>(body.sets).map(s => ({
      osp: text(s.osp), set: text(s.set), output: text(s.output), ok: s.ok === true, error: text(s.error), moved: num(s.moved),
    })),
  };
}

const plural = (count: number, one: string, many: string) => `${count} ${count === 1 ? one : many}`;

export function describeStudioReport(report: StudioReport): string {
  const moved = report.shapes.length === 0
    ? 'no vertex moved'
    : `${plural(report.moved, 'vertex', 'vertices')} moved in ${plural(report.shapes.length, 'shape', 'shapes')}`;
  const zapped = report.removedTriangles > 0 ? `${moved}, ${plural(report.removedTriangles, 'triangle', 'triangles')} zapped` : moved;
  return report.saved === '' ? zapped : `${zapped}; saved ${report.saved}`;
}

export const formatBox = (min: number[], max: number[]): string => {
  const point = (p: number[]) => p.map(v => v.toFixed(2)).join(', ');
  return min.length === 3 && max.length === 3 ? `${point(min)} to ${point(max)}` : '';
};

export const listSliders = async (host: NifHost, nifPath: string, files: SliderFiles): Promise<SliderListing> =>
  parseListing(await host.SliderList(nifPath, files.osp, files.osd, files.tri, files.set));

export const runSliders = async (host: NifHost, nifPath: string, outNif: string, files: SliderFiles,
                                 weights: SliderWeight[], dryRun: boolean): Promise<StudioReport> =>
  parseStudioReport(await host.SliderApply(nifPath, outNif, files.osp, files.osd, files.tri, files.set, weights,
                                           dryRun, false, '', dryRun));

export const runConform = async (host: NifHost, outfitPath: string, outNif: string, choice: ConformChoice,
                                 dryRun: boolean): Promise<StudioReport> =>
  parseStudioReport(await host.SliderConform(outfitPath, outNif, choice.bodyPath, choice.bodyBlock, choice.blocks,
                                             choice.mode, choice.offset, choice.maxDistance, choice.files.osp,
                                             choice.files.osd, choice.files.tri, choice.files.set,
                                             choice.weights.length > 0 ? choice.weights : null, dryRun, false, '', dryRun));

export const listPresets = async (host: NifHost, presetPath: string): Promise<SliderPreset[]> =>
  parsePresets(await host.SliderPresets(presetPath));

export const presetWeights = async (host: NifHost, nifPath: string, files: SliderFiles, presetPath: string, preset: string,
                                    size: PresetSize): Promise<PresetWeights> =>
  parsePresetWeights(await host.SliderPresetWeights(nifPath, presetPath, preset, size, files.osp, files.osd, files.tri,
                                                    files.set));

export const savePreset = async (host: NifHost, choice: PresetSaveChoice): Promise<string> =>
  text(parseObject(await host.SliderSavePreset(choice.presetPath, choice.name, 'big', choice.set, choice.big,
                                               choice.overwrite, choice.small, choice.groups)).saved);

export const listCategories = async (host: NifHost, path: string): Promise<CategoryListing> =>
  parseCategories(await host.SliderCategories(path));

export const batchBuild = async (host: NifHost, choice: BatchChoice, dryRun: boolean): Promise<BatchReport> =>
  parseBatchReport(await host.SliderBatchBuild(choice.osps, choice.sets, choice.shapeData, dryRun ? '' : choice.dataDir,
                                               choice.presetPath, choice.preset, choice.size, dryRun, choice.overwrite));

export type PreviewSide = 'body' | 'outfit';

export const previewKey = (side: PreviewSide, shape: NifShapeGeo, index: number): string =>
  `${side}:${shape.block ?? `i${index}`}`;

export function parseGeoReply(raw: string): NifGeo {
  let parsed: unknown;
  try {
    parsed = JSON.parse(raw);
  } catch {
    throw new Error('the geometry reply is not JSON');
  }
  const error = (parsed as { error?: unknown } | null)?.error;
  if (typeof error === 'string') throw new Error(error);
  const geo = parseGeometry(parsed);
  if (geo === null) throw new Error('the geometry reply holds no shapes');
  return geo;
}

export function previewGeo(body: NifGeo | null, outfit: NifGeo | null, hidden: ReadonlySet<string>): NifGeo | null {
  const shapes: NifShapeGeo[] = [];
  body?.shapes.forEach((shape, index) => { if (!hidden.has(previewKey('body', shape, index))) shapes.push(shape); });
  outfit?.shapes.forEach((shape, index) => { if (!hidden.has(previewKey('outfit', shape, index))) shapes.push(shape); });
  return shapes.length === 0 ? null : { fo4: (body ?? outfit)?.fo4 ?? true, shapes };
}
