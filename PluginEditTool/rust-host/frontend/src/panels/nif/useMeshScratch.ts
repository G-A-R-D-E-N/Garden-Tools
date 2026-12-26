import { useEffect, useRef } from 'react';
import type { NifHost } from '../../core/backend';

export type MeshScratch = ReturnType<typeof useMeshScratch>;

export function useMeshScratch(host: NifHost, nifPath: string) {
  const stagingRef = useRef<Promise<string> | null>(null);
  const cleanupRef = useRef<Promise<void> | null>(null);
  const unmounted = useRef(false);
  const running = useRef(false);
  const discardWhenIdle = useRef(false);
  const stagingPath = async () => {
    if (cleanupRef.current) await cleanupRef.current.catch(() => {});
    if (!stagingRef.current) {
      const current = host.CreateMeshScratch().then(path => {
        if (!path || path.startsWith('Error:')) throw new Error(path || 'Could not create mesh scratch');
        return path;
      }).catch(error => {
        if (stagingRef.current === current) stagingRef.current = null;
        throw error;
      });
      stagingRef.current = current;
    }
    return stagingRef.current;
  };
  const clearStaging = () => {
    if (cleanupRef.current) return cleanupRef.current;
    const current = stagingRef.current;
    if (!current) return Promise.resolve();
    const cleanup = (async () => {
      const result = await host.DiscardMeshScratch(await current);
      if (result.startsWith('Error:')) throw new Error(result);
      if (stagingRef.current === current) stagingRef.current = null;
    })().finally(() => { if (cleanupRef.current === cleanup) cleanupRef.current = null; });
    cleanupRef.current = cleanup;
    return cleanup;
  };
  useEffect(() => {
    unmounted.current = false;
    return () => {
      unmounted.current = true;
      if (!running.current) void clearStaging().catch(() => {});
    };
  }, [host, nifPath]);

  const hold = () => {
    running.current = true;
  };

  const settle = () => {
    running.current = false;
    if (unmounted.current || discardWhenIdle.current) {
      discardWhenIdle.current = false;
      void clearStaging().catch(() => {});
    }
  };

  return { stagingPath, clearStaging, hold, settle, unmounted, running, discardWhenIdle };
}
