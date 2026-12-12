import { useEffect, useMemo, useRef, useState, type MouseEvent as ReactMouseEvent, type WheelEvent as ReactWheelEvent } from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  FolderOpen,
  GitBranch,
  Maximize2,
  Play,
  Plus,
  Save,
  Trash2,
  ZoomIn,
  ZoomOut,
} from 'lucide-react';
import {
  BLEND_CHILD_OWNER,
  BLENDER_OWNER,
  CLIP_OWNER,
  type HkxAuthoringModel,
  type HkxBehaviorEdit,
  type HkxGraphValidation,
} from './behaviorAuthoringClient';
import {
  computeBgsColumnLayout,
  findStatesWithoutGenerators,
  parseStrictNumber,
  type BgsNodeFamily,
} from './bgsGraphLayout';
import './BgsGraphStudio.css';

const EDGE_COLOR: Record<BgsNodeFamily, string> = {
  stateMachine: '#60a5fa',
  blender: '#fbbf24',
  clip: '#4ade80',
  modifier: '#c084fc',
  selector: '#22d3ee',
  other: '#94a3b8',
};

const CLIP_MODES = [
  { value: 0, label: '0 · Single Play' },
  { value: 1, label: '1 · Looping' },
  { value: 2, label: '2 · User Controlled' },
  { value: 3, label: '3 · Ping Pong' },
];

const MACHINE_OWNER = 1;
const STATE_OWNER = 2;

export interface BgsGraphStudioProps {
  behaviorPath: string;
  onChangeBehaviorPath: (path: string) => void;
  onBrowseBehavior: () => void;
  onOpenBehavior: (path?: string) => void;
  model: HkxAuthoringModel | null;
  baseModel?: HkxAuthoringModel | null;
  validation: HkxGraphValidation | null;
  edits: readonly HkxBehaviorEdit[];
  onQueueEdit: (edit: HkxBehaviorEdit) => void;
  onDiscardEdits: () => void;
  onSaveEdits: (outPath: string, overwrite: boolean) => void;
  onPreviewClip?: (clipIndex: number) => void;
  busy: boolean;
  disabled: boolean;
  notice: string;
  error: string;
}

