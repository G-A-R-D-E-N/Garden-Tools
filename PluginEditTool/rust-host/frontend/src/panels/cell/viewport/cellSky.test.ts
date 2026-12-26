import * as THREE from 'three';
import { describe, expect, it } from 'vitest';
import { buildCellLightRig, cellLightBase, DEFAULT_LIGHTING_SETTINGS, type CellLightingData } from './cellLighting';
import {
  DEFAULT_SKY_TIMING, SLOT_DAY, SLOT_NIGHT, applySkyFrame, buildSkyDome, dayWeight, domeColourAt, fogDistances,
  formatSkyHour, parseCellSky, sampleColour, sampleStops, selectWeather, skyFrame, sunAngles, timeStops, type CellSkyData,
  type WeatherSky,
} from './cellSky';

const row = (slots: [number, number, number][]) => slots;

const clearRows = {
  skyUpper: row([[33, 44, 64], [38, 64, 99], [27, 37, 53], [3, 7, 9], [15, 22, 30], [46, 64, 90], [36, 47, 70], [11, 18, 25]]),
  skyLower: row([[98, 119, 154], [92, 122, 157], [100, 120, 161], [17, 25, 34], [53, 67, 92], [99, 121, 160], [99, 115, 161], [42, 52, 73]]),
  horizon: row([[181, 128, 116], [130, 145, 162], [158, 106, 92], [27, 37, 47], [77, 83, 99], [177, 135, 122], [160, 122, 109], [63, 66, 75]]),
  ambient: row([[82, 82, 82], [93, 93, 93], [62, 62, 62], [2, 2, 2], [82, 82, 82], [89, 89, 89], [77, 77, 77], [17, 17, 17]]),
  sunlight: row([[83, 102, 128], [225, 225, 225], [78, 96, 117], [53, 70, 87], [50, 68, 88], [255, 181, 152], [220, 142, 122], [61, 81, 104]]),
  fogFar: row([[139, 143, 176], [166, 192, 221], [99, 109, 141], [43, 58, 73], [79, 99, 130], [139, 164, 209], [137, 160, 207], [71, 90, 119]]),
};

const clear: WeatherSky = {
  formKey: '0015CA:Fallout4.esm', editorId: 'CommonwealthClear', chance: 50, colors: clearRows,
  fog: [3000, 250000, 800, 250000],
};

const legacyRows = Object.fromEntries(
  Object.entries(clearRows).map(([group, slots]) => [group, slots.slice(0, 4)]),
) as WeatherSky['colors'];
const legacy: WeatherSky = { formKey: '0000AA:Mod.esp', editorId: 'Old', chance: 10, colors: legacyRows, fog: null };

const data: CellSkyData = { climateFormKey: '000100:Fallout4.esm', timing: DEFAULT_SKY_TIMING, weathers: [clear, legacy] };

const slotOf = (hour: number) => sampleStops(timeStops(DEFAULT_SKY_TIMING, 8), hour, slot => slot);

describe('timeStops', () => {
  it('orders the 8 stored slots chronologically around the climate windows', () => {
    const slots = timeStops(DEFAULT_SKY_TIMING, 8).map(s => s.slot);
    expect(slots).toEqual([3, 4, 0, 5, 1, 1, 6, 2, 7, 3]);
    const hours = timeStops(DEFAULT_SKY_TIMING, 8).map(s => s.hour);
    expect(hours).toEqual([...hours].sort((a, b) => a - b));
    expect(hours[0]).toBe(DEFAULT_SKY_TIMING.sunriseBegin);
    expect(hours[hours.length - 1]).toBe(DEFAULT_SKY_TIMING.sunsetEnd);
  });

  it('uses only night, sunrise, day and sunset for a 4 slot weather', () => {
    expect(timeStops(DEFAULT_SKY_TIMING, 4).map(s => s.slot)).toEqual([3, 0, 1, 1, 2, 3]);
  });
});

describe('sampleStops and sampleColour', () => {
  it('holds night outside the sunrise and sunset windows and across midnight', () => {
    for (const hour of [0, 2, 4.9, 21, 23.5, 24, 26, -1]) {
      expect(sampleColour(clearRows.skyUpper, DEFAULT_SKY_TIMING, hour)).toEqual([3, 7, 9]);
    }
  });

  it('returns the exact slot colour at each anchor hour', () => {
    expect(sampleColour(clearRows.skyUpper, DEFAULT_SKY_TIMING, 7)).toEqual([33, 44, 64]);
    expect(sampleColour(clearRows.skyUpper, DEFAULT_SKY_TIMING, 12)).toEqual([38, 64, 99]);
    expect(sampleColour(clearRows.skyUpper, DEFAULT_SKY_TIMING, 19)).toEqual([27, 37, 53]);
    expect(sampleColour(clearRows.sunlight, DEFAULT_SKY_TIMING, 8)).toEqual([255, 181, 152]);
  });

  it('blends linearly between neighbouring slots', () => {
    const mid = sampleColour(clearRows.skyUpper, DEFAULT_SKY_TIMING, 5.5);
    expect(mid[0]).toBeCloseTo((3 + 15) / 2, 6);
    expect(mid[2]).toBeCloseTo((9 + 30) / 2, 6);
  });

  it('runs night to day for a 4 slot weather without reading missing slots', () => {
    expect(sampleColour(legacyRows.skyUpper!, DEFAULT_SKY_TIMING, 7)).toEqual([33, 44, 64]);
    expect(sampleColour(legacyRows.skyUpper!, DEFAULT_SKY_TIMING, 9)).toEqual([38, 64, 99]);
    expect(sampleColour(legacyRows.skyUpper!, DEFAULT_SKY_TIMING, 1)).toEqual([3, 7, 9]);
  });

  it('walks the slots in time order across the day', () => {
    expect(slotOf(7)).toBe(0);
    expect(slotOf(13)).toBe(SLOT_DAY);
    expect(slotOf(23)).toBe(SLOT_NIGHT);
  });
});

