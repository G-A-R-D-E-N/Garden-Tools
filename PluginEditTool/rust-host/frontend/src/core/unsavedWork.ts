// Invariant: no imports, because closeGuard.ts loads this before hostbridge.ts.
const SHARED_PREFIX = 'fo4ide.unsaved.';
const SESSION_KEY = 'fo4ide.session';
const STALE_MS = 10_000;
const HEARTBEAT_MS = 3_000;
const INSTANCE_ID = (() => {
  try {
    const existing = sessionStorage.getItem(SESSION_KEY);
    if (existing && existing !== '1') return existing;
    const created = `inst-${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 8)}`;
    sessionStorage.setItem(SESSION_KEY, created);
    return created;
  } catch {
    return `inst-${Math.random().toString(36).slice(2, 10)}`;
  }
})();
const OWN_KEY = `${SHARED_PREFIX}${INSTANCE_ID}.${Math.random().toString(36).slice(2)}`;
const held = new Map<symbol, { tab: string; label: string }>();
const listeners = new Set<() => void>();
const changed = () => listeners.forEach(listener => listener());
let heartbeat: ReturnType<typeof setInterval> | null = null;

interface StoredRecord {
  labels: string[];
  instance?: string;
  seenAt?: number;
}

export function onUnsavedChange(listener: () => void): () => void {
  listeners.add(listener);
  return () => { listeners.delete(listener); };
}

export function holdUnsaved(tab: string, label: string): () => void {
  const key = Symbol();
  held.set(key, { tab, label });
  publish();
  changed();
  return () => { held.delete(key); publish(); changed(); };
}

export const unsavedLabels = (tab?: string): string[] =>
  [...new Set([...held.values()].filter(work => !tab || work.tab === tab).map(work => work.label))];

function stopHeartbeat(): void {
  if (heartbeat !== null) {
    clearInterval(heartbeat);
    heartbeat = null;
  }
}

// Other windows only see this window's unsaved work through storage.
function ensureHeartbeat(): void {
  if (heartbeat !== null) return;
  heartbeat = setInterval(() => {
    if (held.size === 0) { stopHeartbeat(); return; }
    try {
      const current = unsavedLabels();
      if (current.length) {
        localStorage.setItem(OWN_KEY, JSON.stringify({ labels: current, instance: INSTANCE_ID, seenAt: Date.now() }));
      }
    } catch {
      return;
    }
  }, HEARTBEAT_MS);
}

function publish(): void {
  const labels = unsavedLabels();
  if (!labels.length) {
    stopHeartbeat();
    try { localStorage.removeItem(OWN_KEY); } catch { return; }
    return;
  }
  ensureHeartbeat();
  try {
    const record: StoredRecord = { labels, instance: INSTANCE_ID, seenAt: Date.now() };
    localStorage.setItem(OWN_KEY, JSON.stringify(record));
  } catch {
    return;
  }
}

function otherWindowKeys(): string[] {
  try {
    return Array.from({ length: localStorage.length }, (_, index) => localStorage.key(index) ?? '')
      .filter(key => key.startsWith(SHARED_PREFIX) && key !== OWN_KEY);
  } catch {
    return [];
  }
}

function parseRecord(key: string): StoredRecord {
  try {
    const raw: unknown = JSON.parse(localStorage.getItem(key) ?? '[]');
    if (Array.isArray(raw)) {
      return { labels: raw.filter((label): label is string => typeof label === 'string') };
    }
    if (raw && typeof raw === 'object') {
      const obj = raw as { labels?: unknown; instance?: unknown; seenAt?: unknown };
      const labels = Array.isArray(obj.labels) ? obj.labels.filter((label): label is string => typeof label === 'string') : [];
      const instance = typeof obj.instance === 'string' ? obj.instance : undefined;
      const seenAt = typeof obj.seenAt === 'number' && Number.isFinite(obj.seenAt) ? obj.seenAt : undefined;
      return { labels, instance, seenAt };
    }
    return { labels: [] };
  } catch {
    return { labels: [] };
  }
}

function isStale(record: StoredRecord): boolean {
  return record.seenAt === undefined || Date.now() - record.seenAt > STALE_MS;
}

export const allUnsavedLabels = (): string[] =>
  [...new Set([...unsavedLabels(), ...otherWindowKeys().flatMap(key => parseRecord(key).labels)])];

// Call once the user has given the work up, so a closed window leaves nothing behind.
export function forgetOwnWork(): void {
  stopHeartbeat();
  try { localStorage.removeItem(OWN_KEY); } catch { return; }
}

export function forgetOtherWindows(): void {
  try {
    for (const key of otherWindowKeys()) {
      const record = parseRecord(key);
      if (isStale(record) || record.instance === INSTANCE_ID) {
        localStorage.removeItem(key);
      }
    }
  } catch {
    return;
  }
}

// Call from the main window only: only remove records confirmed stale, never another live app copy's records.
export function forgetEarlierRuns(): void {
  try {
    for (const key of otherWindowKeys()) {
      if (isStale(parseRecord(key))) localStorage.removeItem(key);
    }
  } catch {
    return;
  }
}
