import { useEffect, useRef, useState, type RefObject } from 'react';
import type { NifHost } from '../../core/backend';

export interface VertexColorShape { block: number; name: string; vertices: number; color: { present: boolean } }
interface VertexColorInfo { shapes?: VertexColorShape[]; source?: string; error?: string }
export type Channel = 'red' | 'green' | 'blue' | 'alpha';
export type Axis = 'x' | 'y' | 'z';
export type Paint = { kind: string; channel?: Channel; axis?: Axis; value?: number; color?: number[]; endColor?: number[]; vertices?: number[] };

const message = (e: unknown) => (e instanceof Error ? e.message : String(e));

const fetchShapes = async (nif: NifHost, nifPath: string): Promise<{ shapes: VertexColorShape[]; source: string }> => {
  const parsed = JSON.parse(await nif.VertexColorGet(nifPath)) as VertexColorInfo;
  if (parsed.error) throw new Error(parsed.error);
  return { shapes: parsed.shapes ?? [], source: parsed.source ?? '' };
};

export function useVertexShapes(nif: NifHost, nifPath: string, reloadKey: number, appendLog: (line: string) => void) {
  const [shapes, setShapes] = useState<VertexColorShape[]>([]);
  const [source, setSource] = useState('');
  const [loaded, setLoaded] = useState<string | null>(null);
  const latestPath = useRef(nifPath);
  const [block, setBlock] = useState<number | null>(null);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');

  const [shown, setShown] = useState({ nif, nifPath });
  if (shown.nif !== nif || shown.nifPath !== nifPath) {
    setShown({ nif, nifPath });
    setShapes([]);
    setSource('');
    setBlock(null);
    setLoaded(null);
    setError('');
    setNotice('');
  }

  useEffect(() => {
    let live = true;
    latestPath.current = nifPath;
    fetchShapes(nif, nifPath).then(({ shapes: list, source: token }) => {
      if (!live) return;
      setShapes(list);
      setSource(token);
      setBlock(list[0]?.block ?? null);
      setLoaded(nifPath);
      setError('');
    }).catch(e => { if (live) setError(message(e)); });
    return () => { live = false; };
  }, [nif, nifPath]);

  const seenReload = useRef({ key: reloadKey, path: nifPath });
  useEffect(() => {
    const prev = seenReload.current;
    seenReload.current = { key: reloadKey, path: nifPath };
    if (prev.key === reloadKey || prev.path !== nifPath) return;
    const stillWanted = () => seenReload.current.key === reloadKey && latestPath.current === nifPath;
    fetchShapes(nif, nifPath).then(fresh => {
      if (!stillWanted()) return;
      setShapes(fresh.shapes);
      setSource(fresh.source);
    }).catch(e => { if (stillWanted()) appendLog(`! the paint panel could not re-read ${nifPath} after a save -- ${message(e)}`); });
  }, [reloadKey, nif, nifPath, appendLog]);

  return { shapes, setShapes, source, setSource, loaded, latestPath, block, setBlock, error, setError, notice, setNotice };
}

interface PaintContext {
  nif: NifHost;
  nifPath: string;
  block: number;
  source: string;
  latestPath: RefObject<string>;
  appendLog: (line: string) => void;
  onSaved: () => void | Promise<void>;
  setBusy: (busy: boolean) => void;
  setError: (error: string) => void;
  setNotice: (notice: string) => void;
  setShapes: (shapes: VertexColorShape[]) => void;
  setSource: (source: string) => void;
}

export async function sendPaint(label: string, op: Paint, {
  nif, nifPath, block, source, latestPath, appendLog, onSaved, setBusy, setError, setNotice, setShapes, setSource,
}: PaintContext) {
  const p = { channel: null, axis: null, value: null, color: null, endColor: null, vertices: null, ...op };
  setBusy(true);
  setNotice('');
  try {
    const res = await nif.VertexColorSet(nifPath, block, p.kind, p.channel, p.axis, p.value, p.color, p.endColor, p.vertices, '', source);
    const ok = /vertex color OK/.test(res);
    appendLog(ok ? `✓ ${label}` : `✗ ${label} failed -- ${res}`);
    setError(ok ? '' : res);
    if (ok) {
      try {
        const fresh = await fetchShapes(nif, nifPath);
        if (latestPath.current === nifPath) {
          setShapes(fresh.shapes);
          setSource(fresh.source);
        }
      } catch (e) {
        appendLog(`! ${label} saved, but the shape list could not be refreshed -- ${message(e)}`);
        setNotice('Saved, but the view could not be refreshed');
      }
      await onSaved();
    }
  } catch (e) {
    appendLog(`✗ ${label} failed -- ${message(e)}`);
    setError(message(e));
  } finally {
    setBusy(false);
  }
}