export default function BgsGraphStudio({
  behaviorPath,
  onChangeBehaviorPath,
  onBrowseBehavior,
  onOpenBehavior,
  model,
  baseModel,
  validation,
  edits,
  onQueueEdit,
  onDiscardEdits,
  onSaveEdits,
  onPreviewClip,
  busy,
  disabled,
  notice,
  error,
}: BgsGraphStudioProps) {
  const [viewMode, setViewMode] = useState<'graph' | 'tree'>('graph');
  const [filter, setFilter] = useState('');
  const [selectedNode, setSelectedNode] = useState<number | null>(null);
  const [zoom, setZoom] = useState(0.85);
  const [pan, setPan] = useState({ x: 24, y: 24 });
  const [panning, setPanning] = useState(false);
  const [dragFrom, setDragFrom] = useState<number | null>(null);
  const [createOpen, setCreateOpen] = useState(false);
  const [createSourceNode, setCreateSourceNode] = useState<number | null>(null);
  const [createKind, setCreateKind] = useState<'add_clip' | 'add_blender' | 'add_selector' | 'add_modifier'>('add_clip');
  const [createName, setCreateName] = useState('');
  const [createAnim, setCreateAnim] = useState('Animations\\Idle.hkx');
  const [expandedAll, setExpandedAll] = useState(true);
  const [treeLimit, setTreeLimit] = useState(600);
  const [collapsedNodes, setCollapsedNodes] = useState<Set<number>>(() => new Set());
  const [fieldDrafts, setFieldDrafts] = useState<Record<string, string>>({});
  const [fieldError, setFieldError] = useState('');
  const [newBindPath, setNewBindPath] = useState('');
  const [newBindVar, setNewBindVar] = useState(0);
  const [outPath, setOutPath] = useState('');
  const [overwrite, setOverwrite] = useState(true);
  const [viewportSize, setViewportSize] = useState({ width: 1100, height: 680 });

  const canvasRef = useRef<HTMLDivElement | null>(null);
  const panOrigin = useRef<{ x: number; y: number; px: number; py: number } | null>(null);

  useEffect(() => {
    const el = canvasRef.current;
    if (!el) return;
    const sync = () => {
      if (el.clientWidth > 0 && el.clientHeight > 0) {
        setViewportSize({ width: el.clientWidth, height: el.clientHeight });
      }
    };
    sync();
    if (typeof ResizeObserver !== 'undefined') {
      const ro = new ResizeObserver(sync);
      ro.observe(el);
      return () => ro.disconnect();
    }
    window.addEventListener('resize', sync);
    return () => window.removeEventListener('resize', sync);
  }, [model, viewMode]);

  const layout = useMemo(() => (model ? computeBgsColumnLayout(model) : null), [model]);
  const missingGeneratorStates = useMemo(
    () => (model ? findStatesWithoutGenerators(model) : []),
    [model],
  );
  const inheritedMissing = useMemo(() => (baseModel ? findStatesWithoutGenerators(baseModel).length : 0), [baseModel]);
  const blockingErrors = Math.max(0, missingGeneratorStates.length - inheritedMissing);
  const fileErrors = validation?.errors ?? model?.validation.errors ?? 0;

  const filterLower = filter.trim().toLowerCase();
  const matchedSet = useMemo(() => {
    const out = new Set<number>();
    if (!layout || !filterLower) return out;
    for (const node of layout.nodes) {
      if (
        node.name.toLowerCase().includes(filterLower) ||
        node.className.toLowerCase().includes(filterLower) ||
        node.subtitle.toLowerCase().includes(filterLower)
      ) {
        out.add(node.index);
      }
    }
    return out;
  }, [layout, filterLower]);

  const activeNodeIndex = selectedNode !== null && model && selectedNode < model.nodes.length
    ? selectedNode
    : (model ? model.root_node : null);

  const viewportBounds = useMemo(() => {
    const margin = 260;
    return {
      minX: (-pan.x - margin) / zoom,
      maxX: (-pan.x + viewportSize.width + margin) / zoom,
      minY: (-pan.y - margin) / zoom,
      maxY: (-pan.y + viewportSize.height + margin) / zoom,
    };
  }, [pan.x, pan.y, zoom, viewportSize.width, viewportSize.height]);

  const visibleNodes = useMemo(() => {
    if (!layout) return [];
    return layout.nodes.filter(
      n =>
        n.x + n.width >= viewportBounds.minX &&
        n.x <= viewportBounds.maxX &&
        n.y + n.height >= viewportBounds.minY &&
        n.y <= viewportBounds.maxY,
    );
  }, [layout, viewportBounds]);

  const visibleNodeSet = useMemo(() => new Set(visibleNodes.map(n => n.index)), [visibleNodes]);

  const visibleEdges = useMemo(() => {
    if (!layout) return [];
    return layout.edges.filter(e => visibleNodeSet.has(e.from) || visibleNodeSet.has(e.to));
  }, [layout, visibleNodeSet]);

  const childrenMap = useMemo(() => {
    const map = new Map<number, number[]>();
    if (!layout) return map;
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

  const handleMouseDown = (e: ReactMouseEvent<HTMLDivElement>) => {
    if (e.button !== 0) return;
    setPanning(true);
    panOrigin.current = { x: e.clientX, y: e.clientY, px: pan.x, py: pan.y };
  };

  const handleMouseMove = (e: ReactMouseEvent<HTMLDivElement>) => {
    if (!panning || !panOrigin.current) return;
    setPan({
      x: panOrigin.current.px + (e.clientX - panOrigin.current.x),
      y: panOrigin.current.py + (e.clientY - panOrigin.current.y),
    });
  };

  const handleMouseUp = () => {
    setPanning(false);
    panOrigin.current = null;
    if (dragFrom !== null) {
      setCreateSourceNode(dragFrom);
      setCreateOpen(true);
      setDragFrom(null);
    }
  };

  const handleCreateNode = () => {
    if (!model || !createName.trim()) return;
    const newNodeIndex = model.nodes.length;
    const name = createName.trim();
    if (createKind === 'add_clip') {
      onQueueEdit({ kind: 'add_clip', name, secondary_name: createAnim.trim() || 'Animations\\Idle.hkx', flags: 1, real: 1 });
    } else {
      onQueueEdit({ kind: createKind, name });
    }
    if (createSourceNode !== null) {
      const srcNode = model.nodes[createSourceNode];
      const bIdx = model.blenders.findIndex(b => b.node === createSourceNode);
      if (bIdx >= 0) {
        onQueueEdit({ kind: 'add_blend_child', index: bIdx, node: newNodeIndex, real: 0.5 });
      } else if (srcNode?.class_name === 'hkbManualSelectorGenerator') {
        onQueueEdit({ kind: 'add_selector_child', node: createSourceNode, value: newNodeIndex });
      } else {
        const smIdx = model.state_machines.findIndex(m => m.node === createSourceNode);
        if (smIdx >= 0) {
          const existingIds = model.states.filter(s => s.state_machine === smIdx).map(s => s.state_id);
          const nextId = existingIds.length > 0 ? Math.max(...existingIds) + 1 : 0;
          onQueueEdit({ kind: 'add_state', state_machine: smIdx, name, value: nextId, node: newNodeIndex });
        }
      }
    }
    setCreateName('');
    setCreateOpen(false);
    setCreateSourceNode(null);
    setSelectedNode(newNodeIndex);
  };

  const handleWheel = (e: ReactWheelEvent<HTMLDivElement>) => {
    e.preventDefault();
    const factor = e.deltaY < 0 ? 1.12 : 0.89;
    setZoom(z => Math.min(2, Math.max(0.2, Number((z * factor).toFixed(3)))));
  };

  const fitView = () => {
    setZoom(0.8);
    setPan({ x: 24, y: 24 });
  };

  const focusNode = (nodeIdx: number) => {
    setSelectedNode(nodeIdx);
    setFieldDrafts({});
    setFieldError('');
    if (!layout) return;
    const n = layout.nodeByIndex.get(nodeIdx);
    if (!n) return;
    setPan({
      x: Math.round(viewportSize.width / 2 - (n.x + n.width / 2) * zoom),
      y: Math.round(viewportSize.height / 2 - (n.y + n.height / 2) * zoom),
    });
  };

  const handleConnectDrop = (targetIdx: number) => {
    const from = dragFrom;
    setDragFrom(null);
    if (from === null || from === targetIdx || !model) return;
    const srcNode = model.nodes[from];
    if (!srcNode) return;
    const blenderIdx = model.blenders.findIndex(b => b.node === from);
    if (blenderIdx >= 0) {
      onQueueEdit({ kind: 'add_blend_child', index: blenderIdx, node: targetIdx, real: 0.5 });
      return;
    }
    if (srcNode.class_name === 'hkbManualSelectorGenerator') {
      onQueueEdit({ kind: 'add_selector_child', node: from, value: targetIdx });
      return;
    }
    const smIdx = model.state_machines.findIndex(m => m.node === from);
    if (smIdx >= 0) {
      const existingIds = model.states.filter(s => s.state_machine === smIdx).map(s => s.state_id);
      const nextId = existingIds.length > 0 ? Math.max(...existingIds) + 1 : 0;
      onQueueEdit({
        kind: 'add_state',
        state_machine: smIdx,
        name: model.nodes[targetIdx]?.name || `State_${nextId}`,
        value: nextId,
        node: targetIdx,
      });
    }
  };

  const clipIndex = model && activeNodeIndex !== null ? model.clips.findIndex(c => c.node === activeNodeIndex) : -1;
  const clip = clipIndex >= 0 && model ? model.clips[clipIndex] : null;
  const blenderIndex = model && activeNodeIndex !== null ? model.blenders.findIndex(b => b.node === activeNodeIndex) : -1;
  const blender = blenderIndex >= 0 && model ? model.blenders[blenderIndex] : null;
  const machineIndex = model && activeNodeIndex !== null ? model.state_machines.findIndex(m => m.node === activeNodeIndex) : -1;
  const machine = machineIndex >= 0 && model ? model.state_machines[machineIndex] : null;

  const bindingOwner = useMemo(() => {
    if (clipIndex >= 0) return { kind: CLIP_OWNER, index: clipIndex };
    if (blenderIndex >= 0) return { kind: BLENDER_OWNER, index: blenderIndex };
    if (machineIndex >= 0) return { kind: MACHINE_OWNER, index: machineIndex };
    if (model && activeNodeIndex !== null) {
      const stIdx = model.states.findIndex(s => s.generator_node === activeNodeIndex);
      if (stIdx >= 0) return { kind: STATE_OWNER, index: stIdx };
    }
    return null;
  }, [clipIndex, blenderIndex, machineIndex, model, activeNodeIndex]);

  const ownerBindings = useMemo(() => {
    if (!model || !bindingOwner) return [];
    return model.bindings
      .map((b, at) => ({ b, at }))
      .filter(({ b }) => b.owner_kind === bindingOwner.kind && b.owner_index === bindingOwner.index);
  }, [model, bindingOwner]);

  const commitNumericField = (flags: number, index: number, name: string, raw: string, whole = false) => {
    const parsed = parseStrictNumber(raw, whole);
    if (!parsed.ok) {
      setFieldError(`${name}: ${parsed.reason}`);
      return;
    }
    setFieldError('');
    onQueueEdit({
      kind: 'set_generator_field',
      flags,
      index,
      name,
      ...(whole ? { value: parsed.value } : { real: parsed.value }),
    });
  };

  const draftOf = (key: string, fallback: string | number | undefined) =>
    fieldDrafts[key] ?? (fallback === undefined ? '' : String(fallback));

  const renderTreeNodes = () => {
    if (!model || !layout) return null;
    const rows: Array<{ idx: number; depth: number; hasChildren: boolean }> = [];
    const visited = new Set<number>();
    const walk = (idx: number, depth: number) => {
      if (visited.has(idx)) return;
      visited.add(idx);
      const kids = childrenMap.get(idx) ?? [];
      rows.push({ idx, depth, hasChildren: kids.length > 0 });
      const isCollapsed = !filterLower && (collapsedNodes.has(idx) || (!expandedAll && depth >= 1));
      if (!isCollapsed) {
        for (const k of kids) walk(k, depth + 1);
      }
    };
    walk(model.root_node >= 0 ? model.root_node : 0, 0);

    const filteredRows = filterLower ? rows.filter(r => matchedSet.has(r.idx)) : rows;
    const visibleRows = filteredRows.slice(0, treeLimit);
    const hiddenCount = filteredRows.length - visibleRows.length;

    return (
      <>
        {visibleRows.map(r => {
          const node = layout.nodeByIndex.get(r.idx);
          if (!node) return null;
          return (
            <div
              key={r.idx}
              className={`bgs-tree-row ${activeNodeIndex === r.idx ? 'selected' : ''}`}
              style={{ paddingLeft: 8 + r.depth * 16 }}
              onClick={() => focusNode(r.idx)}
            >
              {r.hasChildren && (
                <button
                  type="button"
                  className="sidebar-action-btn"
                  onClick={e => {
                    e.stopPropagation();
                    setCollapsedNodes(prev => {
                      const next = new Set(prev);
                      if (next.has(r.idx)) next.delete(r.idx);
                      else next.add(r.idx);
                      return next;
                    });
                  }}
                >
                  {collapsedNodes.has(r.idx) ? '+' : '-'}
                </button>
              )}
              <span className="bgs-dot" style={{ background: EDGE_COLOR[node.family] }} />
              <strong>{node.name}</strong>
              <span className="bgs-pill">{node.className}</span>
              {node.subtitle !== node.className && <span style={{ opacity: 0.7 }}>{node.subtitle}</span>}
            </div>
          );
        })}
        {hiddenCount > 0 && (
          <div style={{ padding: '6px 10px' }}>
            <button
              type="button"
              className="sidebar-action-btn"
              onClick={() => setTreeLimit(prev => prev + 1000)}
            >
              Show more ({hiddenCount} more node{hiddenCount === 1 ? '' : 's'})
            </button>
          </div>
        )}
      </>
    );
  };

  return (
    <div className="bgs-studio">
      <div className="bgs-topbar">
        <input
          className="bgs-path-input"
          aria-label="Behavior HKX file path"
          value={behaviorPath}
          onChange={e => onChangeBehaviorPath(e.target.value)}
          placeholder="Path to a Havok behavior .hkx (e.g. WeaponBehavior.hkx, RaiderRootBehavior.hkx)"
        />
        <button className="sidebar-action-btn" disabled={disabled || busy} onClick={onBrowseBehavior}>
          <FolderOpen size={13} /> Browse…
        </button>
        <button className="papyrus-run" disabled={disabled || busy || !behaviorPath.trim()} onClick={() => onOpenBehavior()}>
          <GitBranch size={13} /> {busy ? 'Loading…' : 'Open Behavior'}
        </button>
        {model && layout && (
          <span className="bgs-pill">
            {model.graph_name || 'Behavior'} · {model.nodes.length} nodes · {layout.classCount} classes · {model.clips.length} clips
          </span>
        )}
        {model && (
          <span className={`bgs-pill ${blockingErrors === 0 ? 'ok' : 'err'}`}>
            {blockingErrors === 0
              ? <><CheckCircle2 size={11} /> Safe to save</>
              : <><AlertTriangle size={11} /> {blockingErrors} blocking error(s)</>}
          </span>
        )}
        {model && fileErrors > 0 && (
          <span className="bgs-pill" title="Saving only refuses errors your edits add">
            {fileErrors} existing validation error(s)
          </span>
        )}
      </div>

      {model && layout && (
        <div className="bgs-topbar">
          <input
            className="bgs-filter-input"
            aria-label="Filter behavior graph"
            value={filter}
            onChange={e => setFilter(e.target.value)}
            placeholder="Filter: search by name, class, or animation…"
          />
          {filterLower && matchedSet.size > 0 && (
            <button
              className="sidebar-action-btn"
              onClick={() => {
                const first = [...matchedSet][0];
                if (first !== undefined) focusNode(first);
              }}
            >
              Jump ({matchedSet.size} match{matchedSet.size === 1 ? '' : 'es'})
            </button>
          )}
          <button className={`sidebar-action-btn ${viewMode === 'graph' ? 'active' : ''}`} onClick={() => setViewMode('graph')}>
            Graph
          </button>
          <button className={`sidebar-action-btn ${viewMode === 'tree' ? 'active' : ''}`} onClick={() => setViewMode('tree')}>
            Tree
          </button>
          {viewMode === 'graph' ? (
            <>
              <button className="sidebar-action-btn" title="Zoom out" onClick={() => setZoom(z => Math.max(0.2, Number((z - 0.15).toFixed(2))))}>
                <ZoomOut size={13} />
              </button>
              <span className="bgs-pill">{Math.round(zoom * 100)}%</span>
              <button className="sidebar-action-btn" title="Zoom in" onClick={() => setZoom(z => Math.min(2, Number((z + 0.15).toFixed(2))))}>
                <ZoomIn size={13} />
              </button>
              <button className="sidebar-action-btn" title="Reset view" onClick={fitView}>
                <Maximize2 size={13} /> Fit
              </button>
              <button
                className="sidebar-action-btn"
                title="Create a new clip, blender, selector, or modifier node"
                onClick={() => { setCreateSourceNode(activeNodeIndex); setCreateOpen(o => !o); }}
              >
                <Plus size={13} /> Create Node
              </button>
            </>
          ) : (
            <>
              <button className="sidebar-action-btn" onClick={() => { setExpandedAll(true); setCollapsedNodes(new Set()); }}>
                Expand all
              </button>
              <button className="sidebar-action-btn" onClick={() => setExpandedAll(false)}>
                Collapse all
              </button>
            </>
          )}
          <input
            className="bgs-path-input"
            style={{ maxWidth: 220 }}
            aria-label="Save behavior output path"
            value={outPath}
            onChange={e => setOutPath(e.target.value)}
            placeholder="Output path (blank = in place)"
          />
          <label className="hkx-check">
            <input type="checkbox" checked={overwrite} onChange={e => setOverwrite(e.target.checked)} /> Overwrite
          </label>
          {edits.length > 0 && (
            <button className="sidebar-action-btn" onClick={onDiscardEdits}>
              Discard ({edits.length})
            </button>
          )}
          <button
            className="papyrus-run"
            disabled={disabled || busy || edits.length === 0 || blockingErrors > 0}
            title={blockingErrors > 0 ? 'Fix blocking graph errors before saving' : 'Atomic safe save'}
            onClick={() => onSaveEdits(outPath.trim() || behaviorPath.trim(), overwrite)}
          >
            <Save size={13} /> Save ({edits.length})
          </button>
        </div>
      )}

      {error && <div className="papyrus-warn" role="alert">{error}</div>}
      {notice && <div className="nif-geo-info" role="status">{notice}</div>}
      {createOpen && model && (
        <div className="bgs-topbar" role="region" aria-label="Create behavior node">
          <span className="bgs-section-title">
            {createSourceNode !== null && model.nodes[createSourceNode]
              ? `New Node from ${model.nodes[createSourceNode].name || `#${createSourceNode}`}`
              : 'New Generator Node'}
          </span>
          <select
            aria-label="New node type"
            value={createKind}
            onChange={e => setCreateKind(e.target.value as 'add_clip' | 'add_blender' | 'add_selector' | 'add_modifier')}
          >
            <option value="add_clip">Clip Generator (hkbClipGenerator)</option>
            <option value="add_blender">Blender Generator (hkbBlenderGenerator)</option>
            <option value="add_selector">Manual Selector (hkbManualSelectorGenerator)</option>
            <option value="add_modifier">Modifier Generator (hkbModifierGenerator)</option>
          </select>
          <input
            className="bgs-filter-input"
            aria-label="New node name"
            value={createName}
            onChange={e => setCreateName(e.target.value)}
            placeholder="Node name (e.g. SprintClip)"
          />
          {createKind === 'add_clip' && (
            <input
              className="bgs-filter-input"
              aria-label="New clip animation path"
              value={createAnim}
              onChange={e => setCreateAnim(e.target.value)}
              placeholder="Animations\\Idle.hkx"
            />
          )}
          <button className="papyrus-run" disabled={!createName.trim()} onClick={handleCreateNode}>
            <Plus size={13} /> {createSourceNode !== null ? 'Create & Connect' : 'Create'}
          </button>
          <button className="sidebar-action-btn" onClick={() => { setCreateOpen(false); setCreateSourceNode(null); }}>
            Cancel
          </button>
        </div>
      )}
      {missingGeneratorStates.length > 0 && (
        <div className="papyrus-warn" role="alert">
          Crash guard: {missingGeneratorStates.length} state(s) have no generator ({missingGeneratorStates.map(s => s.name || `#${s.state_id}`).join(', ')}).
          {blockingErrors > 0 ? ' Saving is blocked: discard the edit that removed a generator.' : ' They are in the file already, so saving is allowed.'}
        </div>
      )}

      {!model || !layout ? (
        <div className="nif-view-empty">
          Open a Havok behavior `.hkx` file above (or use Open HKX File… in Animation &amp; 3D) to view and edit its visual node graph.
        </div>
      ) : (
        <div className="bgs-workspace">
          {viewMode === 'graph' ? (
            <div
              ref={canvasRef}
              className={`bgs-canvas-wrap ${panning ? 'panning' : ''}`}
              onMouseDown={handleMouseDown}
              onMouseMove={handleMouseMove}
              onMouseUp={handleMouseUp}
              onMouseLeave={handleMouseUp}
              onWheel={handleWheel}
            >
              <div
                className="bgs-canvas-stage"
                style={{
                  width: layout.width,
                  height: layout.height,
                  transform: `translate(${pan.x}px, ${pan.y}px) scale(${zoom})`,
                }}
              >
                <svg className="bgs-edges-svg" width={layout.width} height={layout.height}>
                  {visibleEdges.map(e => {
                    const a = layout.nodeByIndex.get(e.from);
                    const b = layout.nodeByIndex.get(e.to);
                    if (!a || !b) return null;
                    const x1 = a.x + a.width;
                    const y1 = a.y + a.height / 2;
                    const x2 = b.x;
                    const y2 = b.y + b.height / 2;
                    const dx = Math.max(32, Math.abs(x2 - x1) * 0.45);
                    const d = `M ${x1} ${y1} C ${x1 + dx} ${y1}, ${x2 - dx} ${y2}, ${x2} ${y2}`;
                    return (
                      <path
                        key={e.id}
                        d={d}
                        fill="none"
                        stroke={EDGE_COLOR[e.family]}
                        strokeWidth={activeNodeIndex === e.from || activeNodeIndex === e.to ? 2.4 : 1.4}
                        strokeOpacity={activeNodeIndex === e.from || activeNodeIndex === e.to ? 0.95 : 0.55}
                      />
                    );
                  })}
                </svg>

                {visibleNodes.map(node => (
                  <div
                    key={node.index}
                    className={`bgs-node family-${node.family} ${activeNodeIndex === node.index ? 'selected' : ''} ${matchedSet.has(node.index) ? 'matched' : ''} ${node.hasError ? 'error' : ''}`}
                    style={{ left: node.x, top: node.y, width: node.width, height: node.height }}
                    onClick={e => {
                      e.stopPropagation();
                      setSelectedNode(node.index);
                      setFieldDrafts({});
                      setFieldError('');
                    }}
                    onMouseUp={e => {
                      if (dragFrom !== null) {
                        e.stopPropagation();
                        handleConnectDrop(node.index);
                      }
                    }}
                  >
                    <span className="bgs-port in" title="Drop connection here" />
                    <div className="bgs-node-title" title={node.name}>{node.name}</div>
                    <div className="bgs-node-sub" title={node.subtitle}>{node.subtitle}</div>
                    <span
                      className="bgs-port out"
                      title="Drag to another node to connect"
                      onMouseDown={e => {
                        e.stopPropagation();
                        setDragFrom(node.index);
                      }}
                    />
                  </div>
                ))}
              </div>
              <div className="bgs-legend">
                <span><i className="bgs-dot" style={{ background: EDGE_COLOR.stateMachine }} />State Machine</span>
                <span><i className="bgs-dot" style={{ background: EDGE_COLOR.blender }} />Blender</span>
                <span><i className="bgs-dot" style={{ background: EDGE_COLOR.clip }} />Clip</span>
                <span><i className="bgs-dot" style={{ background: EDGE_COLOR.modifier }} />Modifier</span>
                <span><i className="bgs-dot" style={{ background: EDGE_COLOR.selector }} />Selector</span>
              </div>
            </div>
          ) : (
            <div className="bgs-tree-wrap" role="tree" aria-label="Behavior graph tree">
              {renderTreeNodes()}
            </div>
          )}

          <aside className="bgs-inspector" aria-label="Behavior node properties">
            {activeNodeIndex === null || !model.nodes[activeNodeIndex] ? (
              <div className="nif-geo-info">Select any node on the canvas to inspect and edit its properties.</div>
            ) : (
              <>
                <div className="bgs-inspector-section">
                  <div className="bgs-section-title">Properties</div>
                  <div className="nif-geo-info">
                    #{activeNodeIndex} · {model.nodes[activeNodeIndex].class_name}
                  </div>
                  <div style={{ fontSize: 12, fontWeight: 600 }}>{model.nodes[activeNodeIndex].name || '(unnamed)'}</div>
                  {fieldError && <div className="papyrus-warn">{fieldError}</div>}

                  {clip && (
                    <>
                      <div className="bgs-prop-row">
                        <span>animationName</span>
                        <input
                          aria-label="Clip animationName"
                          value={draftOf('animation', clip.animation)}
                          onChange={e => setFieldDrafts(d => ({ ...d, animation: e.target.value }))}
                          onBlur={e => {
                            const val = e.target.value.trim();
                            if (val && val !== clip.animation) onQueueEdit({ kind: 'set_clip_animation', index: clipIndex, name: val });
                          }}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>playbackSpeed</span>
                        <input
                          aria-label="Clip playbackSpeed"
                          value={draftOf('playbackSpeed', clip.playback_speed)}
                          onChange={e => setFieldDrafts(d => ({ ...d, playbackSpeed: e.target.value }))}
                          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'playbackSpeed', e.target.value)}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>startTime</span>
                        <input
                          aria-label="Clip startTime"
                          value={draftOf('startTime', clip.start_time)}
                          onChange={e => setFieldDrafts(d => ({ ...d, startTime: e.target.value }))}
                          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'startTime', e.target.value)}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>cropStart</span>
                        <input
                          aria-label="Clip cropStart"
                          value={draftOf('cropStart', clip.crop_start)}
                          onChange={e => setFieldDrafts(d => ({ ...d, cropStart: e.target.value }))}
                          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'cropStartAmountLocalTime', e.target.value)}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>cropEnd</span>
                        <input
                          aria-label="Clip cropEnd"
                          value={draftOf('cropEnd', clip.crop_end)}
                          onChange={e => setFieldDrafts(d => ({ ...d, cropEnd: e.target.value }))}
                          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'cropEndAmountLocalTime', e.target.value)}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>mode</span>
                        <select
                          aria-label="Clip mode"
                          value={clip.mode}
                          onChange={e => commitNumericField(CLIP_OWNER, clipIndex, 'mode', e.target.value, true)}
                        >
                          {CLIP_MODES.map(m => <option key={m.value} value={m.value}>{m.label}</option>)}
                        </select>
                      </div>
                      <div className="bgs-prop-row">
                        <span>flags</span>
                        <input
                          aria-label="Clip flags"
                          value={draftOf('flags', clip.flags)}
                          onChange={e => setFieldDrafts(d => ({ ...d, flags: e.target.value }))}
                          onBlur={e => commitNumericField(CLIP_OWNER, clipIndex, 'flags', e.target.value, true)}
                        />
                      </div>
                      {onPreviewClip && (
                        <button className="papyrus-run" onClick={() => onPreviewClip(clipIndex)}>
                          <Play size={13} /> Preview in 3D Viewport
                        </button>
                      )}
                    </>
                  )}

                  {blender && (
                    <>
                      <div className="bgs-prop-row">
                        <span>blendParameter</span>
                        <input
                          aria-label="Blender blendParameter"
                          value={draftOf('blendParameter', blender.blend_parameter)}
                          onChange={e => setFieldDrafts(d => ({ ...d, blendParameter: e.target.value }))}
                          onBlur={e => commitNumericField(BLENDER_OWNER, blenderIndex, 'blendParameter', e.target.value)}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>minCyclic</span>
                        <input
                          aria-label="Blender minCyclicBlendParameter"
                          value={draftOf('minCyclic', blender.min_cyclic_blend_parameter)}
                          onChange={e => setFieldDrafts(d => ({ ...d, minCyclic: e.target.value }))}
                          onBlur={e => commitNumericField(BLENDER_OWNER, blenderIndex, 'minCyclicBlendParameter', e.target.value)}
                        />
                      </div>
                      <div className="bgs-prop-row">
                        <span>maxCyclic</span>
                        <input
                          aria-label="Blender maxCyclicBlendParameter"
                          value={draftOf('maxCyclic', blender.max_cyclic_blend_parameter)}
                          onChange={e => setFieldDrafts(d => ({ ...d, maxCyclic: e.target.value }))}
                          onBlur={e => commitNumericField(BLENDER_OWNER, blenderIndex, 'maxCyclicBlendParameter', e.target.value)}
                        />
                      </div>
                      {model.blend_children.slice(blender.first_child, blender.first_child + blender.child_count).map((c, offset) => {
                        const rowIdx = blender.first_child + offset;
                        return (
                          <div key={rowIdx} className="bgs-prop-row">
                            <span>child {offset} weight</span>
                            <input
                              aria-label={`Blend child ${offset} weight`}
                              value={draftOf(`cw_${rowIdx}`, c.weight)}
                              onChange={e => setFieldDrafts(d => ({ ...d, [`cw_${rowIdx}`]: e.target.value }))}
                              onBlur={e => commitNumericField(BLEND_CHILD_OWNER, rowIdx, 'weight', e.target.value)}
                            />
                          </div>
                        );
                      })}
                    </>
                  )}

                  {machine && (
                    <>
                      <div className="bgs-prop-row">
                        <span>startStateId</span>
                        <input
                          aria-label="StateMachine startStateId"
                          value={draftOf('startState', machine.start_state_id)}
                          onChange={e => setFieldDrafts(d => ({ ...d, startState: e.target.value }))}
                          onBlur={e => {
                            const parsed = parseStrictNumber(e.target.value, true);
                            if (!parsed.ok) { setFieldError(parsed.reason); return; }
                            setFieldError('');
                            onQueueEdit({ kind: 'set_start_state', state_machine: machineIndex, value: parsed.value });
                          }}
                        />
                      </div>
                      <div className="nif-geo-info">{machine.state_count} state(s) in this state machine</div>
                    </>
                  )}
                </div>

                {bindingOwner && (
                  <div className="bgs-inspector-section">
                    <div className="bgs-section-title">Variable Binding</div>
                    {ownerBindings.length === 0 ? (
                      <div className="nif-geo-info">No variable bindings on this node.</div>
                    ) : (
                      ownerBindings.map(({ b, at }) => (
                        <div key={at} className="bgs-symbol-row">
                          <span style={{ flex: 1, overflow: 'hidden', textOverflow: 'ellipsis' }}>{b.member_path}</span>
                          <select
                            aria-label={`Bound variable ${at}`}
                            value={b.variable_index}
                            onChange={e => onQueueEdit({ kind: 'set_binding', index: at, value: Number(e.target.value) })}
                          >
                            {model.variables.map((v, i) => <option key={i} value={i}>{i}: {v.name}</option>)}
                          </select>
                          <button className="sidebar-action-btn" title="Remove binding" onClick={() => onQueueEdit({ kind: 'remove_binding', index: at })}>
                            <Trash2 size={12} />
                          </button>
                        </div>
                      ))
                    )}
                    {model.variables.length > 0 && (
                      <>
                        <div className="bgs-prop-row">
                          <span>Member path</span>
                          <input
                            aria-label="Binding member path"
                            value={newBindPath}
                            onChange={e => setNewBindPath(e.target.value)}
                            placeholder="e.g. blendParameter"
                          />
                        </div>
                        <div className="bgs-prop-row">
                          <span>Variable</span>
                          <select
                            aria-label="Binding target variable"
                            value={newBindVar}
                            onChange={e => setNewBindVar(Number(e.target.value))}
                          >
                            {model.variables.map((v, i) => <option key={i} value={i}>{i}: {v.name}</option>)}
                          </select>
                        </div>
                        <button
                          className="sidebar-action-btn"
                          disabled={!newBindPath.trim()}
                          onClick={() => {
                            onQueueEdit({
                              kind: 'add_binding',
                              index: bindingOwner.index,
                              flags: bindingOwner.kind,
                              name: newBindPath.trim(),
                              value: newBindVar,
                            });
                            setNewBindPath('');
                          }}
                        >
                          <Plus size={12} /> Bind
                        </button>
                      </>
                    )}
                  </div>
                )}
              </>
            )}
          </aside>
        </div>
      )}
    </div>
  );
}
