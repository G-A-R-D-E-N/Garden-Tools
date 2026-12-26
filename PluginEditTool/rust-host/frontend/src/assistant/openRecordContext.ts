export interface OpenRecordContext {
  title: string;
  formKey: string;
}

let current: OpenRecordContext | null = null;
const listeners = new Set<() => void>();

export function setOpenRecordContext(next: OpenRecordContext | null): void {
  if (current?.formKey === next?.formKey && current?.title === next?.title) return;
  current = next;
  listeners.forEach(fn => fn());
}

export function getOpenRecordContext(): OpenRecordContext | null {
  return current;
}

export function subscribeOpenRecordContext(fn: () => void): () => void {
  listeners.add(fn);
  return () => { listeners.delete(fn); };
}
