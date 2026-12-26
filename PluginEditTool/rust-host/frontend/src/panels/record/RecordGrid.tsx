import { Fragment, useState, type DragEvent, type MouseEvent, type ReactNode } from 'react';
import { ArrowLeft, ArrowRight, ChevronDown, ChevronRight, Crown, Lock, RotateCcw } from 'lucide-react';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { FlagPills, ScalarText } from './ScalarEditor';
import { f2Edit } from './recordActions';
import { resolveStatus } from './recordStatus';
import { canDropOn, canDropRecordOn, draggedCell, draggedRecord, endCellDrag, endRecordDrag, startCellDrag, type RecordDrag } from './recordDragDrop';
import { blankOverride, readOnlyReason, type ConflictGroup, type Section } from './recordFieldGroups';

export interface GridCtx {
  matrix: ConflictMatrix;
  visibleCols: number[];
  winnerIdx: number;
  writable: boolean[];
  label: (r: ConflictFieldRow) => string;
  isEditing: (r: ConflictFieldRow, col: number) => boolean;
  renderEditor: (r: ConflictFieldRow, col: number) => ReactNode;
  startEdit: (r: ConflictFieldRow, col: number) => void;
  openMenu: (e: MouseEvent, r: ConflictFieldRow, col: number) => void;
  writeField: (r: ConflictFieldRow, col: number, value: string) => void;
  dropCopy?: (r: ConflictFieldRow, from: number, to: number) => void;
  dropRecord?: (r: ConflictFieldRow, to: number, rec: RecordDrag) => void;
  flashSeq: (r: ConflictFieldRow) => number | undefined;
  rowKey: (r: ConflictFieldRow, i: number) => string | number;
  isCollapsed: (r: ConflictFieldRow) => boolean;
  toggle: (r: ConflictFieldRow) => void;
}

export type GridItem =
  | { kind: 'row'; row: ConflictFieldRow }
  | { kind: 'section'; section: Section; open: boolean; summary: boolean };

const plural = (n: number, word: string) => `${n} ${word}${n === 1 ? '' : 's'}`;

function HeaderRow({ ctx, propLabel, gutter }: { ctx: GridCtx; propLabel: string; gutter: boolean }) {
  const { matrix, visibleCols, winnerIdx, writable } = ctx;
  const multi = matrix.Plugins.length > 1;
  return (
    <tr>
      <th className="rv-prop-col rv-sticky">{propLabel}</th>
      {visibleCols.map((ci, k) => {
        const p = matrix.Plugins[ci];
        return (
          <Fragment key={p + ci}>
            {gutter && k > 0 && <th className="rv-gutter" aria-label="Merge" />}
            <th className={ci === winnerIdx && multi ? 'rv-winner-col' : ''} title={writable[ci] ? p : `${p} is read-only`}>
              {!writable[ci] && <Lock size={10} className="rv-col-lock" />}
              <span className="rv-col-name">{p}</span>
              {ci === 0 && multi && <span className="rv-base-badge">Base</span>}
              {matrix.HiddenByModGroup?.[ci] && <span className="rv-base-badge" title="An active ModGroup marks this plugin's change as intentional, so it is left out of the conflict comparison">ModGroup</span>}
              {ci === winnerIdx && multi && <span className="rv-winner-badge">WINNER</span>}
            </th>
          </Fragment>
        );
      })}
    </tr>
  );
}

interface CellState { st: ReturnType<typeof resolveStatus>; editing: boolean; ro: ReturnType<typeof readOnlyReason>; blank: ReturnType<typeof blankOverride>; }

function cellClass({ st, editing, ro, blank }: CellState, clickable: boolean, over: boolean): string {
  const cls = ['rv-cell', `rv-c-${blank ? 'blank' : st}`, editing ? 'rv-editing' : '', ro ? 'rv-ro' : '', clickable ? 'rv-clickable' : '', over ? 'rv-drop-over' : ''];
  return cls.filter(Boolean).join(' ');
}

function cellDragProps(ctx: GridCtx, r: ConflictFieldRow, ci: number, draggable: boolean, setOver: (over: boolean) => void) {
  const accepts = () => !!ctx.dropCopy && canDropOn(r.Field, ci);
  const acceptsRecord = () => !!ctx.dropRecord && canDropRecordOn(r);
  return {
    draggable: draggable || undefined,
    onDragStart: draggable ? (e: DragEvent) => {
      startCellDrag({ field: r.Field, col: ci });
      e.dataTransfer?.setData('text/plain', r.Values[ci] ?? '');
      if (e.dataTransfer) e.dataTransfer.effectAllowed = 'copy';
    } : undefined,
    onDragEnd: endCellDrag,
    onDragOver: (e: DragEvent) => {
      if (accepts()) { e.preventDefault(); setOver(true); }
      else if (acceptsRecord()) { e.preventDefault(); if (e.dataTransfer) e.dataTransfer.dropEffect = 'link'; setOver(true); }
    },
    onDragLeave: () => setOver(false),
    onDrop: (e: DragEvent) => {
      setOver(false);
      if (acceptsRecord()) {
        e.preventDefault();
        const rec = draggedRecord()!;
        endRecordDrag();
        ctx.dropRecord!(r, ci, rec);
        return;
      }
      if (!accepts()) return;
      e.preventDefault();
      const from = draggedCell()!.col;
      endCellDrag();
      ctx.dropCopy!(r, from, ci);
    },
  };
}

