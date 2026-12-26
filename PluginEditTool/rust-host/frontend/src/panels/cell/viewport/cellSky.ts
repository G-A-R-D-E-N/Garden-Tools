import * as THREE from 'three';
import {
  cellLightBase, clampSkyHour, PHYSICAL_LIGHT_SCALE, refreshCellLights, type CellLightBase, type CellLightingData,
  type CellLightRig, type LightingSettings, type Vec3,
} from './cellLighting';

export const SKY_REQUIRED_GROUPS = ['skyUpper', 'skyLower', 'horizon', 'ambient', 'sunlight'] as const;
export const SKY_OPTIONAL_GROUPS = ['fogNear', 'fogFar'] as const;
export type SkyGroup = typeof SKY_REQUIRED_GROUPS[number] | typeof SKY_OPTIONAL_GROUPS[number];

export const SLOT_SUNRISE = 0;
export const SLOT_DAY = 1;
export const SLOT_SUNSET = 2;
export const SLOT_NIGHT = 3;
export const SLOT_EARLY_SUNRISE = 4;
export const SLOT_LATE_SUNRISE = 5;
export const SLOT_EARLY_SUNSET = 6;
export const SLOT_LATE_SUNSET = 7;
export const LEGACY_SLOT_COUNT = 4;
export const FULL_SLOT_COUNT = 8;

export const DEFAULT_SKY_TIMING = { sunriseBegin: 5, sunriseEnd: 9, sunsetBegin: 17, sunsetEnd: 21 };
export const MAX_SUN_ELEVATION_DEG = 75;
export const MIN_SUN_ELEVATION_DEG = 8;
export const DOME_LOWER_ELEVATION = 0.3;
export const DOME_SEGMENTS_WIDTH = 32;
export const DOME_SEGMENTS_HEIGHT = 16;

export type SkyTiming = typeof DEFAULT_SKY_TIMING;
export type SkyColourRows = Partial<Record<SkyGroup, Vec3[]>>;

export interface WeatherSky {
  formKey: string;
  editorId: string;
  chance: number;
  colors: SkyColourRows;
  fog: [number, number, number, number] | null;
}

export interface CellSkyData {
  climateFormKey: string | null;
  timing: SkyTiming | null;
  weathers: WeatherSky[];
  failed?: number;
  error?: string;
}

export interface SkyFrame {
  weather: WeatherSky;
  upper: Vec3;
  lower: Vec3;
  horizon: Vec3;
  lighting: CellLightingData;
  hasFog: boolean;
}

export interface SkyStop { hour: number; slot: number }

const isNumber = (value: unknown): value is number => typeof value === 'number' && Number.isFinite(value);

function parseRow(value: unknown): Vec3[] | null {
  if (!Array.isArray(value) || (value.length !== LEGACY_SLOT_COUNT && value.length !== FULL_SLOT_COUNT)) return null;
  const row: Vec3[] = [];
  for (const entry of value) {
    if (!Array.isArray(entry) || entry.length !== 3 || !entry.every(isNumber)) return null;
    row.push([entry[0], entry[1], entry[2]]);
  }
  return row;
}

function parseWeather(raw: unknown): WeatherSky | null {
  if (typeof raw !== 'object' || raw === null) return null;
  const source = raw as Record<string, unknown>;
  if (typeof source.formKey !== 'string') return null;
  const colorSource = typeof source.colors === 'object' && source.colors !== null
    ? source.colors as Record<string, unknown> : {};
  const colors: SkyColourRows = {};
  for (const group of [...SKY_REQUIRED_GROUPS, ...SKY_OPTIONAL_GROUPS]) {
    const row = parseRow(colorSource[group]);
    if (row) colors[group] = row;
  }
  const slots = colors.skyUpper?.length;
  if (!SKY_REQUIRED_GROUPS.every(group => colors[group]?.length === slots)) return null;
  const fog = Array.isArray(source.fog) && source.fog.length === 4 && source.fog.every(isNumber)
    ? source.fog as [number, number, number, number] : null;
  return {
    formKey: source.formKey,
    editorId: typeof source.editorId === 'string' ? source.editorId : '',
    chance: isNumber(source.chance) ? source.chance : 0,
    colors,
    fog,
  };
}

