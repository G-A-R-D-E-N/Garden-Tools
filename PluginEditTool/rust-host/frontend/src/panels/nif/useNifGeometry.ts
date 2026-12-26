import { useCallback, useEffect, useRef, useState } from 'react';
import { getNif } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { CollisionGeo } from '../../util/collisionGeometry';
import { collisionGeoFromPlain, type PlainCollision } from '../../util/collisionPlain';
import type { NifGeo } from './nifGeo';
import { baseName } from './nifPanelText';

function useUvPick() {
  const [uvSel, setUvSel] = useState<{ block?: number; verts: number[] } | null>(null);
  const uvApi = useRef<{ applyPick: (block: number, verts: readonly number[]) => boolean } | null>(null);
  const onUvSelection = useCallback((block: number | undefined, verts: readonly number[]) => {
    setUvSel(prev => {
      if (prev && prev.block === block && prev.verts.length === verts.length && verts.every((v, i) => prev.verts[i] === v)) return prev;
      return { block, verts: [...verts] };
    });
  }, []);
  const onUvApi = useCallback((api: { applyPick: (block: number, verts: readonly number[]) => boolean } | null) => {
    uvApi.current = api;
  }, []);
  const onPickVertex = useCallback((block: number, vertex: number) => {
    const accepted = uvApi.current?.applyPick(block, [vertex]) ?? false;
    setUvSel(accepted ? { block, verts: [vertex] } : null);
  }, []);
  return { uvSel, setUvSel, onUvSelection, onUvApi, onPickVertex };
}

export function useNifGeometry({ nifPath, texRoot, setBusy, appendLog }: {
  nifPath: string;
  texRoot: string;
  setBusy: (busy: boolean) => void;
  appendLog: (line: string) => void;
}) {
  const nif = getNif();
  const [geo, setGeo] = useState<NifGeo | null>(null);
  const [geoInfo, setGeoInfo] = useState('');
  const [geoPath, setGeoPath] = useState('');
  const [geoRev, setGeoRev] = useState(0);
  const { uvSel, setUvSel, onUvSelection, onUvApi, onPickVertex } = useUvPick();
  const geoSeq = useRef(0);
  const logRef = useRef(appendLog);
  useEffect(() => { logRef.current = appendLog; }, [appendLog]);

  const loadGeo = async (path?: string) => {
    const p = (path ?? nifPath).trim();
    if (!nif || !p) return;
    const seq = ++geoSeq.current;
    setBusy(true); setGeoInfo('Loading…');
    try {
      const raw = await nif.Geo(p);
      if (seq !== geoSeq.current) return;
      const parsed = JSON.parse(raw) as NifGeo & { error?: string };
      if (parsed.error) throw new Error(parsed.error);
      if (!parsed.shapes) throw new Error('no shapes');
      setGeo(parsed);
      setGeoPath(p);
      setGeoRev(r => r + 1);
      setUvSel(null);
      const nv = parsed.shapes.reduce((s, sh) => s + sh.verts.length / 3, 0);
      const nt = parsed.shapes.reduce((s, sh) => s + sh.tris.length / 3, 0);
      setGeoInfo(`${parsed.shapes.length} shape(s) · ${nv.toLocaleString()} verts · ${nt.toLocaleString()} tris`);
      appendLog(`• viewed ${baseName(p)}`);
    } catch (e) {
      if (seq !== geoSeq.current) return;
      setGeo(null);
      setGeoInfo('Could not load geometry: ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (seq === geoSeq.current) setBusy(false); }
  };

  const loadTexture = useCallback(async (rel: string, reconstructZ = false): Promise<string> => {
    const n = getNif();
    if (!n || !geoPath) return '';
    try {
      return await n.GetTexture(geoPath, rel, texRoot, reconstructZ);
    } catch (e) {
      logRef.current(`✗ texture ${rel}: ${errorText(e)}`);
      return '';
    }
  }, [geoPath, texRoot]);

  const loadCollision = useCallback(async (): Promise<CollisionGeo> => {
    const n = getNif();
    if (!n || !geoPath) throw new Error('no NIF loaded');
    const parsed = JSON.parse(await n.CollisionGeo(geoPath)) as PlainCollision & { error?: string };
    if (parsed.error) throw new Error(parsed.error);
    return collisionGeoFromPlain(parsed);
  }, [geoPath]);

  return { geo, geoInfo, setGeoInfo, geoPath, geoRev, uvSel, onUvSelection, onUvApi, onPickVertex, loadGeo, loadTexture, loadCollision };
}
