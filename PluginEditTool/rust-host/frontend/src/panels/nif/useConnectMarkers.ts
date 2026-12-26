import { useEffect, useMemo, useState } from 'react';
import type { NifConnectBlock, NifHost } from '../../core/backend';
import type { NifMode } from './NifPanelOutput';
import type { NifConnectMarker, NifGeo } from './nifGeo';
import type { ConnectFocus } from './NifConnectPoints';

export function useConnectMarkers(nif: NifHost | undefined, treePath: string, geo: NifGeo | null, mode: NifMode) {
  const [connectState, setConnectState] = useState<{ path: string; blocks: NifConnectBlock[] } | null>(null);
  const [connectFocus, setConnectFocus] = useState<(ConnectFocus & { path: string }) | null>(null);
  const [connectRev, setConnectRev] = useState(0);
  useEffect(() => {
    if (!nif || !treePath || mode !== 'edit') return;
    let live = true;
    void (async () => {
      try {
        const parsed = JSON.parse(await nif.ConnectPoints(treePath)) as NifConnectBlock[] | { error: string };
        if (live) setConnectState({ path: treePath, blocks: Array.isArray(parsed) ? parsed : [] });
      } catch {
        if (live) setConnectState({ path: treePath, blocks: [] });
      }
    })();
    return () => { live = false; };
  }, [nif, treePath, geo, connectRev, mode]);
  const activeFocus = connectFocus?.path === treePath ? connectFocus : null;
  const connectMarkers = useMemo<NifConnectMarker[]>(() => {
    if (mode !== 'edit' || !connectState || connectState.path !== treePath) return [];
    return connectState.blocks.flatMap(b => {
      if (b.type !== 'BSConnectPoint::Parents') return [];
      return b.points.flatMap((p, index) => {
        if (!p.world) return [];
        const active = activeFocus !== null && activeFocus.block === b.block && activeFocus.index === index;
        return [{ world: p.world, active }];
      });
    });
  }, [mode, connectState, treePath, activeFocus]);

  const reloadConnect = () => setConnectRev(r => r + 1);
  const focusPoint = (focus: ConnectFocus | null) => setConnectFocus(focus && { ...focus, path: treePath });

  return { connectMarkers, reloadConnect, focusPoint };
}
