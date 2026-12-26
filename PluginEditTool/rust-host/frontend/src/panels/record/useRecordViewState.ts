import { useEffect, useMemo, useRef, useState, type RefObject } from 'react';
import type { ConflictFieldRow, ConflictMatrix, ElementActions } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import { buildActions } from '../../Workspace/actions';
import { back, type useRecordActions } from './recordActions';
import { errorText, sectionOf, type RecordUndo } from './RecordViewModel';
import { useHiddenPlugins, useRecordJump } from './inspectorBus';
import type { RecordFilters } from './useRecordRows';

export type RecordTab = 'grid' | 'fields' | 'conflicts' | 'references' | 'history' | 'dependencies' | 'typed';

export interface Menu { x: number; y: number; row: ConflictFieldRow; col: number; }
export interface Edit { field: string; col: number; }

export function useRecordTab(externalTab?: RecordTab, onTabChange?: (t: RecordTab) => void) {
  const [internalTab, setInternalTab] = useState<RecordTab>('grid');
  const recordTab = externalTab ?? internalTab;
  const setRecordTab = (t: RecordTab) => { setInternalTab(t); onTabChange?.(t); };
  return [recordTab, setRecordTab] as const;
}

export function useStoredChoice<T extends string>(key: string, fallback: T) {
  const [choice, setChoice] = useState<T>(() => (localStorage.getItem(key) as T) || fallback);
  const change = (next: T) => {
    setChoice(next);
    localStorage.setItem(key, next);
  };
  return [choice, change] as const;
}

export function useCellEdit() {
  const [edit, setEdit] = useState<Edit | null>(null);
  const [editVal, setEditVal] = useState('');
  return { edit, setEdit, editVal, setEditVal };
}

export function usePopups() {
  const [picker, setPicker] = useState<{ row: ConflictFieldRow; col: number } | null>(null);
  const [notice, setNotice] = useState<{ kind: string; text: string } | null>(null);
  const [conditions, setConditions] = useState<{ plugin: string; path: string; label: string } | null>(null);
  return { picker, setPicker, notice, setNotice, conditions, setConditions };
}

export function useRecordStatus(undo: RecordUndo) {
  const [status, setStatus] = useState('');
  const undoRef = useRef(undo);
  useEffect(() => { undoRef.current = undo; });
  const seenUndoMessage = useRef(undo.message?.seq);
  useEffect(() => {
    if (!undo.message || undo.message.seq === seenUndoMessage.current) return;
    seenUndoMessage.current = undo.message.seq;
    setStatus(undo.message.text);
  }, [undo.message]);
  return { status, setStatus, undoRef };
}

export function useCompareColumns(matrix: ConflictMatrix) {
  const [anchors, setAnchors] = useState<[string, string] | null>(null);
  const [compareOnly, setCompareOnly] = useState(false);
  const hidden = useHiddenPlugins(matrix.FormKey);

  const visibleCols = useMemo(() => {
    const all = matrix.Plugins.map((_, i) => i);
    let cols = all;
    if (compareOnly && anchors) {
      const picked = [matrix.Plugins.indexOf(anchors[0]), matrix.Plugins.indexOf(anchors[1])].filter(i => i >= 0);
      if (picked.length) cols = [...new Set(picked)].sort((a, b) => a - b);
    }
    const shown = cols.filter(i => !hidden.includes(matrix.Plugins[i]));
    return shown.length ? shown : cols;
  }, [matrix.Plugins, compareOnly, anchors, hidden]);

  return { anchors, setAnchors, compareOnly, setCompareOnly, visibleCols };
}

export function useRecordMenu(matrix: ConflictMatrix, setStatus: (status: string) => void) {
  const [menu, setMenu] = useState<Menu | null>(null);
  const [editablePlugins, setEditablePlugins] = useState<string[]>([]);
  const [elementActions, setElementActions] = useState<ElementActions | null>(null);
  const openMenu = (m: Menu) => { setMenu(m); setElementActions(null); };
  const menuSeq = useRef(0);

  useEffect(() => {
    const close = () => setMenu(null);
    window.addEventListener('click', close);
    window.addEventListener('scroll', close, true);
    return () => { window.removeEventListener('click', close); window.removeEventListener('scroll', close, true); };
  }, []);

  useEffect(() => {
    if (!menu) return;
    const b = back();
    if (!b) return;
    const mine = ++menuSeq.current;
    const live = () => mine === menuSeq.current;
    (async () => {
      try { const raw = await b.GetEditablePlugins(); if (live()) setEditablePlugins(JSON.parse(raw)); }
      catch (e) { if (live()) { setEditablePlugins([]); setStatus('Could not list editable plugins: ' + errorText(e)); } }
      try {
        const raw = await b.DescribeElement(matrix.Plugins[menu.col], matrix.FormKey, menu.row.Field);
        if (live()) setElementActions(JSON.parse(raw));
      } catch (e) { if (live()) { setElementActions(null); setStatus('Could not read element actions: ' + errorText(e)); } }
    })();
  }, [menu]);

  return { menu, setMenu, openMenu, editablePlugins, elementActions };
}