function CellContent({ ctx, r, ci, state }: { ctx: GridCtx; r: ConflictFieldRow; ci: number; state: CellState }) {
  const { matrix } = ctx;
  const { st, editing, ro, blank } = state;
  const flags = r.Presentation?.kind === 'flags' ? r.Presentation : null;
  return (
    <>
      {st === 'win' && !blank && <Crown size={10} className="rv-win-icon" />}
      {ro && !editing && <Lock size={9} className="rv-lock" aria-hidden />}
      {editing ? ctx.renderEditor(r, ci)
        : blank ? (
          <span className="rv-blank">
            <span className="rv-blank-label">Cleared (Blank Override)</span>
            {!ro && (
              <button
                className="rv-restore"
                title={`Restore "${blank.value}" from ${matrix.Plugins[blank.col]}`}
                onClick={e => { e.stopPropagation(); ctx.writeField(r, ci, blank.value); }}
                onDoubleClick={e => e.stopPropagation()}
              >
                <RotateCcw size={10} /> Restore
              </button>
            )}
          </span>
        )
        : flags ? <FlagPills raw={r.Values[ci] ?? ''} names={flags.names} />
        : <ScalarText raw={r.Values[ci]} presentation={r.Presentation} />}
    </>
  );
}

function ValueCell({ ctx, r, ci }: { ctx: GridCtx; r: ConflictFieldRow; ci: number }) {
  const { matrix } = ctx;
  const st = resolveStatus(r, ci);
  const editing = ctx.isEditing(r, ci);
  const ro = r.HasChildren ? null : readOnlyReason(r, ci, matrix.Plugins[ci], ctx.writable[ci]);
  const blank = ci === ctx.winnerIdx ? blankOverride(r, ci) : null;
  const flags = r.Presentation?.kind === 'flags' ? r.Presentation : null;
  const [over, setOver] = useState(false);
  const draggable = !!ctx.dropCopy && !editing && !blank && (r.HasChildren || (r.Values[ci] ?? '') !== '');
  const state = { st, editing, ro, blank };
  return (
    <td
      className={cellClass(state, !!flags && !ro, over)}
      data-col={ci}
      title={ro?.text}
      {...cellDragProps(ctx, r, ci, draggable, setOver)}
      onClick={flags && !ro && !editing ? () => ctx.startEdit(r, ci) : undefined}
      onDoubleClick={() => !r.HasChildren && !editing && ctx.startEdit(r, ci)} {...f2Edit(() => ctx.startEdit(r, ci))}
      onContextMenu={e => ctx.openMenu(e, r, ci)}
    >
      <CellContent ctx={ctx} r={r} ci={ci} state={state} />
    </td>
  );
}

function GutterCell({ ctx, r, a, b }: { ctx: GridCtx; r: ConflictFieldRow; a: number; b: number }) {
  const va = r.Values[a] ?? '';
  const vb = r.Values[b] ?? '';
  if (r.HasChildren || r.Group === 'Raw' || va === vb) return <td className="rv-gutter" />;
  const [pa, pb] = [ctx.matrix.Plugins[a], ctx.matrix.Plugins[b]];
  const why = (from: string, to: number, toPlugin: string) => {
    if (!from) return 'Nothing to copy: the source value is empty.';
    if (from.startsWith('<opaque')) return 'Opaque values cannot be copied.';
    return readOnlyReason(r, to, toPlugin, ctx.writable[to])?.text;
  };
  const left = why(vb, a, pa);
  const right = why(va, b, pb);
  return (
    <td className="rv-gutter">
      <span className="rv-gutter-btns">
        <button aria-label={`Copy ${pb} value into ${pa}`} title={left ?? `Copy "${vb}" into ${pa}`} disabled={!!left}
          onClick={() => ctx.writeField(r, a, vb)}><ArrowLeft size={10} /></button>
        <button aria-label={`Copy ${pa} value into ${pb}`} title={right ?? `Copy "${va}" into ${pb}`} disabled={!!right}
          onClick={() => ctx.writeField(r, b, va)}><ArrowRight size={10} /></button>
      </span>
    </td>
  );
}

