import { useEffect, useMemo, useRef, useState } from 'react';
import type { NifHost } from '../../core/backend';
import { listCategories, listPresets, type SliderCategory, type SliderPreset } from './sliderStudioClient';
import { filterPresets, loadSettings, presetGroups } from './sliderStudioModel';
import type { SliderBody } from './useSliderBody';
import type { StudioNif, StudioPrefs, StudioStatus } from './useStudioBase';

const PRESET_OPEN = 'BodySlide slider presets (*.xml)|*.xml|All files|*.*';

export function useStudioLibrary(nif: StudioNif, status: StudioStatus, prefs: StudioPrefs, files: SliderBody['files']) {
  const { guard, pick, setNotice } = status;
  const { settings, updateSettings } = prefs;
  const [archivedPresetPath, setArchivedPresetPath] = useState('');
  const [collapsed, setCollapsed] = useState<ReadonlySet<string>>(new Set());
  const [categories, setCategories] = useState<SliderCategory[]>([]);
  const [presets, setPresets] = useState<SliderPreset[]>([]);
  const [presetName, setPresetName] = useState('');
  const [presetQuery, setPresetQuery] = useState('');
  const [presetGroup, setPresetGroup] = useState('');
  const restored = useRef(false);

  const shownPresets = useMemo(
    () => filterPresets(presets, { query: presetQuery, group: presetGroup, set: files.set, hideOutfit: settings.hideOutfitPresets }),
    [presets, presetQuery, presetGroup, files.set, settings.hideOutfitPresets],
  );
  const knownGroups = useMemo(() => presetGroups(presets), [presets]);
  const currentPreset = presets.find(p => p.name === presetName);

  const readCategories = async (host: NifHost, path: string) => {
    const loaded = await listCategories(host, path);
    setCategories(loaded.categories);
    setCollapsed(new Set(loaded.categories.filter(c => c.hidden).map(c => c.name)));
    updateSettings({ categoryPath: path });
    const failed = loaded.failed.length > 0 ? `; could not read ${loaded.failed.map(f => f.file).join(', ')}` : '';
    setNotice(`${loaded.categories.length} slider categories from ${loaded.files.length} files${failed}`);
  };

  const activePresetPath = archivedPresetPath || settings.presetPath;
  const presetIsArchived = archivedPresetPath !== '';

  const readPresets = async (host: NifHost, path: string, archived = false) => {
    const loaded = await listPresets(host, path);
    setPresets(loaded);
    setPresetName(name => (loaded.some(p => p.name === name) ? name : ''));
    if (archived) {
      setArchivedPresetPath(path);
    } else {
      setArchivedPresetPath('');
      updateSettings({ presetPath: path });
    }
    setNotice(`${loaded.length} presets in ${path}`);
  };

  useEffect(() => {
    if (restored.current || !nif) return;
    restored.current = true;
    const { categoryPath, presetPath } = loadSettings();
    void (async () => {
      // A folder from the last session may be gone; the studio then starts without it instead of showing an error.
      if (categoryPath !== '') await readCategories(nif, categoryPath).catch(() => updateSettings({ categoryPath: '' }));
      if (presetPath !== '') await readPresets(nif, presetPath).catch(() => updateSettings({ presetPath: '' }));
    })();
    // Runs once, when the panel opens with a NIF bridge.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [nif]);

  const chooseCategories = () => guard(async () => {
    const picked = nif ? await nif.BrowseForFolder('Select the BodySlide SliderCategories folder') : '';
    if (nif && picked) await readCategories(nif, picked);
  });

  const choosePresets = () => guard(async () => {
    const picked = await pick('Select a BodySlide slider preset file', PRESET_OPEN);
    if (nif && picked) await readPresets(nif, picked);
  });

  return {
    categories, collapsed, setCollapsed, presets, presetName, setPresetName, presetQuery, setPresetQuery,
    presetGroup, setPresetGroup, shownPresets, knownGroups, currentPreset, activePresetPath, presetIsArchived,
    readPresets, chooseCategories, choosePresets,
  };
}

export type StudioLibrary = ReturnType<typeof useStudioLibrary>;
