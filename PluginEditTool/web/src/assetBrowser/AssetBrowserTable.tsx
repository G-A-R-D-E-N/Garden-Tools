import { useEffect, useRef, useState, type CSSProperties, type DragEvent as ReactDragEvent,
  type KeyboardEvent as ReactKeyboardEvent, type MouseEvent as ReactMouseEvent, type PointerEvent as ReactPointerEvent } from 'react';
import type { BaseObjectItem, BaseObjectSort, SortDir } from './placement/baseObjects';
import { BROWSER_COLUMNS, clampWidth, type BrowserColumn, type ColumnPrefs } from './browserPrefs';
import ListEmptyState from './drawer/ListEmptyState';
import { COLUMN_LABELS, HEADER_HEIGHT, ROW_HEIGHT } from './tableModel';

const OVERSCAN = 8;
const FALLBACK_HEIGHT = 480;

const SORT_LABELS: Record<BrowserColumn, string> = {
  editorId: 'Sort by editor ID',
  hexId: 'Sort by form ID',
  name: 'Sort by name',
  type: 'Sort by type',
  modelPath: 'Sort by model path',
  plugin: 'Sort by plugin',
};

export interface AssetBrowserTableProps {
  items: BaseObjectItem[];
  total: number;
  loading: boolean;
  failed?: boolean;
  columns: ColumnPrefs;
  sortBy: BaseObjectSort;
  sortDir: SortDir;
  selectedKeys: ReadonlySet<string>;
  activeKey: string | null;
  onSort: (column: BaseObjectSort) => void;
  onResize: (column: BrowserColumn, width: number) => void;
  onRowClick: (item: BaseObjectItem, e: ReactMouseEvent<HTMLDivElement>) => void;
  onRowContext: (item: BaseObjectItem, e: ReactMouseEvent<HTMLDivElement>) => void;
  onRowDragStart: (item: BaseObjectItem, e: ReactDragEvent<HTMLDivElement>) => void;
  onRowDragEnd: (e: ReactDragEvent<HTMLDivElement>) => void;
  onKeyDown: (e: ReactKeyboardEvent<HTMLDivElement>) => void;
}

export default function AssetBrowserTable(props: AssetBrowserTableProps) {
  const resizeCleanup = useRef<(() => void) | null>(null);
  useEffect(() => () => { resizeCleanup.current?.(); }, []);
  const { items, total, loading, failed = false, columns, sortBy, sortDir, selectedKeys, activeKey } = props;
  const wrapRef = useRef<HTMLDivElement>(null);
  const [scroll, setScroll] = useState({ top: 0, height: FALLBACK_HEIGHT });
  const visible = BROWSER_COLUMNS.filter(column => columns[column].visible);
  const template = visible.map(column => `${columns[column].width}px`).join(' ');
  const rowStyle = (extra: CSSProperties): CSSProperties => ({ gridTemplateColumns: template, ...extra });

  useEffect(() => {
    const wrap = wrapRef.current;
    if (!wrap || activeKey === null) return;
    const index = items.findIndex(item => item.formKey === activeKey);
    if (index < 0) return;
    const top = HEADER_HEIGHT + index * ROW_HEIGHT;
    if (top < wrap.scrollTop + HEADER_HEIGHT) wrap.scrollTop = top - HEADER_HEIGHT;
    else if (top + ROW_HEIGHT > wrap.scrollTop + wrap.clientHeight) wrap.scrollTop = top + ROW_HEIGHT - wrap.clientHeight;
  }, [activeKey, items]);

  const onScroll = () => {
    const wrap = wrapRef.current;
    if (!wrap) return;
    setScroll({ top: wrap.scrollTop, height: wrap.clientHeight || FALLBACK_HEIGHT });
  };

  const first = Math.max(0, Math.floor(Math.max(0, scroll.top - HEADER_HEIGHT) / ROW_HEIGHT) - OVERSCAN);
  const last = Math.min(items.length, Math.ceil((scroll.top + scroll.height) / ROW_HEIGHT) + OVERSCAN);
  const rendered = items.slice(first, Math.max(first, last));

  const startResize = (column: BrowserColumn, e: ReactPointerEvent<HTMLSpanElement>) => {
    e.preventDefault();
    resizeCleanup.current?.();
    const startX = e.clientX;
    const startWidth = columns[column].width;
    const move = (ev: PointerEvent) => props.onResize(column, clampWidth(startWidth + ev.clientX - startX));
    const up = () => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', up);
      window.removeEventListener('pointercancel', up);
      resizeCleanup.current = null;
    };
    resizeCleanup.current = up;
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', up);
    window.addEventListener('pointercancel', up);
  };

  return (
    <div
      ref={wrapRef}
      role="grid"
      aria-rowcount={total}
      aria-busy={loading}
      aria-label="Base objects"
      tabIndex={0}
      className="ab-table"
      onScroll={onScroll}
      onKeyDown={props.onKeyDown}
    >
      <div role="row" className="ab-header" style={rowStyle({ height: HEADER_HEIGHT })}>
        {visible.map(column => (
          <div role="columnheader" key={column} className="ab-cell ab-head-cell">
            <button
              type="button"
              tabIndex={-1}
              className="ab-sort"
              aria-label={SORT_LABELS[column]}
              aria-sort={sortBy === column ? (sortDir === 'asc' ? 'ascending' : 'descending') : 'none'}
              onClick={() => props.onSort(column)}
            >
              {COLUMN_LABELS[column]}
              {sortBy === column ? (sortDir === 'asc' ? ' \u25B2' : ' \u25BC') : ''}
            </button>
            <span
              role="separator"
              aria-orientation="vertical"
              aria-label={`Resize ${COLUMN_LABELS[column]} column`}
              className="ab-resize"
              onPointerDown={e => startResize(column, e)}
            />
          </div>
        ))}
      </div>
      <div className="ab-spacer" style={{ height: items.length * ROW_HEIGHT }}>
        {rendered.map((item, offset) => {
          const index = first + offset;
          const selected = selectedKeys.has(item.formKey);
          return (
            <div
              key={item.formKey}
              role="row"
              aria-selected={selected}
              aria-rowindex={index + 1}
              data-key={item.formKey}
              className={`ab-row${selected ? ' selected' : ''}${item.deleted ? ' deleted' : ''}`}
              style={rowStyle({ top: index * ROW_HEIGHT, height: ROW_HEIGHT })}
              draggable
              onClick={e => props.onRowClick(item, e)}
              onContextMenu={e => props.onRowContext(item, e)}
              onDragStart={e => props.onRowDragStart(item, e)}
              onDragEnd={props.onRowDragEnd}
            >
              {visible.map(column => (
                <div role="gridcell" key={column} className="ab-cell">
                  {cellText(item, column)}
                </div>
              ))}
            </div>
          );
        })}
      </div>
      <ListEmptyState items={items.length} loading={loading} failed={failed} />
    </div>
  );
}

function cellText(item: BaseObjectItem, column: BrowserColumn): string {
  switch (column) {
    case 'editorId': return item.editorId;
    case 'hexId': return item.hexId;
    case 'name': return item.name;
    case 'type': return item.typeName || item.signature;
    case 'modelPath': return item.modelPath;
    case 'plugin': return item.winningPlugin;
  }
}