describe('fog and sun', () => {
  it('blends the stored day and night fog distances by the day weight', () => {
    expect(dayWeight(DEFAULT_SKY_TIMING, 8, 12)).toBe(1);
    expect(dayWeight(DEFAULT_SKY_TIMING, 8, 2)).toBe(0);
    expect(dayWeight(DEFAULT_SKY_TIMING, 8, 7)).toBeCloseTo(0.5, 6);
    expect(fogDistances(clear.fog, 1)).toEqual({ near: 3000, far: 250000 });
    expect(fogDistances(clear.fog, 0)).toEqual({ near: 800, far: 250000 });
    expect(fogDistances(clear.fog, 0.5)!.near).toBeCloseTo(1900, 6);
    expect(fogDistances(null, 1)).toBeNull();
  });

  it('moves the sun from east over south to west and keeps it above the horizon at night', () => {
    const rise = sunAngles(DEFAULT_SKY_TIMING, 7);
    const noon = sunAngles(DEFAULT_SKY_TIMING, 13);
    const set = sunAngles(DEFAULT_SKY_TIMING, 19);
    expect(rise.rotationXY).toBeCloseTo(0, 6);
    expect(noon.rotationXY).toBeCloseTo(-90, 6);
    expect(set.rotationXY).toBeCloseTo(-180, 6);
    expect(noon.rotationZ).toBeCloseTo(75, 6);
    expect(sunAngles(DEFAULT_SKY_TIMING, 2).rotationZ).toBeGreaterThan(0);
  });
});

describe('selectWeather and skyFrame', () => {
  it('defaults to the first climate weather and falls back when a stored key is gone', () => {
    expect(selectWeather(data, null)).toBe(clear);
    expect(selectWeather(data, legacy.formKey)).toBe(legacy);
    expect(selectWeather(data, '00DEAD:Gone.esp')).toBe(clear);
    expect(selectWeather({ ...data, weathers: [] }, null)).toBeNull();
    expect(selectWeather(null, null)).toBeNull();
  });

  it('builds the cell lighting a viewport applies from the weather at the chosen hour', () => {
    const noon = skyFrame(data, null, 13)!;
    expect(noon.lighting.ambient).toEqual([93, 93, 93]);
    expect(noon.lighting.directional).toEqual([225, 225, 225]);
    expect(noon.lighting.fogNear).toBe(3000);
    expect(noon.lighting.fogNearColor).toEqual([166, 192, 221]);
    expect(noon.hasFog).toBe(true);
    expect(noon.horizon[0]).toBeCloseTo(130 / 255, 6);
    expect(skyFrame(data, null, 2)!.lighting.fogNear).toBe(800);
  });

  it('uses default timing when the climate has none and reports no fog without FNAM', () => {
    const frame = skyFrame({ ...data, timing: null, weathers: [legacy] }, null, 12)!;
    expect(frame.hasFog).toBe(false);
    expect(frame.lighting.fogFar).toBe(0);
    expect(frame.lighting.ambient).toEqual([93, 93, 93]);
  });

  it('returns null with nothing to preview', () => {
    expect(skyFrame(null, null, 12)).toBeNull();
    expect(skyFrame({ ...data, weathers: [] }, null, 12)).toBeNull();
  });
});

describe('formatSkyHour', () => {
  it('prints the hour as HH:MM and wraps 24 to midnight', () => {
    expect(formatSkyHour(12)).toBe('12:00');
    expect(formatSkyHour(6.25)).toBe('06:15');
    expect(formatSkyHour(24)).toBe('00:00');
  });
});

describe('domeColourAt', () => {
  const frame = { upper: [0, 0, 1] as [number, number, number], lower: [0, 1, 0] as [number, number, number], horizon: [1, 0, 0] as [number, number, number] };

  it('runs horizon, sky-lower, sky-upper and holds the horizon below the horizon', () => {
    expect(domeColourAt(frame, 0)).toEqual([1, 0, 0]);
    expect(domeColourAt(frame, 0.3)).toEqual([0, 1, 0]);
    expect(domeColourAt(frame, 1)).toEqual([0, 0, 1]);
    expect(domeColourAt(frame, -1)).toEqual([1, 0, 0]);
  });
});

