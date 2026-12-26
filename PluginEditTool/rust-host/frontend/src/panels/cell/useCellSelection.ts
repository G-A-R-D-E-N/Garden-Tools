import { useEffect, useMemo, useRef, useState } from 'react';
import type { CellPlacedReference, CellReferencesResult } from '../../core/backend';
import { cellLayerOf, MARKER_LAYER, modelPartsOf, type CellGeoMap } from './cellPanelData';
import { useCellLayers, useCellVisibility, useReferenceInspector } from './cellPanelHooks';
import { referenceHasScripts } from './cellPanelActions';
import type { CellLayerState } from './edit/useCellLayers';

const NO_REFERENCES: CellPlacedReference[] = [];

function countTypeGroups(references: CellPlacedReference[], geometry: CellGeoMap): [string, number][] {
  const m = new Map<string, number>();
  for (const r of references) {
    const geo = r.modelPath ? geometry[r.modelPath] : modelPartsOf(r).map(p => geometry[p.modelPath]).find(g => g && 'shapes' in g);
    const kind = cellLayerOf(r, geo);
    m.set(kind, (m.get(kind) ?? 0) + 1);
  }
  return [...m.entries()].sort((a, b) => b[1] - a[1]);
}

function livingSelection(selected: CellPlacedReference | null, multiKeys: string[], references: CellPlacedReference[], layers: CellLayerState): string[] {
  const primary = selected?.formKey ?? null;
  if (!primary) return [];
  const live = new Set(references.filter(r => !layers.isFrozen(r)).map(r => r.formKey));
  const keys = multiKeys.includes(primary) ? multiKeys.filter(k => live.has(k)) : [primary];
  return keys.length > 0 ? keys : [primary];
}

export function useCellSelection(result: CellReferencesResult | null, geometry: CellGeoMap, viewportWidth: number) {
  const [picked, setSelected] = useState<CellPlacedReference | null>(null);
  const [refRevision, setRefRevision] = useState(0);
  const inspector = useReferenceInspector(viewportWidth);
  const layers = useCellLayers(result?.references ?? NO_REFERENCES);
  const selected = picked && !layers.isFrozen(picked) ? picked : null;
  const [multiKeys, setMultiKeys] = useState<string[]>([]);
  const pendingCopiesRef = useRef<string[] | null>(null);
  const pickReference = (ref: CellPlacedReference | null) => {
    if (ref && layers.isFrozen(ref)) return;
    setSelected(ref);
    setMultiKeys(ref ? [ref.formKey] : []);
    if (ref) inspector.show('reference');
  };
  const openReferenceDetails = (ref: CellPlacedReference) => {
    setSelected(ref);
    void referenceHasScripts(ref.formKey).then(has => inspector.show(has ? 'scripts' : 'reference'));
  };
  const visibility = useCellVisibility();
  const { hiddenRefs, toggleType } = visibility;
  const viewHiddenRefs = useMemo(() => layers.withLayersHidden(hiddenRefs), [layers, hiddenRefs]);

  const references = result?.references ?? NO_REFERENCES;
  const selectionKeys = useMemo(() => livingSelection(selected, multiKeys, references, layers), [selected, multiKeys, references, layers]);
  const selectionSet = useMemo(() => new Set(selectionKeys), [selectionKeys]);
  const selectPendingCopies = (current: CellReferencesResult | null) => {
    const copies = pendingCopiesRef.current;
    const last = copies && current?.references?.find(r => r.formKey === copies[copies.length - 1]);
    if (!copies || !last) return;
    pendingCopiesRef.current = null;
    setMultiKeys(copies);
    setSelected(last);
  };
  useEffect(() => { selectPendingCopies(result); });
  const selectMany = (keys: string[], primaryKey: string | null) => {
    const primary = primaryKey ? references.find(r => r.formKey === primaryKey) ?? null : null;
    setMultiKeys(keys);
    setSelected(primary);
    if (primary) inspector.show('reference');
  };
  const typeGroups = useMemo(() => countTypeGroups(references, geometry), [references, geometry]);
  const hideSelected = (target?: CellPlacedReference | null) => visibility.hideRefs(target ? [target.formKey] : selectionKeys);
  const toggleMarkers = () => toggleType(MARKER_LAYER);

  return {
    selected, setSelected, refRevision, setRefRevision, inspector, layers, setMultiKeys, pendingCopiesRef, pickReference,
    openReferenceDetails, visibility, viewHiddenRefs, references, selectionKeys, selectionSet, selectPendingCopies,
    selectMany, typeGroups, hideSelected, toggleMarkers,
  };
}

export type CellSelection = ReturnType<typeof useCellSelection>;
