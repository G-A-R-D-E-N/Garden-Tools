import { useEffect, useMemo, useRef, useState } from 'react';
import { EyeOff, Link2, Clock, Network, HelpCircle, Lock, Redo2, Search, Undo2, X } from 'lucide-react';
import { TYPED_RECORD_TYPES, type ConflictMatrix, type ConflictFieldRow, type ElementActions, type BulkTarget } from '../../core/backend';
import { ScalarEditor } from './ScalarEditor';
import RecordPicker from './RecordPicker';
import TypedRecordPanel from './TypedRecordPanel';
import DestructiblePanel from './DestructiblePanel';
import RecordFlagsPanel from './RecordFlagsPanel';
import RecordModelPreview from './RecordModelPreview';
import ConditionsEditor from './ConditionsEditor';
import { useDialogs } from '../../core/useDialogs';
import WorkspaceHeader, { ActionsMenu } from '../../Workspace/WorkspaceHeader';
import { buildActions } from '../../Workspace/actions';
import ConflictsView, { type ConflictLayout } from '../../Workspace/ConflictsView';
import { back, recordHotkey, useRecordActions, type RecordHotkey } from './recordActions';
import RecordContextMenu from './RecordContextMenu';
import { defaultExpanded, type SeverityFilter, SEVERITY_SETS, LEVEL_BADGES, LEGEND_ROWS, LEGEND_CELLS } from './recordStatus';
import {
  blankOverride, buildSections, conflictGroupsOf, isAuthoring, isGenuineConflict, isRowEmpty, pluginWritable, prettyLabel,
  readOnlyReason, sectionOf, winnerIndex,
} from './recordFieldGroups';
import { RecordGrid, ConflictGroupsTable, type GridCtx, type GridItem } from './RecordGrid';
import { DepsTab, FieldsTab, HistoryTab, ReferencesTab } from './RecordListTabs';
import RecordStatusBar from './RecordStatusBar';
import { useRecordScans } from './useRecordScans';
import { readFieldValue, type RecordUndo } from './recordUndo';
import { planDrop, planRecordDrop, resolveRecordFormKey, type RecordDrag } from './recordDragDrop';
import { isEditableTarget, undoRedoKey } from '../cell/patch/useCellUndoShortcuts';
import { useIsPaneActive } from '../../Shell/workbenchContext';
import { jumpToRecordTarget, useHiddenPlugins, useRecordJump } from './inspectorBus';
import './RecordView.css';
import { errorText } from '../../core/errors';
import { isModelPathField, refreshBoundsAfterModelEdit } from './objectBounds';

export type RecordTab = 'grid' | 'fields' | 'conflicts' | 'references' | 'history' | 'dependencies' | 'typed';

const DESTRUCTIBLE_RECORD_TYPES = new Set([
  'ACTI', 'ALCH', 'AMMO', 'ARMO', 'BOOK', 'CONT', 'DOOR', 'FURN',
  'INGR', 'KEYM', 'LIGH', 'LVLI', 'MISC', 'MSTT', 'NPC_', 'PROJ',
  'STAT', 'TACT', 'TERM', 'WEAP',
]);

interface Menu { x: number; y: number; row: ConflictFieldRow; col: number; }
interface Edit { field: string; col: number; }
type ColumnWidthMode = 'standard' | 'fitAll' | 'fitText' | 'fitSmart';

function TabBtn({ id, current, set, children, count }: {
  id: RecordTab; current: RecordTab; set: (t: RecordTab) => void;
  children: React.ReactNode; count?: number;
}) {
  return (
    <button className={`rv-tab ${current === id ? 'active' : ''}`} onClick={() => set(id)}>
      {children}
      {count !== undefined && count > 0 && <span className="rv-tab-count">{count}</span>}
    </button>
  );
}

