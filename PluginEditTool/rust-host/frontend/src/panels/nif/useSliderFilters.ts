import { useMemo, useState } from 'react';
import type { SliderCategory, SliderListing } from './sliderStudioClient';
import { changedFromDefault, groupSliders, type ValueMap } from './sliderStudioModel';

export function useSliderFilters(listing: SliderListing, values: ValueMap, categories: SliderCategory[]) {
  const [query, setQuery] = useState('');
  const [showHidden, setShowHidden] = useState(false);
  const [changedOnly, setChangedOnly] = useState(false);

  const groups = useMemo(
    () => groupSliders(listing.sliders, categories, { query, showHidden, changedOnly, values }),
    [listing.sliders, categories, query, showHidden, changedOnly, values],
  );
  const hiddenCount = listing.sliders.filter(s => s.hidden).length;
  const changedCount = listing.sliders.filter(s => changedFromDefault(s, values)).length;

  return { query, setQuery, showHidden, setShowHidden, changedOnly, setChangedOnly, groups, hiddenCount, changedCount };
}
