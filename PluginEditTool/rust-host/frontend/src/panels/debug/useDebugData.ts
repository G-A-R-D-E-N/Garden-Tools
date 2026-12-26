import { useCallback, useEffect, useState } from 'react';
import { debugToolsProblem, loadContext, loadList, type DiagContext, type ToolGroup, type ToolList } from './debugTools';
import { errorText } from '../../core/errors';

export function useDebugData(rememberTools: (groups: ToolGroup[]) => void, poll: () => unknown) {
  const [problem, setProblem] = useState<string | null>(null);
  const [context, setContext] = useState<DiagContext | null>(null);
  const [list, setList] = useState<ToolList | null>(null);
  const [contextError, setContextError] = useState('');
  const [listError, setListError] = useState('');

  const refreshContext = useCallback(async (): Promise<{ context: DiagContext | null; warning: string }> => {
    try {
      const fresh = await loadContext();
      setContext(fresh);
      setContextError('');
      return { context: fresh, warning: '' };
    } catch (e) {
      const message = errorText(e);
      console.warn('Failed to refresh debug tools context; using last known context:', message);
      setContextError(message);
      return {
        context,
        warning: `Context refresh failed (${message}); using last known context`,
      };
    }
  }, [context]);

  const loadAll = useCallback(async () => {
    const [ctx, tools] = await Promise.allSettled([loadContext(), loadList()]);
    if (ctx.status === 'fulfilled') { setContext(ctx.value); setContextError(''); } else setContextError(errorText(ctx.reason));
    if (tools.status === 'fulfilled') {
      rememberTools(tools.value.groups);
      setList(tools.value);
      setListError('');
    } else setListError(errorText(tools.reason));
  }, [rememberTools]);

  const [probeTick, setProbeTick] = useState(0);
  useEffect(() => {
    let alive = true;
    void debugToolsProblem().then(found => {
      if (!alive) return;
      setProblem(found);
      if (found === '') void loadAll().then(() => poll());
    });
    return () => { alive = false; };
  }, [loadAll, poll, probeTick]);

  const retry = () => setProbeTick(tick => tick + 1);

  return { problem, context, list, contextError, listError, refreshContext, loadAll, retry };
}