function parseTiming(raw: unknown): SkyTiming | null {
  if (typeof raw !== 'object' || raw === null) return null;
  const t = raw as Record<string, unknown>;
  if (![t.sunriseBegin, t.sunriseEnd, t.sunsetBegin, t.sunsetEnd].every(isNumber)) return null;
  const timing = {
    sunriseBegin: t.sunriseBegin as number, sunriseEnd: t.sunriseEnd as number,
    sunsetBegin: t.sunsetBegin as number, sunsetEnd: t.sunsetEnd as number,
  };
  const ordered = 0 <= timing.sunriseBegin && timing.sunriseBegin < timing.sunriseEnd
    && timing.sunriseEnd <= timing.sunsetBegin && timing.sunsetBegin < timing.sunsetEnd && timing.sunsetEnd <= 24;
  return ordered ? timing : null;
}

const UNREADABLE: CellSkyData = { climateFormKey: null, timing: null, weathers: [], error: 'The sky reply could not be read.' };

export function parseCellSky(text: string): CellSkyData {
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    return UNREADABLE;
  }
  if (typeof raw !== 'object' || raw === null) return UNREADABLE;
  const source = raw as Record<string, unknown>;
  const failed = Array.isArray(source.failed) ? source.failed : [];
  for (const entry of failed) console.warn('Cell sky: weather could not be read:', entry);
  const weathers = Array.isArray(source.weathers)
    ? source.weathers.map(parseWeather).filter((w): w is WeatherSky => w !== null) : [];
  return {
    climateFormKey: typeof source.climateFormKey === 'string' ? source.climateFormKey : null,
    timing: parseTiming(source.timing),
    weathers,
    failed: failed.length,
  };
}

export function timeStops(timing: SkyTiming, slotCount: number): SkyStop[] {
  const { sunriseBegin: rb, sunriseEnd: re, sunsetBegin: sb, sunsetEnd: se } = timing;
  const at = (begin: number, end: number, fraction: number) => begin + (end - begin) * fraction;
  if (slotCount < FULL_SLOT_COUNT) {
    return [
      { hour: rb, slot: SLOT_NIGHT }, { hour: at(rb, re, 0.5), slot: SLOT_SUNRISE }, { hour: re, slot: SLOT_DAY },
      { hour: sb, slot: SLOT_DAY }, { hour: at(sb, se, 0.5), slot: SLOT_SUNSET }, { hour: se, slot: SLOT_NIGHT },
    ];
  }
  return [
    { hour: rb, slot: SLOT_NIGHT }, { hour: at(rb, re, 0.25), slot: SLOT_EARLY_SUNRISE },
    { hour: at(rb, re, 0.5), slot: SLOT_SUNRISE }, { hour: at(rb, re, 0.75), slot: SLOT_LATE_SUNRISE },
    { hour: re, slot: SLOT_DAY }, { hour: sb, slot: SLOT_DAY },
    { hour: at(sb, se, 0.25), slot: SLOT_EARLY_SUNSET }, { hour: at(sb, se, 0.5), slot: SLOT_SUNSET },
    { hour: at(sb, se, 0.75), slot: SLOT_LATE_SUNSET }, { hour: se, slot: SLOT_NIGHT },
  ];
}

const SLOT_DAY_WEIGHT: Record<number, number> = {
  [SLOT_NIGHT]: 0, [SLOT_EARLY_SUNRISE]: 0.25, [SLOT_SUNRISE]: 0.5, [SLOT_LATE_SUNRISE]: 0.75, [SLOT_DAY]: 1,
  [SLOT_EARLY_SUNSET]: 0.75, [SLOT_SUNSET]: 0.5, [SLOT_LATE_SUNSET]: 0.25,
};

