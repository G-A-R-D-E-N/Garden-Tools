import type { CellHost, CellPlacedReference } from '../../../core/backend';
import { formatCellTimings, type CellBatchTimings } from '../status/cellLog';
import type { GeoProgress } from '../status/geoProgress';
import { modelPartsOf, referenceModelPaths, type CellGeoMap } from './cellGeometry';

export const GEOMETRY_PUBLISH_INTERVAL_MS = 1000;
const FIRST_CHUNK_SIZE = 24;
const NEXT_CHUNK_SIZE = 48;
const GEOMETRY_CACHE_MAX = 600;

export type GeometryStreamSink = {
  live: () => boolean;
  setGeometry: (geometry: CellGeoMap) => void;
  setGeoProgress: (progress: GeoProgress | null) => void;
  setStatus: (status: string) => void;
  appendLog: (line: string) => void;
  pollTimerRef: { current: ReturnType<typeof setInterval> | null };
};

function chunkByUsage(missing: string[], refs: CellPlacedReference[]): string[][] {
  const usageCount = new Map<string, number>();
  for (const r of refs) {
    if (r.modelPath) usageCount.set(r.modelPath, (usageCount.get(r.modelPath) ?? 0) + 1);
    for (const p of modelPartsOf(r)) {
      if (p.modelPath) usageCount.set(p.modelPath, (usageCount.get(p.modelPath) ?? 0) + 1);
    }
  }
  const sorted = [...missing].sort((a, b) => (usageCount.get(b) ?? 0) - (usageCount.get(a) ?? 0));
  const chunks: string[][] = [];
  for (let idx = 0; idx < sorted.length; ) {
    const step = idx === 0 ? FIRST_CHUNK_SIZE : NEXT_CHUNK_SIZE;
    chunks.push(sorted.slice(idx, idx + step));
    idx += step;
  }
  return chunks;
}

export async function streamCellGeometry(
  cell: CellHost,
  refs: CellPlacedReference[],
  cache: Map<string, CellGeoMap[string]>,
  sink: GeometryStreamSink,
): Promise<void> {
  const { live, setGeometry, setGeoProgress, setStatus, appendLog, pollTimerRef } = sink;
  const uniqueModels = referenceModelPaths(refs);
  if (uniqueModels.length === 0) { setStatus('Loaded -- no placeable meshes in this cell.'); return; }

  const assembled: CellGeoMap = {};
  const missing: string[] = [];
  for (const path of uniqueModels) {
    const hit = cache.get(path);
    if (hit) assembled[path] = hit; else missing.push(path);
  }
  if (Object.keys(assembled).length > 0) setGeometry({ ...assembled });
  if (missing.length === 0) {
    const failed = Object.values(assembled).filter(g => 'error' in g).length;
    const ok = uniqueModels.length - failed;
    appendLog(`• geometry: ${ok}/${uniqueModels.length} mesh(es) served from cache`);
    setStatus(failed > 0
      ? `Loaded ${refs.length} reference(s) from cache. ${ok}/${uniqueModels.length} unique meshes resolved -- ${failed} unavailable.`
      : `Loaded ${refs.length} reference(s), all ${ok} unique mesh(es) served from cache.`);
    return;
  }

  const chunks = chunkByUsage(missing, refs);
  let resolvedSoFar = uniqueModels.length - missing.length;
  setStatus(`Streaming ${missing.length} mesh(es)${resolvedSoFar > 0 ? ` (${resolvedSoFar} cached)` : ''}…`);
  setGeoProgress({ done: resolvedSoFar, total: uniqueModels.length });

  let polling = true;
  let pollInFlight = false;
  let chunkBaseDone = resolvedSoFar;
  if (pollTimerRef.current !== null) {
    clearInterval(pollTimerRef.current);
    pollTimerRef.current = null;
  }
  const pollTimer = setInterval(async () => {
    if (!polling || !live()) {
      clearInterval(pollTimer);
      if (pollTimerRef.current === pollTimer) pollTimerRef.current = null;
      return;
    }
    if (pollInFlight) return;
    pollInFlight = true;
    try {
      const raw = await cell.GetGeometryBatchProgress();
      if (polling && live()) {
        const p = JSON.parse(raw) as GeoProgress;
        setGeoProgress({
          ...p,
          done: Math.min(uniqueModels.length, chunkBaseDone + (p.done ?? 0)),
          total: uniqueModels.length,
        });
      }
    } catch {
      void 0;
    } finally {
      pollInFlight = false;
    }
  }, 200);
  pollTimerRef.current = pollTimer;

  let lastTimings: CellBatchTimings | undefined;
  let lastPublish = -Infinity;
  let unpublished = false;
  const publish = () => {
    unpublished = false;
    setGeometry({ ...assembled });
  };
  try {
    for (const [chunkIndex, chunk] of chunks.entries()) {
      if (!live()) return;
      chunkBaseDone = resolvedSoFar;
      const geoRaw = await cell.GetGeometryBatch(JSON.stringify(chunk));
      if (!live()) return;
      const geoParsed = JSON.parse(geoRaw) as { count?: number; geometry?: CellGeoMap; error?: string; timings?: CellBatchTimings };
      if (geoParsed.error) {
        publish();
        appendLog('✗ geometry batch: ' + geoParsed.error);
        setStatus('Loaded references, but geometry batch failed: ' + geoParsed.error);
        return;
      }
      if (geoParsed.timings) lastTimings = geoParsed.timings;
      for (const [k, v] of Object.entries(geoParsed.geometry ?? {})) {
        assembled[k] = v;
        unpublished = true;
        if ('error' in v) continue;
        if (cache.size >= GEOMETRY_CACHE_MAX) {
          const oldest = cache.keys().next().value;
          if (oldest !== undefined) cache.delete(oldest);
        }
        cache.set(k, v);
      }
      resolvedSoFar += chunk.length;
      const now = performance.now();
      if (chunkIndex === chunks.length - 1 || now - lastPublish >= GEOMETRY_PUBLISH_INTERVAL_MS) {
        lastPublish = now;
        publish();
      }
      setGeoProgress({ done: resolvedSoFar, total: uniqueModels.length });
    }
  } finally {
    clearInterval(pollTimer);
    if (pollTimerRef.current === pollTimer) pollTimerRef.current = null;
    polling = false;
    if (live()) {
      if (unpublished) publish();
      setGeoProgress(null);
    }
  }
  if (!live()) return;
  const failed = Object.values(assembled).filter(g => 'error' in g).length;
  const ok = uniqueModels.length - failed;
  appendLog(`• geometry: ${ok}/${uniqueModels.length} mesh(es) resolved, ${failed} failed`);
  if (lastTimings) appendLog(formatCellTimings(lastTimings));
  setStatus(failed > 0
    ? `Loaded ${refs.length} reference(s). ${ok}/${uniqueModels.length} unique meshes resolved -- ${failed} unavailable (see markers).`
    : `Loaded ${refs.length} reference(s), all ${ok} unique mesh(es) resolved.`);
}