describe('parseCellSky', () => {
  const weatherJson = { formKey: '000001:A.esm', editorId: 'W', chance: 5, colors: clearRows, fog: [1, 2, 3, 4] };

  it('keeps complete weathers and drops ones missing a required colour group or with ragged rows', () => {
    const partial: Record<string, unknown> = { ...clearRows };
    delete partial.skyUpper;
    const parsed = parseCellSky(JSON.stringify({
      climateFormKey: '000100:A.esm',
      timing: { sunriseBegin: 5, sunriseEnd: 9, sunsetBegin: 17, sunsetEnd: 21 },
      weathers: [
        weatherJson,
        { ...weatherJson, formKey: '000002:A.esm', colors: partial },
        { ...weatherJson, formKey: '000003:A.esm', colors: { ...clearRows, ambient: clearRows.ambient.slice(0, 4) } },
        { ...weatherJson, formKey: '000004:A.esm', colors: { ...clearRows, horizon: null } },
      ],
    }))!;
    expect(parsed.weathers.map(w => w.formKey)).toEqual(['000001:A.esm']);
    expect(parsed.weathers[0].fog).toEqual([1, 2, 3, 4]);
    expect(parsed.timing).toEqual(DEFAULT_SKY_TIMING);
  });

  it('treats an interior reply, bad timing and bad JSON as no sky', () => {
    expect(parseCellSky('{"cellFormKey":"1:A.esm","climateFormKey":null,"timing":null,"weathers":[]}')!.weathers).toEqual([]);
    const badTiming = parseCellSky(JSON.stringify({ timing: { sunriseBegin: 9, sunriseEnd: 5, sunsetBegin: 17, sunsetEnd: 21 }, weathers: [weatherJson] }))!;
    expect(badTiming.timing).toBeNull();
    expect(parseCellSky('not json').error).toBe('The sky reply could not be read.');
    expect(parseCellSky('null').error).toBe('The sky reply could not be read.');
  });
});

describe('applySkyFrame', () => {
  const cellLighting: CellLightingData = {
    ambient: [10, 10, 10], directional: [0, 0, 0], directionalRotationXY: 0, directionalRotationZ: 0, directionalFade: 1,
    fogNearColor: [0, 0, 0], fogNear: 0, fogFar: 0,
  };

  const rigWith = (lighting: CellLightingData | null) => {
    const scene = new THREE.Scene();
    const rig = buildCellLightRig(scene, cellLightBase(lighting, [], 50), new THREE.Vector3(), null);
    const dome = buildSkyDome(scene);
    return { rig, dome, scene };
  };

  it('swaps in the weather lighting and fog without rebuilding, then restores the cell base', () => {
    const { rig, dome, scene } = rigWith(cellLighting);
    const cellBase = rig.cellBase;
    applySkyFrame(rig, dome, data, DEFAULT_LIGHTING_SETTINGS, 50);
    expect(rig.base).not.toBe(cellBase);
    expect(rig.base.hemisphere).not.toBeNull();
    expect(rig.hemisphere.visible).toBe(true);
    expect(dome.mesh.visible).toBe(true);
    expect(rig.sun.visible).toBe(true);
    expect(scene.fog).not.toBeNull();
    expect((scene.fog as THREE.Fog).near).toBe(3000);

    applySkyFrame(rig, dome, data, { ...DEFAULT_LIGHTING_SETTINGS, sky: false }, 50);
    expect(rig.base).toBe(cellBase);
    expect(dome.mesh.visible).toBe(false);
    expect(scene.fog).toBeNull();
    rig.dispose();
    dome.dispose();
  });

  it('follows the chosen hour when the same rig is refreshed', () => {
    const { rig, dome, scene } = rigWith(null);
    applySkyFrame(rig, dome, data, { ...DEFAULT_LIGHTING_SETTINGS, skyHour: 2 }, 50);
    expect((scene.fog as THREE.Fog).near).toBe(800);
    applySkyFrame(rig, dome, data, { ...DEFAULT_LIGHTING_SETTINGS, skyHour: 13 }, 50);
    expect((scene.fog as THREE.Fog).near).toBe(3000);
    rig.dispose();
    dome.dispose();
  });

  it('shows no sky for neutral lighting, an interior reply or the Weather fog switch off', () => {
    const { rig, dome, scene } = rigWith(cellLighting);
    applySkyFrame(rig, dome, data, { ...DEFAULT_LIGHTING_SETTINGS, neutral: true }, 50);
    expect(dome.mesh.visible).toBe(false);
    expect(rig.base).toBe(rig.cellBase);
    applySkyFrame(rig, dome, { climateFormKey: null, timing: null, weathers: [] }, DEFAULT_LIGHTING_SETTINGS, 50);
    expect(dome.mesh.visible).toBe(false);
    applySkyFrame(rig, dome, data, { ...DEFAULT_LIGHTING_SETTINGS, skyFog: false }, 50);
    expect(dome.mesh.visible).toBe(true);
    expect(scene.fog).toBeNull();
    rig.dispose();
    dome.dispose();
  });
});
