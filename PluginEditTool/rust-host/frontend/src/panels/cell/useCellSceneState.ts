import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react';
import { getCell, type CellPropertiesResult, type CellReferencesResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import { collisionGeoFromPlain, type PlainCollision } from '../../util/collisionPlain';
import {
  createNeighbourSource, textureStatsLog, type CellGeoMap, type CellPlacementApi, type CellTextureStats,
  type CollisionGeo, type GeoProgress,
} from './cellPanelData';
import { useCellSky } from './cellPanelHooks';

function useCollisionLoader(appendLog: (line: string) => void) {
  const collisionCacheRef = useRef(new Map<string, Promise<CollisionGeo | null>>());
  return useCallback((modelPath: string): Promise<CollisionGeo | null> => {
    const cached = collisionCacheRef.current.get(modelPath);
    if (cached) return cached;
    const c = getCell();
    if (!c?.GetCollisionGeometry) return Promise.resolve(null);
    const pending = c.GetCollisionGeometry(modelPath).then(text => {
      const parsed = JSON.parse(text) as PlainCollision & { error?: string };
      if (parsed.error) appendLog(`x collision ${modelPath}: ${parsed.error}`);
      return parsed.error ? null : collisionGeoFromPlain(parsed);
    }).catch(e => {
      collisionCacheRef.current.delete(modelPath);
      appendLog(`x collision ${modelPath}: ${errorText(e)}`);
      return null;
    });
    collisionCacheRef.current.set(modelPath, pending);
    return pending;
  }, [appendLog]);
}

function useTextureStats(appendLog: (line: string) => void) {
  const [texStats, setTexStats] = useState<CellTextureStats | null>(null);
  const texStatsLoggedRef = useRef('');
  const onTextureStats = useCallback((s: CellTextureStats) => {
    setTexStats(s);
    const log = textureStatsLog(s);
    if (!log || texStatsLoggedRef.current === log.key) return;
    texStatsLoggedRef.current = log.key;
    for (const line of log.lines) appendLog(line);
  }, [appendLog]);
  const resetTextureStats = () => {
    setTexStats(null);
    texStatsLoggedRef.current = '';
  };
  return { texStats, onTextureStats, resetTextureStats };
}

export function useCellSceneState(appendLog: (line: string) => void) {
  const [result, setResult] = useState<CellReferencesResult | null>(null);
  const activeResultRef = useRef(result);
  const activeCellKeyRef = useRef<string | undefined>(undefined);
  useLayoutEffect(() => {
    activeResultRef.current = result;
    activeCellKeyRef.current = result?.cellFormKey;
  }, [result]);
  const [cellProps, setCellProps] = useState<CellPropertiesResult | null>(null);
  const [loadedWorldspace, setLoadedWorldspace] = useState<string | null>(null);
  const [geometry, setGeometry] = useState<CellGeoMap>({});
  const geometryCacheRef = useRef<Map<string, CellGeoMap[string]>>(new Map());
  const loadSeqRef = useRef(0);
  const pollTimerRef = useRef<ReturnType<typeof setInterval> | null>(null);
  const [displayedVersion, setDisplayedVersion] = useState(0);
  useEffect(() => () => {
    loadSeqRef.current++;
    if (pollTimerRef.current !== null) {
      clearInterval(pollTimerRef.current);
      pollTimerRef.current = null;
    }
  }, []);
  const [geoProgress, setGeoProgress] = useState<GeoProgress | null>(null);
  const { texStats, onTextureStats, resetTextureStats } = useTextureStats(appendLog);
  const placementApiRef = useRef<CellPlacementApi | null>(null);
  const cell = getCell();
  const neighbourSource = useMemo(() => createNeighbourSource(getCell), []);
  const skyData = useCellSky(cell, result?.cellFormKey);
  const loadCollision = useCollisionLoader(appendLog);

  const loadCellProperties = async (cellFormKey: string, live: () => boolean) => {
    if (!cell) return;
    try {
      const parsed = JSON.parse(await cell.GetCellProperties(cellFormKey)) as CellPropertiesResult;
      if (live()) setCellProps(parsed);
    } catch (e) {
      if (live()) {
        setCellProps(null);
        appendLog('✗ cell properties: ' + errorText(e));
      }
    }
  };

  const clearScene = () => {
    setResult(null);
    setCellProps(null);
    setLoadedWorldspace(null);
    setGeometry({});
    setGeoProgress(null);
    resetTextureStats();
  };

  const isDisplayedCellCurrent = () => activeCellKeyRef.current === result?.cellFormKey && loadSeqRef.current === displayedVersion;

  return {
    cell, result, setResult, activeResultRef, activeCellKeyRef, cellProps, loadedWorldspace, setLoadedWorldspace,
    geometry, setGeometry, geometryCacheRef, loadSeqRef, pollTimerRef, displayedVersion, setDisplayedVersion,
    geoProgress, setGeoProgress, texStats, onTextureStats, placementApiRef, neighbourSource, skyData, loadCollision,
    loadCellProperties, clearScene, isDisplayedCellCurrent,
  };
}

export type CellSceneState = ReturnType<typeof useCellSceneState>;
