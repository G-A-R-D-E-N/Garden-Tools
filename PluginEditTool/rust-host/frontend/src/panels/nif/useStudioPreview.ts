import { useEffect, useMemo, useRef, useState } from 'react';
import type { NifHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { NifGeo } from './nifGeo';
import {
  parseGeoReply, previewGeo, runSliders, type PresetSize, type SliderFiles, type StudioReport, type StudioSlider,
} from './sliderStudioClient';
import { weightsFor, type ValueMap } from './sliderStudioModel';
import type { StudioNif } from './useStudioBase';

const PREVIEW_DELAY_MS = 250;

export function useStudioPreview(nif: StudioNif, setError: (message: string) => void) {
  const [bodyPreview, setBodyPreview] = useState<StudioReport | null>(null);
  const [fitPreview, setFitPreview] = useState<StudioReport | null>(null);
  const [bodyGeo, setBodyGeo] = useState<NifGeo | null>(null);
  const [slidGeo, setSlidGeo] = useState<NifGeo | null>(null);
  const [outfitGeo, setOutfitGeo] = useState<NifGeo | null>(null);
  const [fitGeo, setFitGeo] = useState<NifGeo | null>(null);
  const [hiddenShapes, setHiddenShapes] = useState<ReadonlySet<string>>(new Set());
  const [viewError, setViewError] = useState('');
  const previewSeq = useRef(0);
  const fitSeq = useRef(0);
  const previewTimer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);

  useEffect(() => () => clearTimeout(previewTimer.current), []);

  const shownBody = slidGeo ?? bodyGeo;
  const shownOutfit = fitGeo ?? outfitGeo;
  const drawn = useMemo(() => previewGeo(shownBody, shownOutfit, hiddenShapes), [shownBody, shownOutfit, hiddenShapes]);

  const clearFit = () => {
    fitSeq.current += 1;
    setFitPreview(null);
    setFitGeo(null);
  };

  const loadGeometry = async (host: NifHost, path: string): Promise<NifGeo | null> => {
    try {
      const geo = parseGeoReply(await host.Geo(path));
      setViewError('');
      return geo;
    } catch (failure) {
      setViewError(errorText(failure));
      return null;
    }
  };

  const showBodyPreview = (path: string, nextFiles: SliderFiles, sliders: StudioSlider[], nextValues: ValueMap,
                           size: PresetSize) => {
    clearTimeout(previewTimer.current);
    const seq = ++previewSeq.current;
    const weights = weightsFor(sliders, nextValues, size);
    if (!nif || path === '' || weights.length === 0) {
      setBodyPreview(null);
      setSlidGeo(null);
      return;
    }
    previewTimer.current = setTimeout(() => {
      runSliders(nif, path, '', nextFiles, weights, true).then(
        report => { if (seq === previewSeq.current) { setBodyPreview(report); setSlidGeo(report.geometry); setError(''); } },
        failure => { if (seq === previewSeq.current) { setBodyPreview(null); setSlidGeo(null); setError(errorText(failure)); } },
      );
    }, PREVIEW_DELAY_MS);
  };

  return {
    bodyPreview, bodyGeo, setBodyGeo, setOutfitGeo, fitPreview, setFitPreview, setFitGeo, fitSeq, viewError,
    hiddenShapes, setHiddenShapes, shownBody, shownOutfit, drawn, clearFit, loadGeometry, showBodyPreview,
  };
}

export type StudioPreview = ReturnType<typeof useStudioPreview>;
