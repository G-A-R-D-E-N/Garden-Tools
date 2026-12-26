import { useMemo, useState } from 'react';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import type { GridItem } from './RecordViewWorkspace';
import {
  blankOverride, buildSections, conflictGroupsOf, defaultExpanded, isAuthoring, isGenuineConflict,
  isRowEmpty, pluginWritable, prettyLabel, SEVERITY_SETS, winnerIndex,
  type SeverityFilter,
} from './RecordViewModel';

export function useRecordFilters() {
  const [filter, setFilter] = useState('');
  const [valueFilter, setValueFilter] = useState('');
  const [onlyDiffing, setOnlyDiffing] = useState(false);
  const [rawView, setRawView] = useState(false);
  const [grouped, setGrouped] = useState(true);
  const [hideEmpty, setHideEmpty] = useState(true);
  const [sectionOpen, setSectionOpen] = useState<Record<string, boolean>>({});
  const [severityFilter, setSeverityFilter] = useState<SeverityFilter>('all');
  const [ov, setOv] = useState<Record<string, boolean>>({});
  return {
    filter, setFilter, valueFilter, setValueFilter, onlyDiffing, setOnlyDiffing, rawView, setRawView,
    grouped, setGrouped, hideEmpty, setHideEmpty, sectionOpen, setSectionOpen,
    severityFilter, setSeverityFilter, ov, setOv,
  };
}

export type RecordFilters = ReturnType<typeof useRecordFilters>;

const isRowCollapsed = (r: ConflictFieldRow, ov: Record<string, boolean>) => !(r.Field in ov ? ov[r.Field] : defaultExpanded(r));

function matchesFilters(r: ConflictFieldRow, f: string, vf: string, onlyDiffing: boolean, severityFilter: SeverityFilter) {
  if (onlyDiffing && !r.Differs) return false;
  if (f && !`${prettyLabel(r.DisplayLabel || r.Field)} ${r.DisplayLabel || r.Field}`.toLowerCase().includes(f)) return false;
  if (vf && !r.Values.some(v => v.toLowerCase().includes(vf))) return false;
  if (severityFilter !== 'all' && !SEVERITY_SETS[severityFilter].has(r.Severity ?? 'none')) return false;
  return true;
}

function groupedItems(rows: ConflictFieldRow[], hideActive: boolean, sectionOpen: Record<string, boolean>) {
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
}

function useMatchedRows(matrix: ConflictMatrix, { filter, valueFilter, rawView, onlyDiffing, severityFilter }: RecordFilters) {
  const f = filter.trim().toLowerCase();
  const vf = valueFilter.trim().toLowerCase();
  const filtering = f.length > 0 || vf.length > 0;

  const viewRows = useMemo(() => matrix.Rows.filter(r =>
    rawView ? r.Group === 'Raw' || isAuthoring(r) : r.Group !== 'Raw'), [matrix.Rows, rawView]);

  const matched = useMemo(() => viewRows.filter(r => matchesFilters(r, f, vf, onlyDiffing, severityFilter)),
    [viewRows, f, vf, onlyDiffing, severityFilter]);

  return { viewRows, matched, filtering };
}

function useUncollapsedRows(matched: ConflictFieldRow[], ov: Record<string, boolean>, filtering: boolean) {
  return useMemo(() => {
    if (filtering) return matched;
    const out: ConflictFieldRow[] = [];
    const collapsedLevels: number[] = [];
    for (const r of matched) {
      while (collapsedLevels.length && collapsedLevels[collapsedLevels.length - 1] >= r.Level) collapsedLevels.pop();
      if (collapsedLevels.length > 0) continue;
      out.push(r);
      if (r.HasChildren && isRowCollapsed(r, ov)) collapsedLevels.push(r.Level);
    }
    return out;
  }, [matched, ov, filtering]);
}

export function useRecordRows(matrix: ConflictMatrix, filters: RecordFilters) {
  const { rawView, grouped, hideEmpty, sectionOpen, ov, setOv } = filters;
  const { viewRows, matched, filtering } = useMatchedRows(matrix, filters);
  const rows = useUncollapsedRows(matched, ov, filtering);

  const isCollapsed = (r: ConflictFieldRow) => isRowCollapsed(r, ov);
  const toggle = (r: ConflictFieldRow) =>
    setOv(prev => ({ ...prev, [r.Field]: r.Field in prev ? !prev[r.Field] : !defaultExpanded(r) }));
  const label = (r: ConflictFieldRow) => rawView ? (r.DisplayLabel || r.Field) : prettyLabel(r.DisplayLabel || r.Field);

  const hideActive = !rawView && hideEmpty && !filtering;
  const emptyCount = useMemo(() => rawView ? 0 : viewRows.filter(r => !(grouped && isAuthoring(r)) && isRowEmpty(r)).length,
    [viewRows, rawView, grouped]);

  const { items, hiddenEmpty } = useMemo(() => {
    if (rawView || !grouped) {
      const kept = hideActive ? rows.filter(r => !isRowEmpty(r)) : rows;
      return { items: kept.map((row): GridItem => ({ kind: 'row', row })), hiddenEmpty: rows.length - kept.length };
    }
    return groupedItems(rows, hideActive, sectionOpen);
  }, [rows, rawView, grouped, hideActive, sectionOpen]);

  return { viewRows, rows, items, hiddenEmpty, emptyCount, label, isCollapsed, toggle };
}

export function useConflictSummary(matrix: ConflictMatrix) {
  const winnerIdx = useMemo(() => winnerIndex(matrix.Plugins, matrix.Winner), [matrix]);
  const writable = useMemo(() => matrix.Plugins.map((_, i) => pluginWritable(matrix.Rows, i)), [matrix]);
  const decodedRows = useMemo(() => matrix.Rows.filter(r => r.Group !== 'Raw'), [matrix.Rows]);
  const conflictLeafRows = useMemo(() => decodedRows.filter(isGenuineConflict), [decodedRows]);
  const conflictGroups = useMemo(() => conflictGroupsOf(decodedRows), [decodedRows]);
  const blankRows = useMemo(
    () => decodedRows.filter(r => blankOverride(r, winnerIdx)), [decodedRows, winnerIdx]);
  return { winnerIdx, writable, conflictLeafRows, conflictGroups, blankRows };
}
