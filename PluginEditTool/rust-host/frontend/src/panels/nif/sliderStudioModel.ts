import type { PresetSize, SliderCategory, SliderPreset, SliderWeight, StudioSlider } from './sliderStudioClient';

/** One slider's two BodySlide sizes, in percent (0 to 100) as BodySlide shows them. */
export interface SizeValues {
  small: number;
  big: number;
}

export type ValueMap = Record<string, SizeValues>;

export const PERCENT = 100;
export const SIZE_LABEL: Record<PresetSize, string> = { small: 'Low', big: 'High' };
export const batchKey = (osp: string, set: string) => `${osp}::${set}`;

export const clampPercent = (value: number): number =>
  (Number.isFinite(value) ? Math.min(PERCENT, Math.max(0, Math.round(value))) : 0);

/** The .osp defaults every slider starts at, like BodySlide does before a preset is chosen. */
export function defaultValues(sliders: StudioSlider[]): ValueMap {
  const out: ValueMap = {};
  for (const slider of sliders) out[slider.name] = { small: clampPercent(slider.small), big: clampPercent(slider.big) };
  return out;
}

export const valueOf = (values: ValueMap, name: string, size: PresetSize): number => values[name]?.[size] ?? 0;

/** Sets one size, or both when the studio is in single-size mode, so a single-size body never drifts apart. */
export function setValue(values: ValueMap, name: string, size: PresetSize, percent: number, linked: boolean): ValueMap {
  const value = clampPercent(percent);
  const current = values[name] ?? { small: 0, big: 0 };
  return { ...values, [name]: linked ? { small: value, big: value } : { ...current, [size]: value } };
}

/** The weights the native side applies for one size: usable sliders that move something. */
export function weightsFor(sliders: StudioSlider[], values: ValueMap, size: PresetSize): SliderWeight[] {
  const out: SliderWeight[] = [];
  for (const slider of sliders) {
    const percent = valueOf(values, slider.name, size);
    if (slider.usable && (percent > 0 || slider.invert)) out.push({ name: slider.name, weight: percent / PERCENT });
  }
  return out;
}

/** Every usable slider of one size, zeros included, which is what a saved preset holds. */
export const allWeights = (sliders: StudioSlider[], values: ValueMap, size: PresetSize): SliderWeight[] =>
  sliders.filter(s => s.usable).map(s => ({ name: s.name, weight: valueOf(values, s.name, size) / PERCENT }));

export const changedFromDefault = (slider: StudioSlider, values: ValueMap): boolean =>
  valueOf(values, slider.name, 'small') !== clampPercent(slider.small) || valueOf(values, slider.name, 'big') !== clampPercent(slider.big);

export const sizesDiffer = (values: ValueMap): boolean => Object.values(values).some(v => v.small !== v.big);

export interface ShownSlider {
  slider: StudioSlider;
  display: string;
}

export interface SliderGroup {
  name: string;
  hidden: boolean;
  sliders: ShownSlider[];
}

export const UNCATEGORIZED = 'Other';

export interface SliderFilter {
  query: string;
  showHidden: boolean;
  changedOnly: boolean;
  values: ValueMap;
}

const tokens = (query: string): string[] => query.toLowerCase().split(/\s+/).filter(Boolean);

/**
 * Groups the body's sliders by the BodySlide categories that name them, in category order, with the rest last.
 * A slider listed in two categories shows in the first. Every search word has to match the slider's name, its
 * display name or its category's name.
 */
