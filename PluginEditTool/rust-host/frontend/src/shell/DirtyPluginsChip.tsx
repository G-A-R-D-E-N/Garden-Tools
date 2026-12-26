import { useCallback, useEffect, useRef, useState } from 'react';
import { pendingFromStatus } from '../core/closeGuard';
import { subscribePluginChanged } from '../panels/plugin/pluginChangedBus';

const POLL_MS = 5000;

async function readDirty(): Promise<string[] | null> {
  try {
    return pendingFromStatus(await window.chrome?.webview?.hostObjects?.workspace?.ListDirtyPlugins());
  } catch {
    return null;
  }
}

export default function DirtyPluginsChip() {
  const [names, setNames] = useState<string[]>([]);
  const loadSeq = useRef(0);

  const load = useCallback(async () => {
    const seq = ++loadSeq.current;
    const next = await readDirty();
    if (next && seq === loadSeq.current) setNames(next);
  }, []);

  useEffect(() => {
    void load();
    const refresh = () => { void load(); };
    const off = subscribePluginChanged(refresh);
    const timer = setInterval(() => { if (!document.hidden) refresh(); }, POLL_MS);
    window.addEventListener('focus', refresh);
    return () => {
      loadSeq.current = -1;
      off();
      clearInterval(timer);
      window.removeEventListener('focus', refresh);
    };
  }, [load]);

  if (names.length === 0) return null;
  return (
    <span className="topbar-dirty" data-testid="topbar-dirty-indicator" title={`Not saved yet: ${names.join(', ')}`}>
      {names.length} unsaved plugin{names.length === 1 ? '' : 's'}
    </span>
  );
}
