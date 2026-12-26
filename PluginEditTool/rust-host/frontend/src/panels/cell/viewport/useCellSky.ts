import { useEffect, useRef, useState } from 'react';
import type { CellHost } from '../../../core/backend';
import { parseCellSky, type CellSkyData } from './cellSky';

export function useCellSky(cell: CellHost | null | undefined, cellKey: string | null | undefined): CellSkyData | null {
  const [state, setState] = useState<{ key: string; data: CellSkyData | null } | null>(null);
  const hostRef = useRef(cell);
  const hasHost = !!cell;
  useEffect(() => {
    hostRef.current = cell;
  });
  useEffect(() => {
    const host = hostRef.current;
    if (!host || !cellKey || typeof host.GetCellSky !== 'function') return;
    let live = true;
    const read = async (): Promise<CellSkyData | null> => {
      try {
        return parseCellSky(await host.GetCellSky(cellKey));
      } catch (error) {
        return { climateFormKey: null, timing: null, weathers: [], error: error instanceof Error ? error.message : String(error) };
      }
    };
    void read().then(data => {
      if (live) setState({ key: cellKey, data });
    });
    return () => { live = false; };
  }, [hasHost, cellKey]);
  return cellKey && state?.key === cellKey ? state.data : null;
}
