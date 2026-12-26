import { useState } from 'react';
import { getNif } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { PresetSize } from './sliderStudioClient';
import { loadSettings, storeSettings, type StudioSettings } from './sliderStudioModel';

export type StudioNif = ReturnType<typeof getNif>;

export const toggleIn = (set: ReadonlySet<string>, key: string): ReadonlySet<string> => {
  const next = new Set(set);
  if (!next.delete(key)) next.add(key);
  return next;
};

export function useStudioStatus(nif: StudioNif) {
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');

  const guard = async (work: () => Promise<void>) => {
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (failure) {
      setError(errorText(failure));
    } finally {
      setBusy(false);
    }
  };

  const pick = async (title: string, filter: string) => (nif ? nif.BrowseForFile(title, filter) : '');

  return { busy, error, setError, notice, setNotice, guard, pick };
}

export type StudioStatus = ReturnType<typeof useStudioStatus>;

export function useStudioPrefs() {
  const [settings, setSettings] = useState<StudioSettings>(loadSettings);
  const [previewSize, setPreviewSize] = useState<PresetSize>('big');

  const dual = settings.dualSize;
  const sizes: PresetSize[] = dual ? ['small', 'big'] : ['big'];
  const shownSize: PresetSize = dual ? previewSize : 'big';

  const updateSettings = (change: Partial<StudioSettings>) => setSettings(current => {
    const next = { ...current, ...change };
    storeSettings(next);
    return next;
  });

  return { settings, updateSettings, previewSize, setPreviewSize, dual, sizes, shownSize };
}

export type StudioPrefs = ReturnType<typeof useStudioPrefs>;