function FieldRow({ ctx, r, gutter, expandable }: {
  ctx: GridCtx; r: ConflictFieldRow; gutter: boolean; expandable: boolean;
}) {
  const seq = ctx.flashSeq(r);
  const flash = seq !== undefined;
  const winner = ctx.winnerIdx;
  const menu = (e: MouseEvent, col: number) => ctx.openMenu(e, r, col);
  return (
    <tr data-jump={`field:${r.Field}`} data-flash-seq={seq}
      className={[`rv-s-${r.Severity ?? 'none'}`, r.Differs ? 'rv-diff' : '', flash ? 'rv-row-flash' : ''].filter(Boolean).join(' ')}>
      <td
        className={`rv-prop-col rv-sticky ${r.HasChildren ? 'rv-expandable' : ''}`}
        title={r.Field}
        data-col={winner}
        onDoubleClick={() => r.HasChildren && ctx.toggle(r)} {...f2Edit(() => ctx.startEdit(r, winner))}
        onContextMenu={e => menu(e, winner)}
      >
        <span className="rv-prop-inner" style={{ paddingLeft: r.Level * 14 }}>
          {expandable && (r.HasChildren ? (
            <span className="rv-expand" onClick={e => { e.stopPropagation(); ctx.toggle(r); }}>
              {ctx.isCollapsed(r) ? <ChevronRight size={12} /> : <ChevronDown size={12} />}
            </span>
          ) : <span className="rv-expand-spacer" />)}
          {ctx.label(r)}
        </span>
      </td>
      {ctx.visibleCols.map((ci, k) => (
        <Fragment key={ci}>
          {gutter && k > 0 && <GutterCell ctx={ctx} r={r} a={ctx.visibleCols[k - 1]} b={ci} />}
          <ValueCell ctx={ctx} r={r} ci={ci} />
        </Fragment>
      ))}
    </tr>
  );
}

function SectionRow({ section: s, open, summary, colSpan, onToggle, rowClass = 'rv-section-row', sev = 'conflict' }: {
  section: { id?: string; label: string; rows: ConflictFieldRow[]; conflicts: number };
  open: boolean; summary: boolean; colSpan: number; onToggle: () => void; rowClass?: string; sev?: string;
}) {
  return (
    <tr className={rowClass} data-jump={s.id ? `section:${s.id}` : undefined} onClick={onToggle}>
      <td className="rv-section" colSpan={colSpan}>
        <button type="button" className="rv-section-inner" aria-expanded={open}>
          {open ? <ChevronDown size={12} /> : <ChevronRight size={12} />}
          <span className="rv-section-name">
            {summary && !open ? `${s.label} (${s.rows.length} fields · all 0)` : s.label}
          </span>
          {!(summary && !open) && s.id && <span className="rv-sep-badge">{plural(s.rows.length, 'field')}</span>}
          {s.conflicts > 0 && <span className={`rv-sep-badge rv-cg-sev-badge-${sev}`}>{plural(s.conflicts, 'conflict')}</span>}
        </button>
      </td>
    </tr>
  );
}

export function RecordGrid({ ctx, items, widthMode, onToggleSection, expandable }: {
  ctx: GridCtx; items: GridItem[]; widthMode: string; onToggleSection: (id: string, open: boolean) => void;
  expandable: boolean;
}) {
  const gutter = ctx.visibleCols.length > 1;
  const colSpan = 1 + ctx.visibleCols.length + (gutter ? ctx.visibleCols.length - 1 : 0);
  return (
    <table
      className={`rv-grid rv-cw-${widthMode}`}
      style={widthMode === 'standard' ? { minWidth: 320 + ctx.visibleCols.length * 240 } : undefined}
    >
      <thead><HeaderRow ctx={ctx} propLabel="Record Property" gutter={gutter} /></thead>
      <tbody>
        {items.length === 0 ? (
          <tr><td className="rv-empty" colSpan={colSpan}>No fields match.</td></tr>
        ) : items.map((it, i) => it.kind === 'section' ? (
          <SectionRow key={`section:${it.section.id}`} section={it.section} open={it.open} summary={it.summary}
            colSpan={colSpan} onToggle={() => onToggleSection(it.section.id, !it.open)} />
        ) : (
          <FieldRow key={ctx.rowKey(it.row, i)} ctx={ctx} r={it.row} gutter={gutter} expandable={expandable} />
        ))}
      </tbody>
    </table>
  );
}

export function ConflictGroupsTable({ ctx, groups, collapsed, onToggle }: {
  ctx: GridCtx; groups: ConflictGroup[]; collapsed: Record<number, boolean>; onToggle: (gi: number) => void;
}) {
  const colSpan = ctx.visibleCols.length + 1;
  return (
    <div className="rv-conflicts-tab">
      <div className="rv-conflict-groups">
        <table className="rv-grid rv-cg-table" style={{ minWidth: 280 + ctx.visibleCols.length * 200 }}>
          <thead><HeaderRow ctx={ctx} propLabel="Field" gutter={false} /></thead>
          <tbody>
            {groups.map((g, gi) => (
              <Fragment key={gi}>
                <SectionRow section={g} open={!collapsed[gi]} summary={false} colSpan={colSpan}
                  rowClass={`rv-cg-sep rv-cg-sep-sev-${g.severity}`} sev={g.severity} onToggle={() => onToggle(gi)} />
                {!collapsed[gi] && g.rows.map((r, ri) => (
                  <FieldRow key={ctx.rowKey(r, ri)} ctx={ctx} r={r} gutter={false} expandable={false} />
                ))}
              </Fragment>
            ))}
          </tbody>
        </table>
      </div>
    </div>
  );
}
