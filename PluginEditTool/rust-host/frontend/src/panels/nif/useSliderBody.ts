import { useState } from 'react';
import { NO_FILES, describeStudioReport, listSliders, runSliders, type SliderFiles, type SliderListing } from './sliderStudioClient';
import { defaultValues, weightsFor, type ValueMap } from './sliderStudioModel';
import type { StudioNif, StudioPrefs, StudioStatus } from './useStudioBase';
import type { StudioPreview } from './useStudioPreview';

const NIF_OPEN = 'NIF mesh (*.nif)|*.nif|All files|*.*';
const NIF_SAVE = 'NIF mesh (*.nif)|*.nif';

const EMPTY_LISTING: SliderListing = { shapes: [], sets: [], set: '', sliders: [] };

export function useSliderBody(nif: StudioNif, status: StudioStatus, prefs: StudioPrefs, preview: StudioPreview) {
  const { guard, pick, setNotice } = status;
  const { shownSize } = prefs;
  const { bodyGeo, setBodyGeo, clearFit, loadGeometry, showBodyPreview } = preview;
  const [bodyPath, setBodyPath] = useState('');
  const [bodyBlock, setBodyBlock] = useState(-1);
  const [files, setFiles] = useState<SliderFiles>(NO_FILES);
  const [listing, setListing] = useState<SliderListing>(EMPTY_LISTING);
  const [values, setValues] = useState<ValueMap>({});
  const [history, setHistory] = useState<ValueMap[]>([]);

  const loadBody = (path: string, nextFiles: SliderFiles) => guard(async () => {
    if (!nif) return;
    const loaded = await listSliders(nif, path, nextFiles);
    const defaults = defaultValues(loaded.sliders);
    const kept: ValueMap = {};
    for (const slider of loaded.sliders) kept[slider.name] = values[slider.name] ?? defaults[slider.name];
    const geo = path === bodyPath ? bodyGeo : await loadGeometry(nif, path);
    const resolved = { ...nextFiles, set: nextFiles.set === '' ? loaded.set : nextFiles.set };
    setBodyGeo(geo);
    setBodyPath(path);
    setFiles(resolved);
    setListing(loaded);
    setValues(kept);
    setHistory([]);
    setBodyBlock(loaded.shapes.some(s => s.block === bodyBlock) ? bodyBlock : (loaded.shapes[0]?.block ?? -1));
    const usable = loaded.sliders.filter(s => s.usable).length;
    const hidden = loaded.sliders.filter(s => s.hidden).length;
    setNotice(`${loaded.shapes.length} shapes, ${usable} usable sliders${hidden > 0 ? `, ${hidden} hidden` : ''}`);
    clearFit();
    showBodyPreview(path, resolved, loaded.sliders, kept, shownSize);
  });

  const chooseBody = () => guard(async () => {
    const picked = await pick('Select the body NIF', NIF_OPEN);
    if (picked) await loadBody(picked, files);
  });

  const chooseFile = (key: 'osp' | 'osd' | 'tri', title: string, filter: string) => guard(async () => {
    const picked = await pick(title, filter);
    if (!picked || bodyPath === '') return;
    await loadBody(bodyPath, { ...files, [key]: picked, set: key === 'osp' ? '' : files.set });
  });

  const chooseSet = (set: string) => guard(async () => {
    if (bodyPath !== '') await loadBody(bodyPath, { ...files, set });
  });

  const saveBody = () => guard(async () => {
    if (!nif) return;
    const out = await nif.BrowseForSave('Save the slid body as', NIF_SAVE);
    if (!out) return;
    const report = await runSliders(nif, bodyPath, out, files, weightsFor(listing.sliders, values, shownSize), false);
    setNotice(describeStudioReport(report));
  });

  return {
    bodyPath, bodyBlock, setBodyBlock, files, listing, values, setValues, history, setHistory,
    loadBody, chooseBody, chooseFile, chooseSet, saveBody,
  };
}

export type SliderBody = ReturnType<typeof useSliderBody>;