export default function RecordView(
  { matrix, plugin, onReload, onOpenRecord, activeTab: externalTab, onTabChange, highlightField,
    highlightSeq, onPluginsChanged, selectedRecords, selectedTypes, setErrorStr, recordUndo: undo }: {
    matrix: ConflictMatrix; plugin: string;
    onReload: () => Promise<void>;
    onOpenRecord?: (formKey: string, plugin: string) => void;
    activeTab?: RecordTab;
    onTabChange?: (t: RecordTab) => void;
    highlightField?: string;
    highlightSeq?: number;
    onPluginsChanged?: () => void;
    selectedRecords?: BulkTarget[]; selectedTypes?: string[]; setErrorStr?: (message: string) => void;
    recordUndo: RecordUndo;
  }
) {
  const [internalTab, setInternalTab] = useState<RecordTab>('grid');
  const recordTab = externalTab ?? internalTab;
  const setRecordTab = (t: RecordTab) => { setInternalTab(t); onTabChange?.(t); };

  const [filter, setFilter] = useState('');
  const [valueFilter, setValueFilter] = useState('');
  const [legendOpen, setLegendOpen] = useState(false);
  const [destOpen, setDestOpen] = useState(false);
  const [flagsOpen, setFlagsOpen] = useState(false);
  const [onlyDiffing, setOnlyDiffing] = useState(false);
  const [rawView, setRawView] = useState(false);
  const [grouped, setGrouped] = useState(true);
  const [hideEmpty, setHideEmpty] = useState(true);
  const [sectionOpen, setSectionOpen] = useState<Record<string, boolean>>({});
  const [severityFilter, setSeverityFilter] = useState<SeverityFilter>('all');
  const [ov, setOv] = useState<Record<string, boolean>>({});
  const [menu, setMenu] = useState<Menu | null>(null);
  const openMenu = (m: Menu) => { setMenu(m); setElementActions(null); };
  const [edit, setEdit] = useState<Edit | null>(null);
  const [editVal, setEditVal] = useState('');
  const [picker, setPicker] = useState<{ row: ConflictFieldRow; col: number } | null>(null);
  const [notice, setNotice] = useState<{ kind: string; text: string } | null>(null);

  const { pickPlugin: askForTarget } = useDialogs();
  const [conditions, setConditions] = useState<{ plugin: string; path: string; label: string } | null>(null);
  const [status, setStatus] = useState('');
  const [editablePlugins, setEditablePlugins] = useState<string[]>([]);
  const [elementActions, setElementActions] = useState<ElementActions | null>(null);
  const [collapsedGroups, setCollapsedGroups] = useState<Record<number, boolean>>({});

  const [columnWidthMode, setColumnWidthMode] = useState<ColumnWidthMode>(
    () => (localStorage.getItem('rvColumnWidthMode') as ColumnWidthMode) || 'fitAll');
  const changeColumnWidthMode = (m: ColumnWidthMode) => {
    setColumnWidthMode(m);
    localStorage.setItem('rvColumnWidthMode', m);
  };

  const [flashKey, setFlashKey] = useState({ field: highlightField, seq: highlightSeq });
  const [seenHighlight, setSeenHighlight] = useState(highlightSeq);
  if (highlightSeq !== seenHighlight) {
    setSeenHighlight(highlightSeq);
    if (highlightField) setFlashKey({ field: highlightField, seq: highlightSeq });
  }
  const flashing = (r: ConflictFieldRow) =>
    r.Field === flashKey.field && ((flashKey.seq ?? 0) < 0 || r.Field === highlightField);
  const rowKey = (r: ConflictFieldRow, ri: number) => r.Field === flashKey.field ? `${ri}:${flashKey.seq}` : ri;
  const [prevFormKey, setPrevFormKey] = useState(matrix.FormKey);
  const [jump, setJump] = useState<{ target: string; n: number } | null>(null);
  const jumpCount = useRef(0);
  const gridRef = useRef<HTMLDivElement>(null);

  const scans = useRecordScans(matrix.FormKey, recordTab, matrix);
  const undoRef = useRef(undo);
  useEffect(() => { undoRef.current = undo; });
  const rootRef = useRef<HTMLDivElement>(null);
  const paneActive = useIsPaneActive();
  const seenUndoMessage = useRef(undo.message?.seq);
  useEffect(() => {
    if (!undo.message || undo.message.seq === seenUndoMessage.current) return;
    seenUndoMessage.current = undo.message.seq;
    setStatus(undo.message.text);
  }, [undo.message]);
  const menuSeq = useRef(0);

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
  const [conflictLayout, setConflictLayout] = useState<ConflictLayout>(
    () => (localStorage.getItem('conflictLayout') as ConflictLayout) || 'cards');
  const changeLayout = (next: ConflictLayout) => {
    setConflictLayout(next);
    localStorage.setItem('conflictLayout', next);
  };

  useEffect(() => {
    const close = () => setMenu(null);
    window.addEventListener('click', close);
    window.addEventListener('scroll', close, true);
    return () => { window.removeEventListener('click', close); window.removeEventListener('scroll', close, true); };
  }, []);

  if (prevFormKey !== matrix.FormKey) {
    setPrevFormKey(matrix.FormKey);
    setCollapsedGroups({}); setSectionOpen({}); setNotice(null);
    setAnchors(null); setEdit(null);
  }

  useRecordJump(target => {
    setRecordTab('grid');
    setRawView(false); setFilter(''); setValueFilter(''); setOnlyDiffing(false); setSeverityFilter('all');
    if (target.startsWith('section:')) {
      setGrouped(true);
    } else {
      const field = target.slice('field:'.length);
      const at = matrix.Rows.findIndex(x => x.Field === field);
      if (at >= 0) {
        const parents: Record<string, boolean> = {};
        for (let i = at - 1, lvl = matrix.Rows[at].Level; i >= 0 && lvl > 0; i--) {
          if (matrix.Rows[i].Level < lvl) { parents[matrix.Rows[i].Field] = true; lvl = matrix.Rows[i].Level; }
        }
        setOv(prev => ({ ...prev, ...parents }));
        setSectionOpen(prev => ({ ...prev, [sectionOf(matrix.Rows[at]).id]: true }));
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
  }, [jump]);

  const winnerIdx = useMemo(() => winnerIndex(matrix.Plugins, matrix.Winner), [matrix]);
  const writable = useMemo(() => matrix.Plugins.map((_, i) => pluginWritable(matrix.Rows, i)), [matrix]);

  const isCollapsed = (r: ConflictFieldRow) => !(r.Field in ov ? ov[r.Field] : defaultExpanded(r));
  const toggle = (r: ConflictFieldRow) =>
    setOv(prev => ({ ...prev, [r.Field]: r.Field in prev ? !prev[r.Field] : !defaultExpanded(r) }));

  const f = filter.trim().toLowerCase();
  const vf = valueFilter.trim().toLowerCase();
  const filtering = f.length > 0 || vf.length > 0;
  const label = (r: ConflictFieldRow) => rawView ? (r.DisplayLabel || r.Field) : prettyLabel(r.DisplayLabel || r.Field);

  const viewRows = useMemo(() => matrix.Rows.filter(r =>
    rawView ? r.Group === 'Raw' || isAuthoring(r) : r.Group !== 'Raw'), [matrix.Rows, rawView]);

  const matched = useMemo(() => viewRows.filter(r => {
    if (onlyDiffing && !r.Differs) return false;
    if (f && !`${prettyLabel(r.DisplayLabel || r.Field)} ${r.DisplayLabel || r.Field}`.toLowerCase().includes(f)) return false;
    if (vf && !r.Values.some(v => v.toLowerCase().includes(vf))) return false;
    if (severityFilter !== 'all' && !SEVERITY_SETS[severityFilter].has(r.Severity ?? 'none')) return false;
    return true;
  }), [viewRows, f, vf, onlyDiffing, severityFilter]);

  const rows = useMemo(() => {
    if (filtering) return matched;
    const out: ConflictFieldRow[] = [];
    const collapsedLevels: number[] = [];
    for (const r of matched) {
      while (collapsedLevels.length && collapsedLevels[collapsedLevels.length - 1] >= r.Level) collapsedLevels.pop();
      if (collapsedLevels.length > 0) continue;
      out.push(r);
      if (r.HasChildren && isCollapsed(r)) collapsedLevels.push(r.Level);
    }
    return out;
  }, [matched, ov, filtering]);

  const hideActive = !rawView && hideEmpty && !filtering;
  const emptyCount = useMemo(() => rawView ? 0 : viewRows.filter(r => !(grouped && isAuthoring(r)) && isRowEmpty(r)).length,
    [viewRows, rawView, grouped]);

  const { items, hiddenEmpty } = useMemo(() => {
    if (rawView || !grouped) {
      const kept = hideActive ? rows.filter(r => !isRowEmpty(r)) : rows;
      return { items: kept.map((row): GridItem => ({ kind: 'row', row })), hiddenEmpty: rows.length - kept.length };
    }
    const out: GridItem[] = [];
    let hiddenN = 0;
    for (const section of buildSections(rows)) {
      const summary = hideActive && section.allEmpty;
      const open = sectionOpen[section.id] ?? !summary;
      out.push({ kind: 'section', section, open, summary });
      if (!open) { if (summary) hiddenN += section.rows.length; continue; }
      for (const row of section.rows) {
        if (hideActive && !section.allEmpty && isRowEmpty(row)) { hiddenN++; continue; }
        out.push({ kind: 'row', row });
      }
    }
    return { items: out, hiddenEmpty: hiddenN };
  }, [rows, rawView, grouped, hideActive, sectionOpen]);

  const decodedRows = useMemo(() => matrix.Rows.filter(r => r.Group !== 'Raw'), [matrix.Rows]);
  const conflictLeafRows = useMemo(() => decodedRows.filter(isGenuineConflict), [decodedRows]);
  const conflictGroups = useMemo(() => conflictGroupsOf(decodedRows), [decodedRows]);
  const blankRows = useMemo(
    () => decodedRows.filter(r => blankOverride(r, winnerIdx)), [decodedRows, winnerIdx]);

  const startEdit = (r: ConflictFieldRow, col: number) => {
    setMenu(null);
    if (r.HasChildren) return;
    const ro = readOnlyReason(r, col, matrix.Plugins[col], writable[col]);
    if (ro) { setNotice(ro); return; }
    setNotice(null);
    if (r.EditKind === 'Ref') { setPicker({ row: r, col }); return; }
    setEdit({ field: r.Field, col });
    setEditVal(r.Values[col] ?? '');
  };

  const setOne = async (b: NonNullable<ReturnType<typeof back>>, r: ConflictFieldRow, col: number, value: string) => {
    const before = await readFieldValue(matrix.Plugins[col], matrix.FormKey, r.Field).catch(() => null);
    const saved = await b.SetField(matrix.Plugins[col], matrix.FormKey, r.Field, value);
    await undo.record({
      plugin: matrix.Plugins[col], formKey: matrix.FormKey, field: r.Field,
      label: r.DisplayLabel || r.Field, before, after: value,
    });
    return saved;
  };

  const writeField = async (r: ConflictFieldRow, col: number, value: string) => {
    const b = back();
    if (!b) return;
    setStatus('Saving…');
    try {
      let message = await setOne(b, r, col, value);
      if (isModelPathField(r.Field) && value.trim()) {
        const bounds = await refreshBoundsAfterModelEdit(matrix.Plugins[col], matrix.FormKey).catch(e => `Object bounds were not updated: ${errorText(e)}`);
        if (bounds) message = `${message} ${bounds}`;
      }
      setStatus(message);
      scans.invalidate();
      await onReload();
    } catch (e) { setStatus('Edit failed: ' + errorText(e)); }
  };

  const commitEdit = async (r: ConflictFieldRow, col: number, value = editVal) => {
    setEdit(null);
    if (readOnlyReason(r, col, matrix.Plugins[col], writable[col])) return;
    if (value === (r.Values[col] ?? '')) return;
    await writeField(r, col, value);
  };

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

  const actions = useRecordActions({
    matrix, editablePlugins, closeMenu: () => setMenu(null), setStatus, onReload, onPluginsChanged, selected: selectedRecords, selectedTypes, setErrorStr, onOpenRecord,
    onStructureChanged: formKey => undoRef.current.dropRecord(formKey),
  });
  const { copyInto, renumberFormId, compactEsl, cleanPlugin, deleteRecord } = actions;

  const dropCopy = async (r: ConflictFieldRow, from: number, to: number) => {
    const plan = planDrop(matrix, r, from, to, writable);
    if (plan.kind === 'refuse') { setNotice({ kind: 'refused', text: plan.reason }); return; }
    setNotice(null);
    if (plan.kind === 'authoring') { await actions.copyElementToPlugin(from, to, r); return; }
    const b = back();
    if (!b) return;
    setStatus('Copying…');
    const failed: string[] = [];
    for (const x of plan.rows) {
      try { await setOne(b, x, to, x.Values[from] ?? ''); }
      catch (e) { failed.push(`${x.DisplayLabel || x.Field}: ${errorText(e)}`); }
    }
    setStatus(`Copied ${plan.rows.length - failed.length} of ${plan.rows.length} value(s) into ${matrix.Plugins[to]}.`
      + (failed.length ? ` ${failed.length} failed: ${failed[0]}` : '')
      + (plan.missing ? ` ${plan.missing} value(s) skipped: ${matrix.Plugins[to]} has fewer list entries here.` : ''));
    scans.invalidate();
    await onReload();
  };

  const dropRecord = async (r: ConflictFieldRow, to: number, rec: RecordDrag) => {
    const plan = planRecordDrop(matrix, r, to, writable, rec);
    if (plan.kind === 'refuse') { setNotice({ kind: 'refused', text: plan.reason }); return; }
    setNotice(null);
    let formKey: string;
    try { formKey = await resolveRecordFormKey(rec); }
    catch (e) { setStatus('Drop failed: ' + errorText(e)); return; }
    await commitEdit(r, to, formKey);
  };

  const elementKey = async (key: Exclude<RecordHotkey, 'copy' | 'cut' | 'paste' | 'save'>, r: ConflictFieldRow, col: number, cell: HTMLElement) => {
    const b = back();
    if (!b) return;
    let acts: ElementActions;
    try { acts = JSON.parse(await b.DescribeElement(matrix.Plugins[col], matrix.FormKey, r.Field)); }
    catch (e) { setStatus('Could not read element actions: ' + errorText(e)); return; }
    const verb = { remove: 'remove', add: 'add', up: 'move up', down: 'move down' } as const;
    if (key === 'remove' && !acts.canRemove && acts.canClear) { await actions.elementAction('clear', r, col); return; }
    const ok = key === 'remove' ? acts.canRemove : key === 'add' ? acts.canAdd : key === 'up' ? acts.canMoveUp : acts.canMoveDown;
    if (!ok) { setStatus(`Cannot ${verb[key]} here: not a list entry, or ${matrix.Plugins[col]} is read-only.`); return; }
    if (key === 'add' && acts.templates.length > 1) {
      const box = cell.getBoundingClientRect();
      openMenu({ x: box.left, y: box.bottom, row: r, col });
      return;
    }
    await actions.elementAction(key, r, col, key === 'add' ? acts.templates[0] : '');
  };

  const onHotkey = (e: KeyboardEvent) => {
    const key = recordHotkey(e);
    if (!key) return;
    const cellEl = e.target instanceof Element ? e.target.closest<HTMLElement>('td[data-col]') : null;
    const jumpId = cellEl?.closest('tr')?.getAttribute('data-jump') ?? '';
    const r = jumpId.startsWith('field:') ? matrix.Rows.find(x => x.Field === jumpId.slice('field:'.length)) : undefined;
    const col = Number(cellEl?.dataset.col);
    if (key === 'save') {
      e.preventDefault();
      const own = matrix.Plugins.indexOf(plugin);
      void actions.savePlugin(r ? col : own >= 0 ? own : winnerIdx);
      return;
    }
    if (!r || !cellEl) return;
    if (key === 'copy') {
      if (window.getSelection()?.toString()) return;
      e.preventDefault();
      actions.copyText('value', r.Values[col] ?? '');
      return;
    }
    if (key === 'cut' || key === 'paste') {
      const ro = readOnlyReason(r, col, matrix.Plugins[col], writable[col]);
      if (ro) { setNotice(ro); return; }
      if (r.HasChildren) return;
      e.preventDefault();
      void (async () => {
        const clip = navigator.clipboard;
        if (key === 'cut') {
          const value = r.Values[col] ?? '';
          if (value === '') return;
          if (!clip?.writeText) { setStatus('Cut needs clipboard access: the value was left in place.'); return; }
          try { await clip.writeText(value); }
          catch (err) { setStatus(`Cut failed: the clipboard refused the value (${errorText(err)}). The value was left in place.`); return; }
          await writeField(r, col, '');
          return;
        }
        if (!clip?.readText) { setStatus('Paste needs clipboard access.'); return; }
        let text: string;
        try { text = await clip.readText(); }
        catch (err) { setStatus(`Paste failed: the clipboard could not be read (${errorText(err)}).`); return; }
        if (text) await writeField(r, col, text);
      })();
      return;
    }
    e.preventDefault();
    void elementKey(key, r, col, cellEl);
  };
  const hotkeyRef = useRef(onHotkey);
  useEffect(() => { hotkeyRef.current = onHotkey; });

  const winnerCol = winnerIdx;
  const copyWinnerAsOverride = () => {
    void (async () => {
      const picked = await askForTarget({
        title: 'Copy as override',
        description: `Copies ${matrix.EditorID || matrix.FormKey} from ${matrix.Plugins[winnerCol]} into the plugin you choose, as an override.`,
        confirmLabel: 'Copy',
        defaultTarget: editablePlugins[0] ?? '',
      });
      if (picked) await copyInto(winnerCol, picked.target);
    })();
  };
  const headerActions = useMemo(() => buildActions({
    copyAsOverride: copyWinnerAsOverride,
    changeFormId: () => void renumberFormId(winnerCol),
    compactToEsl: () => void compactEsl(winnerCol),
    cleanUdr: () => void cleanPlugin(winnerCol),
    deleteRecord: () => void deleteRecord(winnerCol),
  }), [matrix.FormKey, matrix.Winner, editablePlugins]);

  const renderEditor = (r: ConflictFieldRow, ci: number) => {
    if (r.Presentation) {
      return <ScalarEditor presentation={r.Presentation} value={editVal} onValue={setEditVal}
        onCommit={v => commitEdit(r, ci, v)} onCancel={() => setEdit(null)} />;
    }
    if (r.EditKind === 'Bool' || (r.EditKind === 'Enum' && r.EnumOptions && r.EnumOptions.length > 0)) {
      const options = r.EditKind === 'Bool' ? ['True', 'False'] : r.EnumOptions!;
      return (
        <select className="rv-edit-input" autoFocus value={editVal}
          onChange={e => commitEdit(r, ci, e.target.value)} onBlur={() => setEdit(null)}>
          {options.map(o => <option key={o} value={o}>{o}</option>)}
        </select>
      );
    }
    return (
      <input className="rv-edit-input" autoFocus value={editVal}
        onChange={e => setEditVal(e.target.value)}
        onBlur={() => commitEdit(r, ci)}
        onKeyDown={e => {
          if (e.key === 'Enter') { e.preventDefault(); commitEdit(r, ci); }
          if (e.key === 'Escape') { e.preventDefault(); setEdit(null); }
        }} />
    );
  };

  const ctx: GridCtx = {
    matrix, visibleCols, winnerIdx, writable, label, renderEditor, startEdit, rowKey, isCollapsed, toggle,
    isEditing: (r, ci) => !!edit && edit.field === r.Field && edit.col === ci,
    openMenu: (e, r, col) => { e.preventDefault(); e.stopPropagation(); openMenu({ x: e.clientX, y: e.clientY, row: r, col }); },
    writeField: (r, col, value) => void writeField(r, col, value),
    dropCopy: (r, from, to) => void dropCopy(r, from, to),
    dropRecord: (r, to, rec) => void dropRecord(r, to, rec),
    flashSeq: r => flashing(r) ? flashKey.seq : undefined,
  };

  const modalOpen = picker !== null || conditions !== null || menu !== null;
  useEffect(() => {
    if (!paneActive || modalOpen) return;
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.defaultPrevented || isEditableTarget(e.target) || document.querySelector('[role="dialog"]')) return;
      const inside = e.target === document.body || (e.target instanceof Node && rootRef.current?.contains(e.target));
      if (!inside) return;
      const kind = undoRedoKey(e);
      if (!kind) { hotkeyRef.current(e); return; }
      e.preventDefault();
      if (kind === 'undo') undoRef.current.undo();
      else undoRef.current.redo();
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [paneActive, modalOpen]);
  const stackTip = (verb: string, entry: RecordUndo['undoEntry'], empty: string) => {
    if (!entry) return empty;
    const elsewhere = entry.scope && entry.scope.formKey !== matrix.FormKey ? ` (${entry.scope.formKey} in ${entry.scope.plugin})` : '';
    return `${verb}: ${entry.label}${elsewhere}`;
  };

  const conflictCount = conflictLeafRows.length;
  const badge = LEVEL_BADGES[matrix.Level];

  return (
    <div className="rv-container" ref={rootRef}>
      <div className="rv-tab-bar">
        <TabBtn id="grid" current={recordTab} set={setRecordTab}>Diff View</TabBtn>
        <TabBtn id="fields" current={recordTab} set={setRecordTab} count={viewRows.length}>Fields</TabBtn>
        <TabBtn id="conflicts" current={recordTab} set={setRecordTab} count={conflictCount}>Conflicts</TabBtn>
        <TabBtn id="references" current={recordTab} set={setRecordTab} count={scans.refBy?.length}>
          <Link2 size={12} /> References
        </TabBtn>
        <TabBtn id="history" current={recordTab} set={setRecordTab}><Clock size={12} /> History</TabBtn>
        <TabBtn id="dependencies" current={recordTab} set={setRecordTab}><Network size={12} /> Deps</TabBtn>
        {TYPED_RECORD_TYPES.includes(matrix.Type) && <TabBtn id="typed" current={recordTab} set={setRecordTab}>Typed Fields</TabBtn>}
        <span className="rv-bar-spacer" />
        {recordTab === 'grid' && (
          <>
            <div className="rv-filter">
              <Search size={12} />
              <input aria-label="Filter fields" value={filter} onChange={e => setFilter(e.target.value)} placeholder="Filter fields..." />
            </div>
            <button className={`rv-toggle-btn ${grouped && !rawView ? 'on' : ''}`} aria-pressed={grouped} disabled={rawView}
              onClick={() => setGrouped(v => !v)} title="Group fields into sections">Grouped</button>
            <button className={`rv-toggle-btn ${hideEmpty && !rawView ? 'on' : ''}`} aria-pressed={hideEmpty} disabled={rawView}
              onClick={() => setHideEmpty(v => !v)} title="Hide rows that are empty, 0 or none in every plugin">
              Hide empty ({emptyCount})
            </button>
            <button className={`rv-toggle-btn ${onlyDiffing ? 'on' : ''}`} aria-pressed={onlyDiffing} onClick={() => setOnlyDiffing(v => !v)}>
              <EyeOff size={12} /> Only conflicts
            </button>
          </>
        )}
        <button className="rv-toggle-btn" aria-label="Undo" disabled={!undo.canUndo}
          title={stackTip('Undo', undo.undoEntry, 'Nothing to undo')} onClick={() => undo.undo()}><Undo2 size={12} /></button>
        <button className="rv-toggle-btn" aria-label="Redo" disabled={!undo.canRedo}
          title={stackTip('Redo', undo.redoEntry, 'Nothing to redo')} onClick={() => undo.redo()}><Redo2 size={12} /></button>
        <ActionsMenu actions={headerActions} />
      </div>

      <WorkspaceHeader
        matrix={matrix}
        anchors={anchors}
        onAnchorsChange={setAnchors}
        compareOnly={compareOnly}
        onCompareOnlyChange={setCompareOnly}
        showCompare={recordTab === 'conflicts'}
        actions={[]}
        onOpenRecord={(fk, pl) => onOpenRecord?.(fk, pl)}
      />

      {recordTab === 'grid' && (
        <>
          <div className="rv-toolbar">
            <button className={`rv-toggle-btn ${rawView ? 'on' : ''}`} aria-pressed={rawView} onClick={() => setRawView(v => !v)}>
              Raw / Advanced
            </button>
            <span className="rv-tb-label">by value</span>
            <div className="rv-filter">
              <input value={valueFilter} onChange={e => setValueFilter(e.target.value)} placeholder="any value…" />
            </div>
            <select className="rv-status-filter" value={severityFilter}
              onChange={e => setSeverityFilter(e.target.value as SeverityFilter)} title="Filter rows by conflict severity">
              <option value="all">All rows</option>
              <option value="override">Conflicts (override+)</option>
              <option value="conflict">Real conflicts (conflict+)</option>
              <option value="critical">Critical only</option>
            </select>
            <select className="rv-status-filter" value={columnWidthMode}
              onChange={e => changeColumnWidthMode(e.target.value as ColumnWidthMode)} title="How plugin columns share the available width">
              <option value="standard">Column width: Standard</option>
              <option value="fitAll">Column width: Fit All</option>
              <option value="fitText">Column width: Fit Text</option>
              <option value="fitSmart">Column width: Fit Smart</option>
            </select>
            {badge && <span className={`rv-lvl-badge ${badge.cls}`}>{badge.label}</span>}
            <span className="rv-tb-src" title={`Opened from ${plugin}`}>{plugin}</span>
            <button className="rv-legend-btn" onClick={() => setLegendOpen(o => !o)} title="What the colours mean">
              <HelpCircle size={12} /> Legend
            </button>
            {legendOpen && (
              <div className="rv-legend">
                <h4>Row: record state</h4>
                {LEGEND_ROWS.map(l => (
                  <div key={l.cls} className="rv-legend-row">
                    <span className={`rv-legend-swatch ${l.cls}`} />
                    <span>{l.label}</span>
                  </div>
                ))}
                <h4>Value: per plugin</h4>
                {LEGEND_CELLS.map(l => (
                  <div key={l.cls} className="rv-legend-row">
                    <span className="rv-legend-swatch" />
                    <span className={l.cls}>{l.label}</span>
                  </div>
                ))}
              </div>
            )}
          </div>
          <div className="rv-grid-scroll" ref={gridRef}>
            <RecordModelPreview matrix={matrix} col={winnerIdx} />
            <RecordGrid ctx={ctx} items={items} widthMode={columnWidthMode} expandable={rows.some(r => r.HasChildren)}
              onToggleSection={(id, open) => setSectionOpen(prev => ({ ...prev, [id]: open }))} />
            <details className="rv-dest-section" onToggle={e => setFlagsOpen(e.currentTarget.open)}>
              <summary className="rv-dest-summary">Record Header Flags</summary>
              {flagsOpen && (
                <RecordFlagsPanel
                  key={matrix.FormKey}
                  formKey={matrix.FormKey}
                  plugins={matrix.Plugins}
                  initialPlugin={plugin}
                  editablePlugins={editablePlugins}
                  onChanged={async () => { undo.dropRecord(matrix.FormKey); await onReload(); }}
                />
              )}
            </details>
            {DESTRUCTIBLE_RECORD_TYPES.has(matrix.Type) && (
              <details className="rv-dest-section" onToggle={e => setDestOpen(e.currentTarget.open)}>
                <summary className="rv-dest-summary">Destruction Stages (DEST)</summary>
                {destOpen && (
                  <DestructiblePanel
                    embedded
                    pluginName={plugin}
                    initialFormId={matrix.FormKey}
                    onChanged={() => { void onReload(); }}
                  />
                )}
              </details>
            )}
          </div>
        </>
      )}

      {recordTab === 'conflicts' && (
        <ConflictsView
          matrix={matrix}
          rows={conflictLeafRows}
          layout={conflictLayout}
          onLayoutChange={changeLayout}
          anchors={anchors}
          matrixView={<ConflictGroupsTable ctx={ctx} groups={conflictGroups} collapsed={collapsedGroups}
            onToggle={gi => setCollapsedGroups(prev => ({ ...prev, [gi]: !prev[gi] }))} />}
        />
      )}

      {recordTab === 'references' && <ReferencesTab refBy={scans.refBy} error={scans.errors.refBy} onOpenRecord={onOpenRecord} />}
      {recordTab === 'fields' && <FieldsTab rows={viewRows} winnerIdx={winnerIdx} label={label} />}
      {recordTab === 'history' && <HistoryTab history={scans.history} error={scans.errors.history} />}
      {recordTab === 'dependencies' && <DepsTab deps={scans.deps} error={scans.errors.deps} onOpenRecord={onOpenRecord} />}
      {recordTab === 'typed' && <TypedRecordPanel matrix={matrix} plugin={plugin} onChanged={async () => { undo.dropRecord(matrix.FormKey); await onReload(); }} />}

      {notice && (
        <div className="rv-notice" role="alert">
          <Lock size={12} />
          <span className="rv-notice-text">{notice.text}</span>
          {notice.kind === 'plugin' && (
            <button className="rv-notice-action" onClick={() => { setNotice(null); copyWinnerAsOverride(); }}>
              Copy as override into patch
            </button>
          )}
          <button className="rv-notice-close" aria-label="Dismiss" onClick={() => setNotice(null)}><X size={12} /></button>
        </div>
      )}

      <RecordStatusBar
        formKey={matrix.FormKey}
        problems={scans.problems}
        problemsError={scans.errors.problems}
        blanks={blankRows.length}
        conflicts={conflictCount}
        hiddenEmpty={recordTab === 'grid' ? hiddenEmpty : 0}
        status={status}
        onBlankClick={() => blankRows[0] && jumpToRecordTarget(`field:${blankRows[0].Field}`)}
      />

      {menu && (
        <RecordContextMenu menu={menu} matrix={matrix} elementActions={elementActions} actions={actions}
          onEdit={startEdit}
          onEditConditions={(plugin, path) => {
            setMenu(null);
            setConditions({ plugin, path, label: matrix.EditorID || matrix.FormKey });
          }}
          onShowTab={tab => { setMenu(null); setRecordTab(tab); }} />
      )}

      {picker && (
        <RecordPicker
          title={picker.row.DisplayLabel}
          refType={picker.row.RefType}
          refTypes={picker.row.RefTypes}
          onPick={fk => { const p = picker; setPicker(null); commitEdit(p.row, p.col, fk); }}
          onClose={() => setPicker(null)}
        />
      )}

      {conditions && (
        <ConditionsEditor
          plugin={conditions.plugin}
          record={matrix.FormKey}
          path={conditions.path}
          label={conditions.label}
          onClose={() => setConditions(null)}
          onSaved={async msg => { setStatus(msg); undo.dropRecord(matrix.FormKey); scans.invalidate(); await onReload(); }}
        />
      )}
    </div>
  );
}
