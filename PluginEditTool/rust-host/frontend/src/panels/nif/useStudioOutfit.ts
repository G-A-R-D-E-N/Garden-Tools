import { useState } from 'react';
import {
  NO_FILES, describeStudioReport, listSliders, runConform, type ConformMode, type PresetSize, type SliderListing,
} from './sliderStudioClient';
import { weightsFor } from './sliderStudioModel';
import type { SliderBody } from './useSliderBody';
import type { StudioNif, StudioStatus } from './useStudioBase';
import type { StudioPreview } from './useStudioPreview';

const NIF_OPEN = 'NIF mesh (*.nif)|*.nif|All files|*.*';
const NIF_SAVE = 'NIF mesh (*.nif)|*.nif';
const EMPTY_LISTING: SliderListing = { shapes: [], sets: [], set: '', sliders: [] };

export function useStudioOutfit(nif: StudioNif, status: StudioStatus, preview: StudioPreview, body: SliderBody, shownSize: PresetSize) {
  const { busy, guard, pick, setNotice } = status;
  const { setOutfitGeo, setFitPreview, setFitGeo, fitSeq, clearFit, loadGeometry } = preview;
  const { bodyPath, bodyBlock, files, listing, values } = body;
  const [outfitPath, setOutfitPath] = useState('');
  const [outfit, setOutfit] = useState<SliderListing>(EMPTY_LISTING);
  const [outfitBlocks, setOutfitBlocks] = useState<number[]>([]);
  const [mode, setMode] = useState<ConformMode>('push_out');
  const [offset, setOffset] = useState(0);
  const [maxDistance, setMaxDistance] = useState(0);

  const chooseOutfit = () => guard(async () => {
    if (!nif) return;
    const picked = await pick('Select the outfit NIF', NIF_OPEN);
    if (!picked) return;
    const loaded = await listSliders(nif, picked, NO_FILES);
    setOutfitGeo(await loadGeometry(nif, picked));
    setOutfitPath(picked);
    setOutfit(loaded);
    setOutfitBlocks(loaded.shapes.map(s => s.block));
    clearFit();
    setNotice(`${loaded.shapes.length} outfit shapes`);
  });

  const toggleBlock = (block: number) => {
    setOutfitBlocks(blocks => (blocks.includes(block) ? blocks.filter(b => b !== block) : [...blocks, block]));
    clearFit();
  };

  const conformChoice = () => ({
    bodyPath, bodyBlock, blocks: outfitBlocks, mode, offset, maxDistance, files,
    weights: weightsFor(listing.sliders, values, shownSize),
  });

  const previewFit = () => guard(async () => {
    if (!nif) return;
    const seq = fitSeq.current;
    const report = await runConform(nif, outfitPath, '', conformChoice(), true);
    if (seq !== fitSeq.current) return;
    setFitPreview(report);
    setFitGeo(report.geometry);
  });

  const saveFit = () => guard(async () => {
    if (!nif) return;
    const out = await nif.BrowseForSave('Save the conformed outfit as', NIF_SAVE);
    if (!out) return;
    const seq = fitSeq.current;
    const report = await runConform(nif, outfitPath, out, conformChoice(), false);
    if (seq === fitSeq.current) setFitPreview(report);
    setNotice(describeStudioReport(report));
  });

  const canFit = !busy && bodyPath !== '' && bodyBlock >= 0 && outfitPath !== '' && outfitBlocks.length > 0;

  return {
    outfitPath, outfit, outfitBlocks, mode, setMode, offset, setOffset, maxDistance, setMaxDistance, canFit,
    chooseOutfit, toggleBlock, previewFit, saveFit,
  };
}
