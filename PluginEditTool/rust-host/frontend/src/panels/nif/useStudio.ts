import { getNif } from '../../core/backend';
import { usePresetActions } from './usePresetActions';
import { useSliderBody } from './useSliderBody';
import { useSliderEdits } from './useSliderEdits';
import { useSliderFilters } from './useSliderFilters';
import { useStudioPrefs, useStudioStatus } from './useStudioBase';
import { useStudioBatch } from './useStudioBatch';
import { useStudioLibrary } from './useStudioLibrary';
import { useStudioOutfit } from './useStudioOutfit';
import { useStudioPreview } from './useStudioPreview';

export function useStudio() {
  const nif = getNif();
  const status = useStudioStatus(nif);
  const prefs = useStudioPrefs();
  const preview = useStudioPreview(nif, status.setError);
  const body = useSliderBody(nif, status, prefs, preview);
  const edits = useSliderEdits(prefs, preview, body, status.setNotice);
  const library = useStudioLibrary(nif, status, prefs, body.files);
  const presets = usePresetActions(nif, status, prefs, body, edits, library);
  const filters = useSliderFilters(body.listing, body.values, library.categories);
  const outfit = useStudioOutfit(nif, status, preview, body, prefs.shownSize);
  const batch = useStudioBatch(nif, status, prefs, library);
  return { nif, status, prefs, preview, body, edits, library, presets, filters, outfit, batch };
}

export type Studio = ReturnType<typeof useStudio>;
