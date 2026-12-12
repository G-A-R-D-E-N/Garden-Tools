import { WORKER_SOURCE } from './applyScriptWorkerSource';
import type { WorkerLike } from './applyScriptRunner';

export interface LoopbackWorker extends WorkerLike { scope: Record<string, unknown>; terminated: boolean }

export function createLoopbackWorker(): LoopbackWorker {
  const scope: Record<string, unknown> = {
    fetch: () => 'network', XMLHttpRequest: class {}, importScripts: () => 'import', WebSocket: class {},
  };
  const worker: LoopbackWorker = {
    scope, terminated: false, onmessage: null, onerror: null,
    postMessage(message) {
      const copy = structuredClone(message);
      queueMicrotask(() => { if (!worker.terminated) (scope.onmessage as (e: { data: unknown }) => void)({ data: copy }); });
    },
    terminate() { worker.terminated = true; },
  };
  scope.postMessage = (message: unknown) => {
    const copy = structuredClone(message);
    queueMicrotask(() => { if (!worker.terminated) worker.onmessage?.({ data: copy }); });
  };
  (new Function(`return ${WORKER_SOURCE}`)() as (s: unknown) => void)(scope);
  return worker;
}
