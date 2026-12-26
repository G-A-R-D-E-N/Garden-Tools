import { useEffect, useRef, useState } from 'react';
import { getPrevis } from '../../../core/backend';
import { previsWarning } from './cleanupModel';

export function usePrevisWarning(plugin: string | undefined, cellKey: string | undefined, revision: number): string | null {
  const [state, setState] = useState<{ scope: string; warning: string | null }>({ scope: '', warning: null });
  const seq = useRef(0);
  const scope = `${plugin ?? ''}\0${cellKey ?? ''}`;

  useEffect(() => {
    const mine = ++seq.current;
    if (!plugin || !cellKey) return;
    let host: ReturnType<typeof getPrevis>;
    try { host = getPrevis(); } catch { return; }
    if (!host?.Impact) return;
    host.Impact(plugin, cellKey)
      .then(result => { if (mine === seq.current) setState({ scope, warning: previsWarning(result) }); })
      .catch(() => { if (mine === seq.current) setState({ scope, warning: null }); });
  }, [plugin, cellKey, revision, scope]);

  return state.scope === scope ? state.warning : null;
}
