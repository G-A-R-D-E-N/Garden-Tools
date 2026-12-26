import { useRef } from 'react';
import type { PresetSize, StudioSlider } from './sliderStudioClient';
import { defaultValues, editClock, setValue, sizesDiffer, type ValueMap } from './sliderStudioModel';
import type { SliderBody } from './useSliderBody';
import type { StudioPrefs } from './useStudioBase';
import type { StudioPreview } from './useStudioPreview';

const UNDO_LIMIT = 60;
const UNDO_MERGE_MS = 800;

export function useSliderEdits(prefs: StudioPrefs, preview: StudioPreview, body: SliderBody, setNotice: (text: string) => void) {
  const { updateSettings, previewSize, setPreviewSize, dual, shownSize } = prefs;
  const { clearFit, showBodyPreview } = preview;
  const { bodyPath, files, listing, values, setValues, history, setHistory } = body;
  const lastEdit = useRef({ name: '', at: 0 });

  const applyValues = (next: ValueMap, remember: boolean) => {
    if (remember) setHistory(past => [...past.slice(-(UNDO_LIMIT - 1)), values]);
    setValues(next);
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, next, shownSize);
  };

  const moveSlider = (name: string, size: PresetSize, percent: number) => {
    const now = editClock();
    const remember = lastEdit.current.name !== `${name}:${size}` || now - lastEdit.current.at > UNDO_MERGE_MS;
    lastEdit.current = { name: `${name}:${size}`, at: now };
    applyValues(setValue(values, name, size, percent, !dual), remember);
  };

  const resetSlider = (slider: StudioSlider) => {
    lastEdit.current = { name: '', at: 0 };
    applyValues({ ...values, [slider.name]: defaultValues([slider])[slider.name] }, true);
  };

  const resetAll = (zero: boolean) => {
    lastEdit.current = { name: '', at: 0 };
    const next = defaultValues(listing.sliders);
    if (zero) for (const name of Object.keys(next)) next[name] = { small: 0, big: 0 };
    applyValues(next, true);
    setNotice(zero ? 'All sliders set to 0' : 'All sliders back to their .osp defaults');
  };

  const copySize = (from: PresetSize) => {
    const to: PresetSize = from === 'big' ? 'small' : 'big';
    const next: ValueMap = {};
    for (const [name, v] of Object.entries(values)) next[name] = { ...v, [to]: v[from] };
    lastEdit.current = { name: '', at: 0 };
    applyValues(next, true);
  };

  const undo = () => {
    const previous = history[history.length - 1];
    if (!previous) return;
    lastEdit.current = { name: '', at: 0 };
    setHistory(history.slice(0, -1));
    setValues(previous);
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, previous, shownSize);
  };

  const switchDual = (on: boolean) => {
    updateSettings({ dualSize: on });
    if (!on) {
      setPreviewSize('big');
      if (sizesDiffer(values)) {
        const next: ValueMap = {};
        for (const [name, v] of Object.entries(values)) next[name] = { small: v.big, big: v.big };
        setHistory(past => [...past.slice(-(UNDO_LIMIT - 1)), values]);
        setValues(next);
        clearFit();
        showBodyPreview(bodyPath, files, listing.sliders, next, 'big');
        setNotice('Single size: every slider now uses its High value for both sizes');
        return;
      }
    }
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, values, on ? previewSize : 'big');
  };

  const choosePreviewSize = (size: PresetSize) => {
    setPreviewSize(size);
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, values, size);
  };

  return { lastEdit, applyValues, moveSlider, resetSlider, resetAll, copySize, undo, switchDual, choosePreviewSize };
}

export type SliderEdits = ReturnType<typeof useSliderEdits>;
