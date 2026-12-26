import { useCallback, useMemo, useState } from 'react';
import type { CellPlacedReference } from '../../../core/backend';

export interface CellLayerEntry {
  formKey: string;
  editorId: string;
  count: number;
}

export interface CellLayerState {
  layers: CellLayerEntry[];
  hidden: ReadonlySet<string>;
  frozen: ReadonlySet<string>;
  toggleHidden: (formKey: string) => void;
  toggleFrozen: (formKey: string) => void;
  remember: (formKey: string, editorId: string) => void;
  withLayersHidden: (base: ReadonlySet<string>) => ReadonlySet<string>;
  isFrozen: (ref: CellPlacedReference) => boolean;
}

const toggled = (set: ReadonlySet<string>, key: string): Set<string> => {
  const next = new Set(set);
  if (!next.delete(key)) next.add(key);
  return next;
};

export function useCellLayers(references: readonly CellPlacedReference[]): CellLayerState {
  const [hidden, setHidden] = useState<ReadonlySet<string>>(() => new Set());
  const [frozen, setFrozen] = useState<ReadonlySet<string>>(() => new Set());
  const [known, setKnown] = useState<ReadonlyMap<string, string>>(() => new Map());

  const layers = useMemo(() => {
    const entries = new Map<string, CellLayerEntry>();
    for (const [formKey, editorId] of known) entries.set(formKey, { formKey, editorId, count: 0 });
    for (const ref of references) {
      if (!ref.layer) continue;
      const entry = entries.get(ref.layer) ?? { formKey: ref.layer, editorId: ref.layerEditorId ?? '', count: 0 };
      if (!entry.editorId && ref.layerEditorId) entry.editorId = ref.layerEditorId;
      entry.count += 1;
      entries.set(ref.layer, entry);
    }
    return [...entries.values()].sort((a, b) => (a.editorId || a.formKey).localeCompare(b.editorId || b.formKey));
  }, [references, known]);

  const remember = useCallback((formKey: string, editorId: string) => {
    setKnown(prev => new Map(prev).set(formKey, editorId));
  }, []);
  const toggleHidden = useCallback((formKey: string) => setHidden(prev => toggled(prev, formKey)), []);
  const toggleFrozen = useCallback((formKey: string) => setFrozen(prev => toggled(prev, formKey)), []);

  const withLayersHidden = useCallback((base: ReadonlySet<string>): ReadonlySet<string> => {
    if (hidden.size === 0) return base;
    const next = new Set(base);
    for (const ref of references) if (ref.layer && hidden.has(ref.layer)) next.add(ref.formKey);
    return next;
  }, [hidden, references]);

  const isFrozen = useCallback(
    (ref: CellPlacedReference) => !!ref.layer && frozen.has(ref.layer),
    [frozen],
  );

  return useMemo(
    () => ({ layers, hidden, frozen, toggleHidden, toggleFrozen, remember, withLayersHidden, isFrozen }),
    [layers, hidden, frozen, toggleHidden, toggleFrozen, remember, withLayersHidden, isFrozen],
  );
}
