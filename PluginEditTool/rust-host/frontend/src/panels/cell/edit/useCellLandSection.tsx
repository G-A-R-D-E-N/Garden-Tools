import { useRef, useState } from 'react';
import CellLandPanel from './CellLandPanel';
import { parseCellLand } from './cellValidate';
import { errorText } from '../../../core/errors';
import { markWorldTerrainChanged } from '../viewport/cellTerrain';
import { callCellMethod } from '../patch/cellPatchTarget';
import type { CellHost, CellLandResult } from '../../../core/backend';

type Section = {
  cell?: CellHost | null;
  appendLog: (line: string) => void;
  ensurePatch: () => Promise<string | null>;
  exclusive: (run: () => Promise<boolean>) => Promise<boolean>;
  mutate: (label: string, patch: string, from: string | null,
    act: (c: CellHost, sessionId: number | null) => Promise<string | null>, reloadRefs?: boolean) => Promise<string | null>;
};

export default function useCellLandSection({ cell, appendLog, ensurePatch, exclusive, mutate }: Section) {
  const [land, setLand] = useState<CellLandResult | null>(null);
  const [loaded, setLoaded] = useState(false);
  const [loadError, setLoadError] = useState<string | null>(null);
  const keyRef = useRef<string | null>(null);

  const load = async (cellKey: string, live: () => boolean, keepLandOnError: boolean) => {
    if (!cell) return;
    try {
      const parsed = parseCellLand(await cell.GetCellLand(cellKey));
      if (live()) {
        setLand(parsed);
        setLoadError(null);
      }
    } catch (e) {
      if (!live()) return;
      const missing = /CellLandMissing/.test(errorText(e));
      if (missing) {
        setLand(null);
        setLoadError(null);
        return;
      }
      const message = errorText(e);
      if (!keepLandOnError) setLand(null);
      setLoadError(message);
      appendLog('✗ terrain: ' + message);
    }
  };

  const reset = () => {
    keyRef.current = null;
    setLand(null);
    setLoaded(false);
    setLoadError(null);
  };

  const loadFor = async (cellKey: string, live: () => boolean) => {
    keyRef.current = cellKey;
    if (live()) setLoadError(null);
    await load(cellKey, live, false);
    if (live()) setLoaded(true);
  };

  const reload = async (live: () => boolean, keepLandOnError = true) => {
    if (keyRef.current) await load(keyRef.current, live, keepLandOnError);
  };

  const save = async (heights: number[]): Promise<string | null> => {
    const cellKey = land?.cellFormKey;
    if (!cellKey) return 'Load a cell with terrain first.';
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) {
        appendLog('x terrain not saved -- no patch plugin chosen.');
        failure = 'No patch plugin chosen.';
        return false;
      }
      failure = await mutate('set terrain', patch, null, async (c, sessionId) => {
        await callCellMethod(c, 'SetCellLand', [cellKey, patch, heights], sessionId);
        markWorldTerrainChanged();
        return null;
      }, false);
      return failure === null;
    });
    return failure;
  };

  const element = land ? <CellLandPanel land={land} onSave={save} /> : null;
  return { loadFor, reload, reset, loaded, hasLand: land !== null, data: land, loadError, element };
}
