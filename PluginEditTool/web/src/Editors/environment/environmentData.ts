import type { HelpTopic } from '../help/helpTopic';
import { isCurveBase } from './curveModel';
import { BOOL_OPTIONS, matching, oneOf, prettyLabel, startsWith, type Hints, type Section } from '../record/recordModel';

export const ENV_TYPES = ['WATR', 'IMGS', 'IMAD', 'LGTM', 'CLMT'] as const;
export type EnvType = (typeof ENV_TYPES)[number];

export const ENV_NAMES: Record<EnvType, string> = {
  WATR: 'Water', IMGS: 'Image space', IMAD: 'Image space modifier', LGTM: 'Lighting template', CLMT: 'Climate',
};

export const SUN_TIMES = ['SunriseBegin', 'SunriseEnd', 'SunsetBegin', 'SunsetEnd'] as const;
const SUN_BASES = ['SunTexture', 'SunGlareTexture', ...SUN_TIMES, 'Volatility', 'MoonsPhaseLength'];

// Constraint: climate times are stored as one byte in steps of ten minutes after midnight, so 143 is 23:50.
export function clockOf(stored: string): string {
  const units = Math.min(143, Math.max(0, Math.trunc(Number(stored) || 0)));
  return `${String(Math.floor(units / 6)).padStart(2, '0')}:${String((units % 6) * 10).padStart(2, '0')}`;
}

export function storedOf(clock: string): string | null {
  const hit = /^(\d{1,2}):(\d{2})$/.exec(clock);
  if (!hit || Number(hit[1]) > 23 || Number(hit[2]) > 59) return null;
  return String(Math.min(143, Number(hit[1]) * 6 + Math.round(Number(hit[2]) / 10)));
}

export const MASSER_BIT = 64;
export const SECUNDA_BIT = 128;
export const PHASE_MASK = 63;

export function moonsOf(stored: string) {
  const value = Number(stored) || 0;
  return { phase: value & PHASE_MASK, masser: (value & MASSER_BIT) !== 0, secunda: (value & SECUNDA_BIT) !== 0 };
}

export const moonsValue = (phase: number, masser: boolean, secunda: boolean) =>
  String((Math.min(PHASE_MASK, Math.max(0, Math.trunc(phase))) | (masser ? MASSER_BIT : 0) | (secunda ? SECUNDA_BIT : 0)));


const general = (...names: string[]): Section => ({ id: 'general', title: 'General', match: oneOf('EDID', ...names) });

const IMGS_COMBINED = [
  'ENAMHDREyeAdaptSpeed', 'ENAMHDRTonemapE', 'ENAMHDRBloomThreshold', 'ENAMHDRBloomScale', 'ENAMHDRAutoExposureMinMax',
  'ENAMHDRSunlightScale', 'ENAMHDRSkyScale', 'ENAMCinematicSaturation', 'ENAMCinematicBrightness', 'ENAMCinematicContrast',
  'ENAMTintAmount', 'ENAMTintColorRed', 'ENAMTintColorGreen', 'ENAMTintColorBlue',
];

const KEY_COUNT_NOTE = 'Number of key frames in the matching time curve. It follows the curve: add or remove keys in the Time curves tab.';
const IMAD_CURVES = [
  'HDREyeAdaptSpeed', 'HDRBloomBlurRadius', 'HDRBloomThreshold', 'HDRScale', 'HDRTargetLumMin', 'HDRTargetLumMax',
  'HDRSunlightScale', 'HDRSkyScale', 'HDRUnused8', 'HDRUnused9', 'HDRUnused10', 'HDRUnused11', 'HDRUnused12', 'HDRUnused13',
  'HDRUnused14', 'HDRUnused15', 'HDRUnused16', 'CinematicSaturation', 'CinematicBrightness', 'CinematicContrast', 'CinematicUnused',
].flatMap(name => [`${name}Mult`, `${name}Add`]);
const IMAD_COUNTS = [
  ...IMAD_CURVES, 'TintColor', 'BlurRadius', 'DoubleVisionStrength', 'RadialBlurStrength', 'RadialBlurRampUp', 'RadialBlurStart',
  'DoFStrength', 'DoFDistance', 'DoFRange', 'RadialBlurRampDown', 'RadialBlurDownStart', 'FadeColor', 'MotionBlurStrength',
  'VignetteRadius', 'VignetteStrength',
];

