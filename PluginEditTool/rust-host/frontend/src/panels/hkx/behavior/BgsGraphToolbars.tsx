import type { ReactNode } from 'react';
import { AlertTriangle, CheckCircle2, FolderOpen, GitBranch, Maximize2, Plus, Save, ZoomIn, ZoomOut } from 'lucide-react';
import type { HkxAuthoringModel } from './behaviorAuthoringClient';
import type { BgsNodeKind } from './bgsGraphEdits';
import type { useBgsCreate, useBgsTree } from './useBgsStudioState';
import type { useBgsViewport } from './useBgsViewport';

export function BgsOpenBar({ path, off, busy, model, classCount, blockingErrors, fileErrors, onChange, onBrowse, onOpen }: {
  path: string; off: boolean; busy: boolean; model: HkxAuthoringModel | null; classCount: number | undefined;
  blockingErrors: number; fileErrors: number; onChange: (path: string) => void; onBrowse: () => void; onOpen: () => void;
}) {
  return (
    <div className="bgs-topbar">
      <input
        className="bgs-path-input"
        aria-label="Behavior HKX file path"
        value={path}
        onChange={e => onChange(e.target.value)}
        placeholder="Path to a Havok behavior .hkx (e.g. WeaponBehavior.hkx, RaiderRootBehavior.hkx)"
      />
      <button className="sidebar-action-btn" disabled={off} onClick={onBrowse}>
        <FolderOpen size={13} /> Browse…
      </button>
      <button className="papyrus-run" disabled={off || !path.trim()} onClick={onOpen}>
        <GitBranch size={13} /> {busy ? 'Loading…' : 'Open Behavior'}
      </button>
      {model && classCount !== undefined && (
        <span className="bgs-pill">
          {model.graph_name || 'Behavior'} · {model.nodes.length} nodes · {classCount} classes · {model.clips.length} clips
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
  );
}

export function BgsFilterBar({ filter, onFilter, matchedSet, onJump, viewMode, onViewMode, children }: {
  filter: string; onFilter: (filter: string) => void; matchedSet: Set<number>; onJump: (nodeIdx: number) => void;
  viewMode: 'graph' | 'tree'; onViewMode: (mode: 'graph' | 'tree') => void; children: ReactNode;
}) {
  return (
    <div className="bgs-topbar">
      <input
        className="bgs-filter-input"
        aria-label="Filter behavior graph"
        value={filter}
        onChange={e => onFilter(e.target.value)}
        placeholder="Filter: search by name, class, or animation…"
      />
      {matchedSet.size > 0 && (
        <button className="sidebar-action-btn" onClick={() => onJump([...matchedSet][0])}>
          Jump ({matchedSet.size} match{matchedSet.size === 1 ? '' : 'es'})
        </button>
      )}
      <button className={`sidebar-action-btn ${viewMode === 'graph' ? 'active' : ''}`} onClick={() => onViewMode('graph')}>
        Graph
      </button>
      <button className={`sidebar-action-btn ${viewMode === 'tree' ? 'active' : ''}`} onClick={() => onViewMode('tree')}>
        Tree
      </button>
      {children}
    </div>
  );
}

export function BgsViewTools({ viewMode, view, tree, onToggleCreate }: {
  viewMode: 'graph' | 'tree'; view: Pick<ReturnType<typeof useBgsViewport>, 'zoom' | 'zoomIn' | 'zoomOut' | 'fit'>;
  tree: ReturnType<typeof useBgsTree>; onToggleCreate: () => void;
}) {
  return viewMode === 'graph' ? (
    <>
      <button className="sidebar-action-btn" title="Zoom out" onClick={view.zoomOut}>
        <ZoomOut size={13} />
      </button>
      <span className="bgs-pill">{Math.round(view.zoom * 100)}%</span>
      <button className="sidebar-action-btn" title="Zoom in" onClick={view.zoomIn}>
        <ZoomIn size={13} />
      </button>
      <button className="sidebar-action-btn" title="Reset view" onClick={view.fit}>
        <Maximize2 size={13} /> Fit
      </button>
      <button
        className="sidebar-action-btn"
        title="Create a new clip, blender, selector, or modifier node"
        onClick={onToggleCreate}
      >
        <Plus size={13} /> Create Node
      </button>
    </>
  ) : (
    <>
      <button className="sidebar-action-btn" onClick={() => { tree.setExpandedAll(true); tree.setCollapsed(new Set()); }}>
        Expand all
      </button>
      <button className="sidebar-action-btn" onClick={() => tree.setExpandedAll(false)}>
        Collapse all
      </button>
    </>
  );
}

export interface BgsSaveDraft { outPath: string; overwrite: boolean }

export function BgsSaveTools({ draft, onDraft, editCount, off, blockingErrors, onDiscard, onSave }: {
  draft: BgsSaveDraft; onDraft: (draft: BgsSaveDraft) => void; editCount: number; off: boolean; blockingErrors: number;
  onDiscard: () => void; onSave: () => void;
}) {
  return (
    <>
      <input
        className="bgs-path-input"
        style={{ maxWidth: 220 }}
        aria-label="Save behavior output path"
        value={draft.outPath}
        onChange={e => onDraft({ ...draft, outPath: e.target.value })}
        placeholder="Output path (blank = in place)"
      />
      <label className="hkx-check">
        <input type="checkbox" checked={draft.overwrite} onChange={e => onDraft({ ...draft, overwrite: e.target.checked })} /> Overwrite
      </label>
      {editCount > 0 && (
        <button className="sidebar-action-btn" onClick={onDiscard}>
          Discard ({editCount})
        </button>
      )}
      <button
        className="papyrus-run"
        disabled={off || editCount === 0 || blockingErrors > 0}
        title={blockingErrors > 0 ? 'Fix blocking graph errors before saving' : 'Atomic safe save'}
        onClick={onSave}
      >
        <Save size={13} /> Save ({editCount})
      </button>
    </>
  );
}

export function BgsCreateNodeBar({ model, create, busy, pickedOutside, pickedPending, onCreate }: {
  model: HkxAuthoringModel; create: ReturnType<typeof useBgsCreate>; busy: boolean; pickedOutside: boolean; pickedPending: boolean; onCreate: () => void;
}) {
  const { draft, patch, sourceNode } = create;
  const awaitingClip = draft.kind === 'add_clip' && pickedPending && (!create.animTyped || !draft.anim.trim());
  return (
    <div className="bgs-topbar" role="region" aria-label="Create behavior node">
      <span className="bgs-section-title">
        {sourceNode !== null && model.nodes[sourceNode]
          ? `New Node from ${model.nodes[sourceNode].name || `#${sourceNode}`}`
          : 'New Generator Node'}
      </span>
      <select
        aria-label="New node type"
        value={draft.kind}
        onChange={e => patch({ kind: e.target.value as BgsNodeKind })}
      >
        <option value="add_clip">Clip Generator (hkbClipGenerator)</option>
        <option value="add_blender">Blender Generator (hkbBlenderGenerator)</option>
        <option value="add_selector">Manual Selector (hkbManualSelectorGenerator)</option>
        <option value="add_modifier">Modifier Generator (hkbModifierGenerator)</option>
      </select>
      <input
        className="bgs-filter-input"
        aria-label="New node name"
        value={draft.name}
        onChange={e => patch({ name: e.target.value })}
        placeholder="Node name (e.g. SprintClip)"
      />
      {draft.kind === 'add_clip' && (
        <input
          className="bgs-filter-input"
          aria-label="New clip animation path"
          value={draft.anim}
          onChange={e => patch({ anim: e.target.value })}
          placeholder="Animations\\Idle.hkx"
        />
      )}
      {draft.kind === 'add_clip' && create.pickedClip && (
        <button className="sidebar-action-btn" title={create.pickedClip} onClick={create.applyPickedClip}>
          Use picked clip
        </button>
      )}
      {draft.kind === 'add_clip' && pickedOutside && (
        <span className="papyrus-warn" role="note">
          The picked animation is outside this behaviour's animation folder; type its path.
        </span>
      )}
      <button className="papyrus-run" disabled={busy || awaitingClip || !draft.name.trim()} onClick={onCreate}
              title={awaitingClip ? 'Finding the animation folder; type a clip path to create now' : undefined}>
        <Plus size={13} /> {sourceNode !== null ? 'Create & Connect' : 'Create'}
      </button>
      <button className="sidebar-action-btn" onClick={() => { create.setOpen(false); create.setSourceNode(null); }}>
        Cancel
      </button>
    </div>
  );
}
