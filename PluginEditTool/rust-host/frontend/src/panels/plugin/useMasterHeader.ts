import { useCallback, useMemo, useState } from 'react';
import type { MasterRow, MastersListResult, VwdFromMeshesResult } from '../../core/backend';

export function parseMasters(raw: string) {
  const parsed = JSON.parse(raw) as MastersListResult;
  if (parsed.error) throw new Error(parsed.error);
  if (!parsed.masters) throw new Error('no masters');
  return { ...parsed, masters: parsed.masters };
}

export function useMasterHeader() {
  const [rows, setRows] = useState<MasterRow[] | null>(null);
  const [order, setOrder] = useState<string[]>([]);
  const [light, setLight] = useState(false);
  const [origLight, setOrigLight] = useState(false);
  const [esm, setEsm] = useState(false);
  const [origEsm, setOrigEsm] = useState(false);
  const [localized, setLocalized] = useState(false);
  const [origLocalized, setOrigLocalized] = useState(false);
  const [vwdPreview, setVwdPreview] = useState<VwdFromMeshesResult | null>(null);
  const [cleanPreview, setCleanPreview] = useState('');
  const [staged, setStaged] = useState(false);

  const adopt = useCallback((parsed: ReturnType<typeof parseMasters>) => {
    setRows(parsed.masters);
    setOrder(parsed.masters.map(m => m.name));
    setLight(!!parsed.light);
    setOrigLight(!!parsed.light);
    setEsm(!!parsed.master);
    setOrigEsm(!!parsed.master);
    setLocalized(!!parsed.localized);
    setOrigLocalized(!!parsed.localized);
    setVwdPreview(null);
    setCleanPreview('');
    if (parsed.dirty) setStaged(true);
  }, []);

  const clear = () => {
    setRows(null);
    setOrder([]);
    setLight(false);
    setOrigLight(false);
    setEsm(false);
    setOrigEsm(false);
    setLocalized(false);
    setOrigLocalized(false);
    setVwdPreview(null);
    setCleanPreview('');
    setStaged(false);
  };

  const commitFlags = () => { setOrigLight(light); setOrigEsm(esm); setOrigLocalized(localized); setStaged(false); };

  const orderDirty = useMemo(() => rows != null && order.some((n, i) => n !== rows[i]?.name), [order, rows]);
  const lightDirty = light !== origLight;
  const headerDirty = lightDirty || esm !== origEsm || localized !== origLocalized;

  return {
    rows, setRows, order, setOrder, light, setLight, esm, setEsm, localized, setLocalized,
    vwdPreview, setVwdPreview, cleanPreview, setCleanPreview, staged, setStaged,
    adopt, clear, commitFlags, orderDirty, headerDirty,
  };
}

export type MasterHeader = ReturnType<typeof useMasterHeader>;
