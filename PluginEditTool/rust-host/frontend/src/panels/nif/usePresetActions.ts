import { useState } from 'react';
import { presetWeights, savePreset } from './sliderStudioClient';
import {
  PERCENT, allWeights, clampPercent, defaultValues, randomItem, sizesDiffer, type ValueMap,
} from './sliderStudioModel';
import type { SliderBody } from './useSliderBody';
import type { SliderEdits } from './useSliderEdits';
import type { StudioNif, StudioPrefs, StudioStatus } from './useStudioBase';
import type { StudioLibrary } from './useStudioLibrary';

const PRESET_SAVE = 'BodySlide slider presets (*.xml)|*.xml';

export function usePresetActions(
  nif: StudioNif, status: StudioStatus, prefs: StudioPrefs, body: SliderBody, edits: SliderEdits, library: StudioLibrary,
) {
  const { guard, setNotice } = status;
  const { settings, dual } = prefs;
  const { bodyPath, files, listing, values } = body;
  const { lastEdit, applyValues } = edits;
  const { shownPresets, presetName, setPresetName, activePresetPath, presetIsArchived, readPresets } = library;
  const [saveAs, setSaveAs] = useState(false);
  const [newPresetName, setNewPresetName] = useState('');
  const [newPresetGroups, setNewPresetGroups] = useState('');
  const [replacePreset, setReplacePreset] = useState(false);

  const applyPreset = (name: string) => guard(async () => {
    setPresetName(name);
    if (!nif || name === '' || bodyPath === '') return;
    const [small, big] = await Promise.all([
      presetWeights(nif, bodyPath, files, activePresetPath, name, 'small'),
      presetWeights(nif, bodyPath, files, activePresetPath, name, 'big'),
    ]);
    const next: ValueMap = defaultValues(listing.sliders);
    for (const w of small.weights) next[w.name] = { ...(next[w.name] ?? { small: 0, big: 0 }), small: clampPercent(w.weight * PERCENT) };
    for (const w of big.weights) next[w.name] = { ...(next[w.name] ?? { small: 0, big: 0 }), big: clampPercent(w.weight * PERCENT) };
    const split = !dual && sizesDiffer(next);
    if (!dual) for (const v of Object.values(next)) v.small = v.big;
    lastEdit.current = { name: '', at: 0 };
    applyValues(next, true);
    const left = [...big.unknown.map(n => `${n} (unknown)`), ...big.skipped.map(n => `${n} (moves no shape)`)];
    setNotice(`Loaded preset ${name}${left.length > 0 ? `; not applied: ${left.join(', ')}` : ''}${
      split ? '; it has different Low and High values, turn on Low and High to see both' : ''}`);
  });

  const randomPreset = () => {
    const pool = shownPresets.filter(p => p.name !== presetName);
    const chosen = randomItem(pool);
    if (chosen) void applyPreset(chosen.name);
  };

  const writePreset = (name: string, groups: string[] | null, overwrite: boolean) => guard(async () => {
    if (!nif) return;
    const target = !presetIsArchived && settings.presetPath !== ''
      ? settings.presetPath
      : await nif.BrowseForSave('Save the preset to', PRESET_SAVE);
    if (!target) return;
    const saved = await savePreset(nif, {
      presetPath: target, name, set: files.set, groups, overwrite,
      small: allWeights(listing.sliders, values, dual ? 'small' : 'big'),
      big: allWeights(listing.sliders, values, 'big'),
    });
    await readPresets(nif, saved, false);
    setPresetName(name);
    setSaveAs(false);
    setNotice(`Saved preset ${name} to ${saved}`);
  });

  return {
    saveAs, setSaveAs, newPresetName, setNewPresetName, newPresetGroups, setNewPresetGroups, replacePreset,
    setReplacePreset, applyPreset, randomPreset, writePreset,
  };
}
