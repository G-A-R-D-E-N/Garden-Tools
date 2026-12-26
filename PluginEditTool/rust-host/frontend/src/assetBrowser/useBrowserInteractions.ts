import { useEffect, useMemo, useRef, useState, type Dispatch, type SetStateAction, type KeyboardEvent as ReactKeyboardEvent, type MouseEvent as ReactMouseEvent, type DragEvent as ReactDragEvent } from 'react';
import { errorText } from '../core/errors';
import { menuEntries, type MenuAction, type MenuEntry } from './menuModel';
import type { BaseObjectItem } from './placement/baseObjects';
import { BASE_OBJECT_MIME, encodeDragPayload, makeDragPayload, setActiveDragPayload } from './placement/dragPayload';
import { isFavourite, pushRecent, toggleFavourite, type LibraryState } from './drawer/libraryPrefs';
import { clickSelection, EMPTY_SELECTION, pruneSelection, rangeSelection, selectAll, selectOnly, type SelectionState } from './tiles/selection';
import type { DrawerController } from './drawer/useDrawerState';

export type PlaceMode = 'viewCentre' | 'origin';

interface BrowserInteractionOptions {
  items: BaseObjectItem[];
  drawer: DrawerController;
  library: LibraryState;
  setLibrary: Dispatch<SetStateAction<LibraryState>>;
  setActionError: Dispatch<SetStateAction<string | null>>;
  onPlace: (items: BaseObjectItem[], mode: PlaceMode) => void;
  onPreview: (item: BaseObjectItem) => void;
  onDragStart?: (count: number) => void;
}

function useBrowserSelection(items: BaseObjectItem[]) {
  const [rawSelection, setSelection] = useState<SelectionState>(EMPTY_SELECTION);
  const order = useMemo(() => items.map(item => item.formKey), [items]);
  const selection = useMemo(() => pruneSelection(rawSelection, order), [rawSelection, order]);
  const selectedKeys = useMemo(() => new Set(selection.keys), [selection.keys]);
  const selectedItems = useMemo(() => {
    const byKey = new Map(items.map(item => [item.formKey, item] as const));
    return selection.keys.flatMap(key => {
      const item = byKey.get(key);
      return item ? [item] : [];
    });
  }, [items, selection.keys]);
  const activeItem = useMemo(() => items.find(item => item.formKey === selection.anchor) ?? null, [items, selection.anchor]);

  const moveActive = (step: number, extend: boolean) => {
    if (order.length === 0) return;
    const current = selection.anchor === null ? -1 : order.indexOf(selection.anchor);
    const base = current < 0 ? (step > 0 ? -1 : order.length) : current;
    const next = order[Math.min(order.length - 1, Math.max(0, base + step))];
    setSelection(extend ? rangeSelection(selection, order, next) : selectOnly(next));
  };

  return { order, selection, setSelection, selectedKeys, selectedItems, activeItem, moveActive };
}

function useRowMenu() {
  const [menu, setMenu] = useState<{ x: number; y: number } | null>(null);
  useEffect(() => {
    if (!menu) return;
    const close = (e: PointerEvent) => {
      if (e.target instanceof Element && e.target.closest('.ab-menu')) return;
      setMenu(null);
    };
    window.addEventListener('pointerdown', close);
    return () => window.removeEventListener('pointerdown', close);
  }, [menu]);
  return [menu, setMenu] as const;
}

type BrowserSelection = ReturnType<typeof useBrowserSelection>;

interface DragActionOptions {
  picker: BrowserSelection;
  drawer: DrawerController;
  remember: (picked: BaseObjectItem[]) => void;
  setActionError: Dispatch<SetStateAction<string | null>>;
  onDragStart?: (count: number) => void;
}

function useRowDrag({ picker, drawer, remember, setActionError, onDragStart }: DragActionOptions) {
  const dragging = useRef<BaseObjectItem[]>([]);
  const { selection, selectedItems, setSelection } = picker;

  const onRowDragStart = (item: BaseObjectItem, e: ReactDragEvent<HTMLDivElement>) => {
    const inSelection = selection.keys.includes(item.formKey);
    const picked = inSelection ? selectedItems : [item];
    if (!inSelection) setSelection(selectOnly(item.formKey));
    setActionError(null);
    const payload = makeDragPayload(picked);
    setActiveDragPayload(payload);
    dragging.current = picked;
    e.dataTransfer.setData(BASE_OBJECT_MIME, encodeDragPayload(payload));
    e.dataTransfer.effectAllowed = 'copy';
    onDragStart?.(picked.length);
  };

  const onRowDragEnd = (e: ReactDragEvent<HTMLDivElement>) => {
    setActiveDragPayload(null);
    const effect = e.dataTransfer?.dropEffect ?? 'none';
    if (effect !== 'none') remember(dragging.current);
    drawer.dragEnd(effect);
  };

  return { onRowDragStart, onRowDragEnd };
}

interface GridKeyContext {
  picker: BrowserSelection;
  place: (picked: BaseObjectItem[], mode: PlaceMode) => void;
  copy: (lines: string[]) => void;
  openMenu: (at: { x: number; y: number }) => void;
}

