import { useEffect, useLayoutEffect, useRef, useState } from 'react';
import {
  BOOKMARK_SLOTS, emptyHistory, forget, ownerPlugin, readBookmarks, step, visit, writeBookmark,
  type NavEntry, type NavHistory,
} from './recordNav';

interface RecordNavOptions {
  current: NavEntry | null;
  hasTab: (formKey: string, plugin: string) => boolean;
  selectTab: (formKey: string, plugin: string) => void;
  openByFormKey: (formKey: string, plugin: string) => void | Promise<boolean>;
  session: number;
  closedByLoad?: readonly string[];
  loadedPlugins: readonly string[] | null;
  profile: string | undefined;
  notify: (message: string) => void;
  fail: (message: string) => void;
}

function bookmarkActions(opts: RecordNavOptions, open: (e: NavEntry) => void) {
  const setBookmark = (slot: number) => {
    if (!opts.current) { opts.fail('Open a record before setting a bookmark.'); return; }
    writeBookmark(opts.profile, slot, opts.current);
    opts.notify(`Bookmark ${slot + 1} set to ${opts.current.title || opts.current.formKey}.`);
  };

  const jumpBookmark = (slot: number) => {
    const entry = readBookmarks(opts.profile)[slot];
    if (!entry) { opts.fail(`Bookmark ${slot + 1} is empty. Press Ctrl+${slot + 1} on a record to set it.`); return; }
    const owner = ownerPlugin(entry.formKey).toLowerCase();
    if (opts.loadedPlugins && !opts.loadedPlugins.some(p => p.toLowerCase() === owner)) {
      opts.fail(`Bookmark ${slot + 1} points to ${entry.title || entry.formKey}, but ${ownerPlugin(entry.formKey)} is not loaded. Load that plugin to jump to it.`);
      return;
    }
    open(entry);
  };

  return { setBookmark, jumpBookmark };
}

interface NavActions {
  go: (delta: -1 | 1) => void;
  setBookmark: (slot: number) => void;
  jumpBookmark: (slot: number) => void;
}

function handleNavKey(e: KeyboardEvent, actions: NavActions) {
  if (e.metaKey || e.shiftKey) return;
  const slot = /^[1-5]$/.test(e.key) ? Number(e.key) - 1 : -1;
  if (e.altKey && !e.ctrlKey && (e.key === 'ArrowLeft' || e.key === 'ArrowRight')) {
    e.preventDefault();
    actions.go(e.key === 'ArrowLeft' ? -1 : 1);
  } else if (slot >= 0 && slot < BOOKMARK_SLOTS && e.ctrlKey !== e.altKey) {
    e.preventDefault();
    if (e.ctrlKey) actions.setBookmark(slot);
    else actions.jumpBookmark(slot);
  }
}

function useNavInput(actions: NavActions) {
  const live = useRef(actions);
  useLayoutEffect(() => { live.current = actions; });

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => handleNavKey(e, live.current);
    const onMouse = (e: MouseEvent) => {
      if (e.button !== 3 && e.button !== 4) return;
      e.preventDefault();
      live.current.go(e.button === 3 ? -1 : 1);
    };
    window.addEventListener('keydown', onKey);
    window.addEventListener('mouseup', onMouse);
    return () => {
      window.removeEventListener('keydown', onKey);
      window.removeEventListener('mouseup', onMouse);
    };
  }, []);
  return live;
}

export function useRecordNav(opts: RecordNavOptions) {
  const [hist, setHist] = useState<NavHistory>(emptyHistory);
  const { current } = opts;
  const curKey = current?.formKey ?? '';
  const curTitle = current?.title ?? '';
  const curPlugin = current?.plugin ?? '';

  const [prevSession, setPrevSession] = useState(opts.session);
  if (prevSession !== opts.session) {
    setPrevSession(opts.session);
    setHist(current ? visit(emptyHistory, { formKey: curKey, title: curTitle, plugin: curPlugin }) : emptyHistory);
  }

  const closed = opts.closedByLoad ?? [];
  const [seenClosed, setSeenClosed] = useState(closed.length);
  if (seenClosed !== closed.length) {
    setSeenClosed(closed.length);
    setHist(h => closed.slice(seenClosed).reduce((next, key) => forget(next, key, curKey, curPlugin), h));
  }

  const shown = `${curKey}|${curPlugin.toLowerCase()}`;
  const [prevShown, setPrevShown] = useState('|');
  if (prevShown !== shown) {
    setPrevShown(shown);
    if (curKey) setHist(h => visit(h, { formKey: curKey, title: curTitle, plugin: curPlugin }));
  }

  const open = (e: NavEntry, onMissing?: () => void) => {
    if (opts.hasTab(e.formKey, e.plugin)) { opts.selectTab(e.formKey, e.plugin); return; }
    void Promise.resolve(opts.openByFormKey(e.formKey, e.plugin)).then(found => { if (found === false) onMissing?.(); });
  };

  const go = (delta: -1 | 1) => {
    const next = step(hist, delta);
    if (!next) return;
    const target = next.entries[next.index];
    setHist(next);
    open(target, () => setHist(h => forget(h, target.formKey, curKey, curPlugin)));
  };

  const { setBookmark, jumpBookmark } = bookmarkActions(opts, open);
  const live = useNavInput({ go, setBookmark, jumpBookmark });

  return {
    canBack: hist.index > 0,
    canForward: hist.index >= 0 && hist.index < hist.entries.length - 1,
    back: () => live.current.go(-1),
    forward: () => live.current.go(1),
  };
}
