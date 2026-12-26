export const PREVIEW_SCHEMA_VERSION = 1;
export const PREVIEW_MEMORY_CAPACITY = 600;

export interface PreviewEntry {
  url: string;
  size: [number, number, number] | null;
}

export interface PreviewStore {
  get(key: string): Promise<PreviewEntry | undefined>;
  put(key: string, entry: PreviewEntry): Promise<void>;
}

export function previewKey(modelPath: string): string {
  return `v${PREVIEW_SCHEMA_VERSION}|${modelPath.trim().split('/').join('\\').toLowerCase()}`;
}

export class PreviewCache {
  private readonly entries = new Map<string, PreviewEntry>();
  private readonly capacity: number;
  private readonly store: PreviewStore | null;
  private closed = false;

  constructor(capacity: number, store: PreviewStore | null) {
    this.capacity = Math.max(1, Math.floor(capacity));
    this.store = store;
  }

  get size(): number {
    return this.entries.size;
  }

  peek(modelPath: string): PreviewEntry | undefined {
    const key = previewKey(modelPath);
    const hit = this.entries.get(key);
    if (hit) this.touch(key, hit);
    return hit;
  }

  async load(modelPath: string): Promise<PreviewEntry | undefined> {
    const hit = this.peek(modelPath);
    if (hit || !this.store) return hit;
    const key = previewKey(modelPath);
    try {
      const stored = await this.store.get(key);
      if (stored) this.keep(key, stored);
      return stored;
    } catch {
      return undefined;
    }
  }

  close(): void {
    this.closed = true;
    this.entries.clear();
  }

  remember(modelPath: string, entry: PreviewEntry): void {
    if (this.closed) return;
    const key = previewKey(modelPath);
    this.keep(key, entry);
    if (this.store) void this.store.put(key, entry).catch(() => undefined);
  }

  private touch(key: string, entry: PreviewEntry): void {
    this.entries.delete(key);
    this.entries.set(key, entry);
  }

  private keep(key: string, entry: PreviewEntry): void {
    this.touch(key, entry);
    while (this.entries.size > this.capacity) {
      const oldest = this.entries.keys().next().value;
      if (oldest === undefined) break;
      this.entries.delete(oldest);
    }
  }
}
