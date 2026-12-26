import { useMemo, useState } from 'react';
import { assetPathOf } from '../animation/useAnimationIndex';
import type { HkxAuthoringModel, HkxBehaviorEdit, HkxGraphValidation } from './behaviorAuthoringClient';
import { clipAnimationNameFor, computeBgsColumnLayout, findStatesWithoutGenerators, type BgsGraphLayout } from './bgsGraphLayout';
import { BgsGraphCanvas } from './BgsGraphCanvas';
import { BgsGraphInspector } from './BgsGraphInspector';
import { BgsCreateNodeBar, BgsFilterBar, BgsOpenBar, BgsSaveTools, BgsViewTools, type BgsSaveDraft } from './BgsGraphToolbars';
import { BgsGraphTree } from './BgsGraphTree';
import { useBgsInspector } from './useBgsInspector';
import { useBgsCreate, useBgsDrag, useBgsTree } from './useBgsStudioState';
import { useBgsViewport } from './useBgsViewport';
import './BgsGraphStudio.css';

export interface BgsGraphStudioProps {
  behaviorPath: string;
  loadedBehaviorPath?: string;
  animationRoot?: string | null;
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
  pickedAnimation?: string;
  busy: boolean;
  disabled: boolean;
  notice: string;
  error: string;
}

function matchesOf(layout: BgsGraphLayout | null, filterLower: string): Set<number> {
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
}

const activeNodeOf = (model: HkxAuthoringModel | null, selected: number | null): number | null => {
  if (!model) return null;
  return selected !== null && selected < model.nodes.length ? selected : model.root_node;
};

function useBgsGuard({ model, baseModel, validation }: BgsGraphStudioProps) {
  const missing = useMemo(() => (model ? findStatesWithoutGenerators(model) : []), [model]);
  const inherited = useMemo(() => (baseModel ? findStatesWithoutGenerators(baseModel).length : 0), [baseModel]);
  const fileErrors = validation?.errors ?? model?.validation.errors ?? 0;
  return { missing, blockingErrors: Math.max(0, missing.length - inherited), fileErrors };
}

function CrashGuard({ missing, blocking }: { missing: HkxAuthoringModel['states']; blocking: boolean }) {
  if (missing.length === 0) return null;
  return (
    <div className="papyrus-warn" role="alert">
      Crash guard: {missing.length} state(s) have no generator ({missing.map(s => s.name || `#${s.state_id}`).join(', ')}).
      {blocking ? ' Saving is blocked: discard the edit that removed a generator.' : ' They are in the file already, so saving is allowed.'}
    </div>
  );
}

export default function BgsGraphStudio(props: BgsGraphStudioProps) {
  const { behaviorPath, model, edits, onQueueEdit, busy, notice, error } = props;
  const [viewMode, setViewMode] = useState<'graph' | 'tree'>('graph');
  const [filter, setFilter] = useState('');
  const [selectedNode, setSelectedNode] = useState<number | null>(null);
  const pickedFile = props.pickedAnimation?.trim() ?? '';
  const { loadedBehaviorPath = '', animationRoot = '' } = props;
  const pickedClip = pickedFile && animationRoot !== null
    ? clipAnimationNameFor(loadedBehaviorPath, assetPathOf(pickedFile), animationRoot)
    : null;
  const create = useBgsCreate(pickedClip);
  const tree = useBgsTree();
  const [saveDraft, setSaveDraft] = useState<BgsSaveDraft>({ outPath: '', overwrite: true });
  const { canvasRef, ...view } = useBgsViewport(model, viewMode);

  const layout = useMemo(() => (model ? computeBgsColumnLayout(model) : null), [model]);
  const { missing, blockingErrors, fileErrors } = useBgsGuard(props);
  const filterLower = filter.trim().toLowerCase();
  const matchedSet = useMemo(() => matchesOf(layout, filterLower), [layout, filterLower]);
  const activeNodeIndex = activeNodeOf(model, selectedNode);
  const inspector = useBgsInspector(model, activeNodeIndex, onQueueEdit);
  const off = props.disabled || busy;
  const drag = useBgsDrag(model, onQueueEdit, view.endPan, create);

  const select = (nodeIdx: number) => {
    setSelectedNode(nodeIdx);
    inspector.reset();
  };

  const focusNode = (nodeIdx: number) => {
    select(nodeIdx);
    const n = layout?.nodeByIndex.get(nodeIdx);
    if (n) view.center(n);
  };

  const handleCreateNode = () => {
    const created = create.commit(model, onQueueEdit);
    if (created !== null) setSelectedNode(created);
  };

  return (
    <div className="bgs-studio">
      <BgsOpenBar path={behaviorPath} off={off} busy={busy} model={model} classCount={layout?.classCount}
                  blockingErrors={blockingErrors} fileErrors={fileErrors} onChange={props.onChangeBehaviorPath}
                  onBrowse={props.onBrowseBehavior} onOpen={() => props.onOpenBehavior()} />

      {model && layout && (
        <BgsFilterBar filter={filter} onFilter={setFilter} matchedSet={matchedSet} onJump={focusNode}
                      viewMode={viewMode} onViewMode={setViewMode}>
          <BgsViewTools viewMode={viewMode} view={view} tree={tree}
                        onToggleCreate={() => { create.setSourceNode(activeNodeIndex); create.setOpen(o => !o); }} />
          <BgsSaveTools draft={saveDraft} onDraft={setSaveDraft} editCount={edits.length} off={off} blockingErrors={blockingErrors}
                        onDiscard={props.onDiscardEdits}
                        onSave={() => props.onSaveEdits(saveDraft.outPath.trim() || loadedBehaviorPath || behaviorPath.trim(), saveDraft.overwrite)} />
        </BgsFilterBar>
      )}

      {error && <div className="papyrus-warn" role="alert">{error}</div>}
      {notice && <div className="nif-geo-info" role="status">{notice}</div>}
      {create.open && model && <BgsCreateNodeBar model={model} create={create} busy={busy} pickedOutside={!!pickedFile && !pickedClip && animationRoot !== null}
                                                   pickedPending={!!pickedFile && animationRoot === null}
                                                   onCreate={handleCreateNode} />}
      <CrashGuard missing={missing} blocking={blockingErrors > 0} />

      {!model || !layout ? (
        <div className="nif-view-empty">
          Open a Havok behavior `.hkx` file above (or use Open HKX File… in Animation &amp; 3D) to view and edit its visual node graph.
        </div>
      ) : (
        <div className="bgs-workspace">
          {viewMode === 'graph' ? (
            <BgsGraphCanvas layout={layout} canvasRef={canvasRef} view={view} activeNodeIndex={activeNodeIndex}
                            matchedSet={matchedSet} drag={drag} onSelect={select} />
          ) : (
            <BgsGraphTree model={model} layout={layout} tree={tree} filtering={!!filterLower} matchedSet={matchedSet}
                          activeNodeIndex={activeNodeIndex} onFocus={focusNode} />
          )}

          <BgsGraphInspector
            model={model}
            activeNodeIndex={activeNodeIndex}
            onQueueEdit={onQueueEdit}
            onPreviewClip={props.onPreviewClip}
            {...inspector.fields}
          />
        </div>
      )}
    </div>
  );
}