export function normaliseHour(hour: number): number {
  if (!Number.isFinite(hour)) return 12;
  return ((hour % 24) + 24) % 24;
}

export function formatSkyHour(hour: number): string {
  const total = Math.round(clampSkyHour(hour) * 60) % (24 * 60);
  return `${String(Math.floor(total / 60)).padStart(2, '0')}:${String(total % 60).padStart(2, '0')}`;
}

export function sampleStops(stops: readonly SkyStop[], hour: number, valueOf: (slot: number) => number): number {
  const t = normaliseHour(hour);
  const first = stops[0];
  const last = stops[stops.length - 1];
  if (t <= first.hour) return valueOf(first.slot);
  if (t >= last.hour) return valueOf(last.slot);
  for (let i = 1; i < stops.length; i++) {
    const a = stops[i - 1];
    const b = stops[i];
    if (t > b.hour) continue;
    const span = b.hour - a.hour;
    const f = span > 0 ? (t - a.hour) / span : 1;
    return valueOf(a.slot) + (valueOf(b.slot) - valueOf(a.slot)) * f;
  }
  return valueOf(last.slot);
}

export function sampleColour(row: readonly Vec3[], timing: SkyTiming, hour: number): Vec3 {
  const stops = timeStops(timing, row.length);
  return [0, 1, 2].map(channel => sampleStops(stops, hour, slot => row[slot][channel])) as Vec3;
}

export function dayWeight(timing: SkyTiming, slotCount: number, hour: number): number {
  return sampleStops(timeStops(timing, slotCount), hour, slot => SLOT_DAY_WEIGHT[slot]);
}

export function fogDistances(fog: WeatherSky['fog'], weight: number): { near: number; far: number } | null {
  if (!fog) return null;
  const [dayNear, dayFar, nightNear, nightFar] = fog;
  const mix = (night: number, day: number) => night + (day - night) * weight;
  return { near: mix(nightNear, dayNear), far: mix(nightFar, dayFar) };
}

export function sunAngles(timing: SkyTiming, hour: number): { rotationXY: number; rotationZ: number } {
  const rise = (timing.sunriseBegin + timing.sunriseEnd) / 2;
  const set = (timing.sunsetBegin + timing.sunsetEnd) / 2;
  const progress = Math.min(1, Math.max(0, (normaliseHour(hour) - rise) / (set - rise)));
  const elevation = MAX_SUN_ELEVATION_DEG * Math.sin(Math.PI * progress);
  return { rotationXY: -180 * progress, rotationZ: Math.max(MIN_SUN_ELEVATION_DEG, elevation) };
}

export function selectWeather(data: CellSkyData | null | undefined, formKey: string | null): WeatherSky | null {
  if (!data || data.weathers.length === 0) return null;
  return data.weathers.find(w => w.formKey === formKey) ?? data.weathers[0];
}

const unit = (colour: Vec3): Vec3 => [colour[0] / 255, colour[1] / 255, colour[2] / 255];

export function skyFrame(
  data: CellSkyData | null | undefined,
  formKey: string | null,
  hour: number,
): SkyFrame | null {
  const weather = selectWeather(data, formKey);
  if (!weather || !data) return null;
  const timing = data.timing ?? DEFAULT_SKY_TIMING;
  const row = (group: SkyGroup) => sampleColour(weather.colors[group] ?? weather.colors.horizon!, timing, hour);
  const slots = weather.colors.skyUpper!.length;
  const fogColour = row(weather.colors.fogFar ? 'fogFar' : weather.colors.fogNear ? 'fogNear' : 'horizon');
  const fog = fogDistances(weather.fog, dayWeight(timing, slots, hour));
  const angles = sunAngles(timing, hour);
  return {
    weather,
    upper: unit(row('skyUpper')),
    lower: unit(row('skyLower')),
    horizon: unit(row('horizon')),
    hasFog: fog !== null && fog.far > fog.near,
    lighting: {
      ambient: row('ambient'),
      directional: row('sunlight'),
      directionalRotationXY: angles.rotationXY,
      directionalRotationZ: angles.rotationZ,
      directionalFade: 1,
      fogNearColor: fogColour,
      fogNear: fog?.near ?? 0,
      fogFar: fog?.far ?? 0,
    },
  };
}