export function groupSliders(sliders: StudioSlider[], categories: SliderCategory[], filter: SliderFilter): SliderGroup[] {
  const placed = new Map<string, { category: string; display: string }>();
  for (const category of categories) {
    for (const entry of category.sliders) {
      if (!placed.has(entry.name)) placed.set(entry.name, { category: category.name, display: entry.display });
    }
  }
  const words = tokens(filter.query);
  const groups = new Map<string, SliderGroup>();
  for (const category of categories) {
    if (!groups.has(category.name)) groups.set(category.name, { name: category.name, hidden: category.hidden, sliders: [] });
  }
  const other: SliderGroup = { name: UNCATEGORIZED, hidden: false, sliders: [] };
  for (const slider of sliders) {
    if (slider.hidden && !filter.showHidden) continue;
    if (filter.changedOnly && !changedFromDefault(slider, filter.values)) continue;
    const where = placed.get(slider.name);
    const display = where?.display || slider.name;
    const haystack = `${slider.name} ${display} ${where?.category ?? UNCATEGORIZED}`.toLowerCase();
    if (!words.every(word => haystack.includes(word))) continue;
    const group = where ? groups.get(where.category) : undefined;
    (group ?? other).sliders.push({ slider, display });
  }
  return [...groups.values(), other].filter(g => g.sliders.length > 0);
}

/**
 * Words that mark an outfit or clothed preset. OBody leaves presets with these words out of random picks so a nude
 * body does not get an outfit shape; the studio offers the same filter for its preset list.
 */
export const OUTFIT_PRESET_WORDS = ['cloth', 'outfit', 'nevernude', 'bikini', 'feet', 'hands', 'push', 'cleavage', 'armor'];

export const isOutfitPreset = (name: string): boolean => {
  const lower = name.toLowerCase();
  return lower.endsWith('-refit') || OUTFIT_PRESET_WORDS.some(word => lower.includes(word));
};

export interface PresetFilter {
  query: string;
  group: string;
  set: string;
  hideOutfit: boolean;
}

export const presetGroups = (presets: SliderPreset[]): string[] =>
  [...new Set(presets.flatMap(p => p.groups))].sort((a, b) => a.localeCompare(b));

export function filterPresets(presets: SliderPreset[], filter: PresetFilter): SliderPreset[] {
  const words = tokens(filter.query);
  return presets.filter(preset => {
    if (filter.hideOutfit && isOutfitPreset(preset.name)) return false;
    if (filter.group !== '' && !preset.groups.includes(filter.group)) return false;
    if (filter.set !== '' && preset.set !== '' && preset.set !== filter.set) return false;
    const lower = preset.name.toLowerCase();
    return words.every(word => lower.includes(word));
  });
}

export const parseGroupList = (text: string): string[] =>
  [...new Set(text.split(',').map(g => g.trim()).filter(Boolean))];

const STORAGE_KEY = 'fo4ide.sliderStudio';

export interface StudioSettings {
  categoryPath: string;
  presetPath: string;
  dualSize: boolean;
  hideOutfitPresets: boolean;
  shapeData: string;
  dataDir: string;
}

export const DEFAULT_SETTINGS: StudioSettings = {
  categoryPath: '', presetPath: '', dualSize: false, hideOutfitPresets: false, shapeData: '', dataDir: '',
};

export function parseSettings(raw: string | null): StudioSettings {
  if (raw === null) return { ...DEFAULT_SETTINGS };
  try {
    const parsed = JSON.parse(raw) as Partial<Record<keyof StudioSettings, unknown>>;
    const textOf = (value: unknown) => (typeof value === 'string' ? value : '');
    return {
      categoryPath: textOf(parsed.categoryPath),
      presetPath: textOf(parsed.presetPath),
      dualSize: parsed.dualSize === true,
      hideOutfitPresets: parsed.hideOutfitPresets === true,
      shapeData: textOf(parsed.shapeData),
      dataDir: textOf(parsed.dataDir),
    };
  } catch {
    return { ...DEFAULT_SETTINGS };
  }
}

export function loadSettings(): StudioSettings {
  try {
    return parseSettings(localStorage.getItem(STORAGE_KEY));
  } catch {
    return { ...DEFAULT_SETTINGS };
  }
}

export function storeSettings(settings: StudioSettings): void {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(settings));
  } catch {
    // Storage can be full or off; the studio still works, it just forgets the folders next time.
  }
}

/** Picks one item at random, or undefined from an empty list. */
export const randomItem = <T>(items: readonly T[], random: () => number = Math.random): T | undefined =>
  items[Math.floor(random() * items.length)];

/** The clock that decides whether two slider moves merge into one undo step. */
export const editClock = (): number => Date.now();