export function useGridJump({ matrix, highlightField, highlightSeq, filters, showGrid, gridRef }: {
  matrix: ConflictMatrix;
  highlightField?: string;
  highlightSeq?: number;
  filters: RecordFilters;
  showGrid: () => void;
  gridRef: RefObject<HTMLDivElement | null>;
}) {
  const [flashKey, setFlashKey] = useState({ field: highlightField, seq: highlightSeq });
  const [seenHighlight, setSeenHighlight] = useState(highlightSeq);
  if (highlightSeq !== seenHighlight) {
    setSeenHighlight(highlightSeq);
    if (highlightField) setFlashKey({ field: highlightField, seq: highlightSeq });
  }
  const flashSeq = (r: ConflictFieldRow) =>
    r.Field === flashKey.field && ((flashKey.seq ?? 0) < 0 || r.Field === highlightField) ? flashKey.seq : undefined;
  const rowKey = (r: ConflictFieldRow, ri: number) => r.Field === flashKey.field ? `${ri}:${flashKey.seq}` : ri;
  const [jump, setJump] = useState<{ target: string; n: number } | null>(null);
  const jumpCount = useRef(0);

  useRecordJump(target => {
    showGrid();
    filters.setRawView(false); filters.setFilter(''); filters.setValueFilter(''); filters.setOnlyDiffing(false); filters.setSeverityFilter('all');
    if (target.startsWith('section:')) {
      filters.setGrouped(true);
    } else {
      const field = target.slice('field:'.length);
      const at = matrix.Rows.findIndex(x => x.Field === field);
      if (at >= 0) {
        const parents: Record<string, boolean> = {};
        for (let i = at - 1, lvl = matrix.Rows[at].Level; i >= 0 && lvl > 0; i--) {
          if (matrix.Rows[i].Level < lvl) { parents[matrix.Rows[i].Field] = true; lvl = matrix.Rows[i].Level; }
        }
        filters.setOv(prev => ({ ...prev, ...parents }));
        filters.setSectionOpen(prev => ({ ...prev, [sectionOf(matrix.Rows[at]).id]: true }));
      }
      setFlashKey({ field, seq: -(++jumpCount.current) });
    }
    setJump(j => ({ target, n: (j?.n ?? 0) + 1 }));
  });

  useEffect(() => {
    if (!jump) return;
    const el = [...(gridRef.current?.querySelectorAll('[data-jump]') ?? [])]
      .find(e => e.getAttribute('data-jump') === jump.target);
    el?.scrollIntoView?.({ block: 'center', behavior: 'smooth' });
  }, [jump, gridRef]);

  return { flashSeq, rowKey };
}

export function useHeaderActions(matrix: ConflictMatrix, winnerCol: number, editablePlugins: string[], actions: ReturnType<typeof useRecordActions>) {
  const { pickPlugin: askForTarget } = useDialogs();
  const { copyInto, renumberFormId, compactEsl, cleanPlugin, deleteRecord } = actions;
  const copyWinnerAsOverride = () => {
    void (async () => {
      const picked = await askForTarget({
        title: 'Copy as override',
        defaultNewName: 'ConflictPatch',
        description: `Copies ${matrix.EditorID || matrix.FormKey} from ${matrix.Plugins[winnerCol]} into the plugin you choose, as an override.`,
        confirmLabel: 'Copy',
        defaultTarget: editablePlugins[0] ?? '',
      });
      if (picked) await copyInto(winnerCol, picked.target);
    })();
  };
  // eslint-disable-next-line react-hooks/preserve-manual-memoization -- constraint: rebuild only when record, winner or targets change
  const headerActions = useMemo(() => buildActions({
    copyAsOverride: copyWinnerAsOverride,
    changeFormId: () => void renumberFormId(winnerCol),
    compactToEsl: () => void compactEsl(winnerCol),
    cleanUdr: () => void cleanPlugin(winnerCol),
    deleteRecord: () => void deleteRecord(winnerCol),
  }), [matrix.FormKey, matrix.Winner, editablePlugins]);

  return { headerActions, copyWinnerAsOverride };
}