export const ENV_LAYOUTS: Record<EnvType, { sections: Section[]; hints: Hints }> = {
  WATR: {
    sections: [
      general('Full', 'Name', 'Flags', 'Unused1', 'Unused2', 'Unused3', 'OpacityUnused', 'MaterialUnused', 'OpenSound', 'ConsumeSpell', 'ContactSpell', 'ImageSpace'),
      { id: 'colours', title: 'Colours', hint: 'Water colour and how see-through it is at shallow and deep ends.',
        match: startsWith('ShallowColor', 'DeepColor', 'ColorShallow', 'ColorDeep', 'ShallowAlpha', 'DeepAlpha', 'AlphaShallow', 'AlphaDeep', 'ReflectionColor', 'LightColor', 'DarkColor', 'DepthAmount') },
      { id: 'underwater', title: 'Underwater', match: startsWith('Underwater') },
      { id: 'waves', title: 'Waves', match: startsWith('Normal', 'ShallowNormal', 'DeepNormal', 'Displacement', 'Layer', 'Linear', 'Angular', 'Silt') },
      { id: 'shine', title: 'Reflection and sun', match: startsWith('Reflectivity', 'Fresnel', 'SurfaceEffect', 'Sun', 'Interior', 'ScreenSpace') },
    ],
    hints: {
      Flags: { flags: [{ bit: 0, name: 'Dangerous' }, { bit: 1, name: 'Unknown 1' }, { bit: 2, name: 'Directional Sound' }] },
      ImageSpace: { label: 'Image space' },
    },
  },
  IMGS: {
    sections: [
      general('LUT'),
      { id: 'hdr', title: 'HDR', match: startsWith('HDR') },
      { id: 'cinematic', title: 'Cinematic and tint', match: startsWith('Cinematic', 'Tint') },
      { id: 'focus', title: 'Depth of field', match: startsWith('DOF', 'SkyBlur', 'Vignette') },
      { id: 'combined', title: 'Combined block', hint: 'The older single block that stores HDR, cinematic and tint values together.', match: startsWith('ENAM') },
    ],
    hints: {
      LUT: { label: 'Colour grading texture (LUT)' },
      ...Object.fromEntries(IMGS_COMBINED.map(base => [base, { label: `Combined: ${prettyLabel(base.slice(4))}` }])),
    },
  },
  IMAD: {
    sections: [
      general('Animatable', 'Duration'),
      { id: 'curves', title: 'Time curves', hint: 'Key frames of each time curve. Adding or removing a key updates the key count for you. A curve a record does not have yet cannot be created here.', match: base => isCurveBase(base) || base.endsWith('Interpolators'), custom: true },
      { id: 'hdr', title: 'HDR', match: startsWith('HDR') },
      { id: 'cinematic', title: 'Cinematic', match: startsWith('Cinematic') },
      { id: 'blur', title: 'Blur', match: matching(/^(Blur|DoubleVision|RadialBlur|MotionBlur)/) },
      { id: 'focus', title: 'Focus and vignette', match: startsWith('DoF', 'Vignette') },
      { id: 'colour', title: 'Tint and fade', match: oneOf('TintColor', 'FadeColor') },
    ],
    hints: {
      Animatable: { options: BOOL_OPTIONS },
      RadialBlurUseTarget: { options: BOOL_OPTIONS, label: 'Radial blur uses target' },
      DoFUseTarget: { options: BOOL_OPTIONS, label: 'Depth of field uses target' },
      DoFFlags: { flags: [{ bit: 0, name: 'Mode - Front' }, { bit: 1, name: 'Mode - Back' }, { bit: 2, name: 'No Sky' }] },
      ...Object.fromEntries(IMAD_COUNTS.map(base => [base, { readonly: true, note: KEY_COUNT_NOTE, label: `${prettyLabel(base)} key count` }])),
    },
  },
  LGTM: {
    sections: [
      general('GodRays'),
      { id: 'unused', title: 'Unused', hint: 'Values the game no longer reads.', match: startsWith('Unused') },
      { id: 'colours', title: 'Colours', match: startsWith('AmbientColor', 'DirectionalColor') },
      { id: 'direction', title: 'Direction', match: startsWith('DirectionalRotation', 'DirectionalFade') },
      { id: 'fog', title: 'Fog', match: matching(/^(Fog|NearHeight|FarHeight|HighDensityScale|LightFade)/) },
      { id: 'cube', title: 'Ambient cube', hint: 'Ambient light from each of the six directions.', match: startsWith('Ambient') },
    ],
    hints: {},
  },
  CLMT: {
    sections: [
      general(),
      { id: 'weathers', title: 'Weathers', hint: 'The weathers this climate picks from, with the chance of each. A global, when set, replaces the chance while the game runs.',
        match: oneOf('WeatherTypes', 'Weather', 'WeatherChance', 'WeatherGlobal'), custom: true },
      { id: 'sun', title: 'Sun and moons', hint: 'Sun textures, when the sun rises and sets, how often the weather changes, and the moons.', match: oneOf(...SUN_BASES), custom: true },
      { id: 'model', title: 'Sky model', match: startsWith('Model') },
    ],
    hints: {
      SunTexture: { label: 'Sun texture' },
      SunGlareTexture: { label: 'Sun glare texture' },
      Volatility: { label: 'Volatility', note: 'Higher values change the weather more often.' },
      Model: { label: 'Sky model file' },
    },
  },
};

export const ENV_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'env-overview',
    title: 'Water, image spaces and lighting',
    body: 'Water sets how a body of water looks. An image space sets the colour and glow of the whole screen. An image space modifier changes an image space over time, for a scripted effect. A lighting template gives an interior cell its light and fog. A climate sets the weathers, the sun and the moons of an outdoor area.',
    related: ['env-colours', 'env-climate'],
  },
  {
    id: 'env-colours',
    title: 'Colours',
    body: 'Click a colour swatch to pick a colour. Water and lighting colours use whole numbers from 0 to 255. Image space tint colours use fractions from 0 to 1. The editor converts for you.',
    related: ['env-overview'],
  },
  {
    id: 'env-climate',
    title: 'Climates',
    body: 'A climate lists the weathers a worldspace or region can have and the chance of each one. The chances usually add up to 100. Sunrise and sunset are stored in steps of ten minutes, so a time you type is rounded to the nearest ten minutes. Volatility sets how often the weather changes. Moon phase length is in days.',
    related: ['env-overview'],
  },
  {
    id: 'env-curves',
    title: 'Time curves',
    body: 'An image space modifier changes values over its duration along time curves. This screen shows the number of key frames in each curve but does not edit the curve points yet.',
    related: ['env-overview'],
  },
];
