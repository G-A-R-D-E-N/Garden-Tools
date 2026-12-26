import { useMemo } from 'react';
import type { HkxAuthoringModel } from './behaviorAuthoringClient';
import { BGS_EDGE_COLOR, type BgsGraphLayout, type BgsLayoutNode } from './bgsGraphLayout';
import type { useBgsTree } from './useBgsStudioState';

interface Props {
  model: HkxAuthoringModel;
  layout: BgsGraphLayout;
  tree: ReturnType<typeof useBgsTree>;
  filtering: boolean;
  matchedSet: Set<number>;
  activeNodeIndex: number | null;
  onFocus: (nodeIdx: number) => void;
}

interface Row { idx: number; depth: number; hasChildren: boolean }

function TreeRow({ row, node, selected, tree, onFocus }: {
  row: Row; node: BgsLayoutNode; selected: boolean; tree: Props['tree']; onFocus: (nodeIdx: number) => void;
}) {
  return (
    <div
      className={`bgs-tree-row ${selected ? 'selected' : ''}`}
      style={{ paddingLeft: 8 + row.depth * 16 }}
      onClick={() => onFocus(row.idx)}
    >
      {row.hasChildren && (
        <button
          type="button"
          className="sidebar-action-btn"
          onClick={e => {
            e.stopPropagation();
            tree.setCollapsed(prev => {
              const next = new Set(prev);
              if (next.has(row.idx)) next.delete(row.idx);
              else next.add(row.idx);
              return next;
            });
          }}
        >
          {tree.collapsed.has(row.idx) ? '+' : '-'}
        </button>
      )}
      <span className="bgs-dot" style={{ background: BGS_EDGE_COLOR[node.family] }} />
      <strong>{node.name}</strong>
      <span className="bgs-pill">{node.className}</span>
      {node.subtitle !== node.className && <span style={{ opacity: 0.7 }}>{node.subtitle}</span>}
    </div>
  );
}

export function BgsGraphTree({ model, layout, tree, filtering, matchedSet, activeNodeIndex, onFocus }: Props) {
  const childrenMap = useMemo(() => {
    const map = new Map<number, number[]>();
    for (const e of layout.edges) {
      let arr = map.get(e.from);
      if (!arr) {
        arr = [];
        map.set(e.from, arr);
      }
      if (!arr.includes(e.to)) arr.push(e.to);
    }
    return map;
  }, [layout]);

  const rows: Row[] = [];
  const visited = new Set<number>();
  const walk = (idx: number, depth: number) => {
    if (visited.has(idx)) return;
    visited.add(idx);
    const kids = childrenMap.get(idx) ?? [];
    rows.push({ idx, depth, hasChildren: kids.length > 0 });
    const isCollapsed = !filtering && (tree.collapsed.has(idx) || (!tree.expandedAll && depth >= 1));
    if (!isCollapsed) {
      for (const k of kids) walk(k, depth + 1);
    }
  };
  walk(model.root_node >= 0 ? model.root_node : 0, 0);

  const filteredRows = filtering ? rows.filter(r => matchedSet.has(r.idx)) : rows;
  const visibleRows = filteredRows.slice(0, tree.limit);
  const hiddenCount = filteredRows.length - visibleRows.length;

  return (
    <div className="bgs-tree-wrap" role="tree" aria-label="Behavior graph tree">
      {visibleRows.map(r => {
        const node = layout.nodeByIndex.get(r.idx);
        if (!node) return null;
        return <TreeRow key={r.idx} row={r} node={node} selected={activeNodeIndex === r.idx} tree={tree} onFocus={onFocus} />;
      })}
      {hiddenCount > 0 && (
        <div style={{ padding: '6px 10px' }}>
          <button
            type="button"
            className="sidebar-action-btn"
            onClick={() => tree.setLimit(prev => prev + 1000)}
          >
            Show more ({hiddenCount} more node{hiddenCount === 1 ? '' : 's'})
          </button>
        </div>
      )}
    </div>
  );
}