export const SKY_HEMISPHERE_GAIN = 0.65;

export function skyLightBase(frame: SkyFrame, cellBase: CellLightBase, sceneRadius: number, withFog: boolean): CellLightBase {
  const base = cellLightBase(frame.lighting, cellBase.lights, sceneRadius);
  return {
    ...base,
    hemisphere: {
      sky: frame.lower,
      ground: frame.horizon.map(c => c * 0.45) as Vec3,
      intensity: SKY_HEMISPHERE_GAIN * PHYSICAL_LIGHT_SCALE,
    },
    weatherFog: withFog && frame.hasFog,
  };
}

function mix(a: Vec3, b: Vec3, t: number): Vec3 {
  return [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
}

export function domeColourAt(frame: Pick<SkyFrame, 'upper' | 'lower' | 'horizon'>, elevation: number): Vec3 {
  const e = Math.min(1, Math.max(0, elevation));
  if (e <= DOME_LOWER_ELEVATION) return mix(frame.horizon, frame.lower, e / DOME_LOWER_ELEVATION);
  return mix(frame.lower, frame.upper, (e - DOME_LOWER_ELEVATION) / (1 - DOME_LOWER_ELEVATION));
}

export interface SkyDome {
  mesh: THREE.Mesh<THREE.SphereGeometry, THREE.MeshBasicMaterial>;
  setFrame: (frame: SkyFrame | null) => void;
  dispose: () => void;
}

export function buildSkyDome(scene: THREE.Scene): SkyDome {
  const geometry = new THREE.SphereGeometry(1, DOME_SEGMENTS_WIDTH, DOME_SEGMENTS_HEIGHT);
  geometry.rotateX(Math.PI / 2);
  const count = geometry.getAttribute('position').count;
  geometry.setAttribute('color', new THREE.BufferAttribute(new Float32Array(count * 3), 3));
  const material = new THREE.MeshBasicMaterial({
    vertexColors: true, side: THREE.BackSide, depthWrite: false, depthTest: false, fog: false, toneMapped: false,
  });
  const mesh = new THREE.Mesh(geometry, material);
  mesh.renderOrder = -1000;
  mesh.frustumCulled = false;
  mesh.visible = false;
  scene.add(mesh);
  const colour = new THREE.Color();
  const setFrame = (frame: SkyFrame | null) => {
    mesh.visible = frame !== null;
    if (!frame) return;
    const positions = geometry.getAttribute('position');
    const colours = geometry.getAttribute('color');
    for (let i = 0; i < count; i++) {
      const c = domeColourAt(frame, positions.getZ(i));
      colour.setRGB(c[0], c[1], c[2], THREE.SRGBColorSpace);
      colours.setXYZ(i, colour.r, colour.g, colour.b);
    }
    colours.needsUpdate = true;
  };
  return {
    mesh, setFrame,
    dispose: () => {
      geometry.dispose();
      material.dispose();
    },
  };
}

export function applySkyFrame(
  rig: CellLightRig,
  dome: SkyDome | null,
  data: CellSkyData | null | undefined,
  settings: LightingSettings,
  sceneRadius: number,
): void {
  const frame = settings.sky && !settings.neutral ? skyFrame(data, settings.skyWeather, settings.skyHour) : null;
  rig.base = frame ? skyLightBase(frame, rig.cellBase, sceneRadius, settings.skyFog) : rig.cellBase;
  dome?.setFrame(frame);
  refreshCellLights(rig, settings);
}