function handleSelectionKey(e: ReactKeyboardEvent<HTMLDivElement>, { picker, place, openMenu }: GridKeyContext) {
  const { selection, selectedItems, setSelection } = picker;
  if (e.key === 'Enter') {
    if (selectedItems.length === 0) return;
    e.preventDefault();
    place(selectedItems, 'viewCentre');
  } else if (e.key === 'Escape') {
    if (selection.keys.length === 0) return;
    e.preventDefault();
    setSelection(EMPTY_SELECTION);
  } else if (e.key === 'ContextMenu' || (e.key === 'F10' && e.shiftKey)) {
    if (selectedItems.length === 0) return;
    e.preventDefault();
    openMenu(rowAnchor(e.currentTarget, selection.anchor));
  }
}

function handleGridKey(e: ReactKeyboardEvent<HTMLDivElement>, context: GridKeyContext) {
  const { order, selectedItems, setSelection, moveActive } = context.picker;
  const modified = e.ctrlKey || e.metaKey;
  if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
    e.preventDefault();
    moveActive(e.key === 'ArrowDown' ? 1 : -1, e.shiftKey);
  } else if (modified && e.key.toLowerCase() === 'a') {
    e.preventDefault();
    setSelection(selectAll(order));
  } else if (modified && e.key.toLowerCase() === 'c') {
    e.preventDefault();
    context.copy(selectedItems.map(item => item.hexId));
  } else {
    handleSelectionKey(e, context);
  }
}

export function useBrowserInteractions({ items, drawer, library, setLibrary, setActionError,
  onPlace, onPreview, onDragStart }: BrowserInteractionOptions) {
  const picker = useBrowserSelection(items);
  const { order, selection, setSelection, selectedKeys, selectedItems, activeItem, moveActive } = picker;
  const [menu, setMenu] = useRowMenu();

  const copy = (lines: string[]) => {
    if (lines.length === 0) return;
    navigator.clipboard?.writeText(lines.join('\n')).catch(e => setActionError(errorText(e)));
  };

  const remember = (picked: BaseObjectItem[]) => {
    if (picked.length === 0) return;
    setLibrary(prev => ({ ...prev, recent: pushRecent(prev.recent, picked) }));
  };

  const place = (picked: BaseObjectItem[], mode: PlaceMode) => {
    setActionError(null);
    remember(picked);
    onPlace(picked, mode);
  };

  const runMenu = (action: MenuAction) => {
    setMenu(null);
    if (selectedItems.length === 0) return;
    switch (action) {
      case 'placeViewCentre': place(selectedItems, 'viewCentre'); break;
      case 'placeOrigin': place(selectedItems, 'origin'); break;
      case 'copyHexId': copy(selectedItems.map(item => item.hexId)); break;
      case 'copyEditorId': copy(selectedItems.map(item => item.editorId)); break;
      case 'copyModelPath': copy(selectedItems.map(item => item.modelPath).filter(path => path !== '')); break;
      case 'copyFormKey': copy(selectedItems.map(item => item.formKey)); break;
      case 'preview': onPreview(selectedItems[0]); break;
    }
  };

  const onRowClick = (item: BaseObjectItem, e: ReactMouseEvent<HTMLDivElement>) => {
    setActionError(null);
    setSelection(prev => clickSelection(prev, order, item.formKey, { ctrl: e.ctrlKey || e.metaKey, shift: e.shiftKey }));
  };

  const onRowContext = (item: BaseObjectItem, e: ReactMouseEvent<HTMLDivElement>) => {
    e.preventDefault();
    if (!selection.keys.includes(item.formKey)) setSelection(selectOnly(item.formKey));
    setMenu({ x: e.clientX, y: e.clientY });
  };

  const { onRowDragStart, onRowDragEnd } = useRowDrag({ picker, drawer, remember, setActionError, onDragStart });

  const onGridKey = (e: ReactKeyboardEvent<HTMLDivElement>) => handleGridKey(e, { picker, place, copy, openMenu: setMenu });

  const toggleFavouriteItem = (item: BaseObjectItem) => {
    setLibrary(prev => ({ ...prev, favourites: toggleFavourite(prev.favourites, item) }));
  };

  const clearSelection = () => setSelection(EMPTY_SELECTION);

  const favourite = (item: BaseObjectItem | null) =>
    item !== null && isFavourite(library.favourites, item.formKey);

  const menuItems: MenuEntry[] = menu && selectedItems.length > 0
    ? menuEntries(selectedItems.length, selectedItems.some(item => item.modelPath !== ''))
    : [];

  return {
    selection,
    selectedKeys,
    selectedItems,
    activeItem,
    menu,
    menuItems,
    closeMenu: () => setMenu(null),
    runMenu,
    onRowClick,
    onRowContext,
    onRowDragStart,
    onRowDragEnd,
    moveActive,
    onGridKey,
    place,
    copy,
    toggleFavouriteItem,
    favourite,
    clearSelection,
  };
}

function rowAnchor(grid: HTMLElement, key: string | null): { x: number; y: number } {
  const row = Array.from(grid.querySelectorAll<HTMLElement>('[data-key]')).find(el => el.dataset.key === key);
  const rect = (row ?? grid).getBoundingClientRect();
  return { x: rect.left + 16, y: rect.bottom };
}
