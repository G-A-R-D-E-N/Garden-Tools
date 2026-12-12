export const NAV_CAP = 50;
export const BOOKMARK_SLOTS = 5;

export interface NavEntry { formKey: string; title: string; plugin: string }
export interface NavHistory { entries: NavEntry[]; index: number }
export type Bookmarks = (NavEntry | null)[];

export const emptyHistory: NavHistory = { entries: [], index: -1 };

export function visit(h: NavHistory, e: NavEntry): NavHistory {
  if (h.entries[h.index]?.formKey === e.formKey) return h;
  const entries = [...h.entries.slice(0, h.index + 1), e];
  const drop = Math.max(0, entries.length - NAV_CAP);
  return { entries: entries.slice(drop), index: entries.length - drop - 1 };
}

export function step(h: NavHistory, delta: -1 | 1): NavHistory | null {
  const index = h.index + delta;
  return index < 0 || index >= h.entries.length ? null : { ...h, index };
}

export function forget(h: NavHistory, formKey: string, activeKey: string): NavHistory {
  const entries = h.entries.filter(e => e.formKey !== formKey);
  const index = entries.map(e => e.formKey).lastIndexOf(activeKey);
  return { entries, index: index >= 0 ? index : entries.length - 1 };
}

export function ownerPlugin(formKey: string): string {
  return formKey.slice(formKey.indexOf(':') + 1);
}

const storageKey = (profile: string | undefined) => `fo4ide.bookmarks.${profile || 'default'}`;

const isEntry = (v: unknown): v is NavEntry => {
  const e = v as Partial<NavEntry> | null;
  return !!e && typeof e.formKey === 'string' && e.formKey.length > 0
    && typeof e.title === 'string' && typeof e.plugin === 'string';
};

export function readBookmarks(profile: string | undefined): Bookmarks {
  let parsed: unknown;
  try { parsed = JSON.parse(localStorage.getItem(storageKey(profile)) || '[]'); } catch { parsed = []; }
  const list = Array.isArray(parsed) ? parsed : [];
  return Array.from({ length: BOOKMARK_SLOTS }, (_, i) => (isEntry(list[i]) ? list[i] : null));
}

export function writeBookmark(profile: string | undefined, slot: number, entry: NavEntry) {
  const list = readBookmarks(profile);
  list[slot] = entry;
  localStorage.setItem(storageKey(profile), JSON.stringify(list));
}
