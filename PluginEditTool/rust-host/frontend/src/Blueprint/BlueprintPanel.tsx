import { useEffect, useReducer, useRef, useState } from 'react';
import { getGraph } from '../core/backend';
import { emptyDocument } from './graphModel';
import { useGraphClipboard } from './clipboard';
import { useSavedDoc } from './useSavedDoc';
import { graphReducer, initialState } from './graphReducer';
import type { CanvasApi } from './BlueprintCanvas';
import BlueprintCanvas from './BlueprintCanvas';
import { CanvasMenu, NodePicker, PaletteList, PanelHeader, SidePanel, type Mode } from './BlueprintParts';
import {
  useBlueprintKeys, useGraphValidation, usePaletteSearch, type NodeRequest,
} from './panelHooks';
import { useGraphFiles } from './useGraphFiles';
import { useGraphEdits, useNodeDefs } from './useGraphEdits';
import { useDialogs } from '../core/useDialogs';
import { useIsPaneActive } from '../shell/workbenchContext';
import '../panels/papyrus/PapyrusPanel.css';
import '../panels/nif/NifPanel.css';
import './BlueprintPanel.css';

const LS = (key: string, fallback = '') =>
  localStorage.getItem(`blueprint.${key}`) ?? fallback;
const setLS = (key: string, value: string) =>
  localStorage.setItem(`blueprint.${key}`, value);

export default function BlueprintPanel({ onClose }: { onClose: () => void }) {
  const graph = getGraph();
  const unavailable = !graph;
  const { confirm: askConfirm } = useDialogs();

  const [state, dispatch] = useReducer(graphReducer, undefined, () =>
    initialState(emptyDocument(LS('scriptName', 'MyScript'))));

  const [mode, setMode] = useState<Mode>('graph');
  const [status, setStatus] = useState('');
  const [picker, setPicker] = useState<NodeRequest | null>(null);

  const canvasApi = useRef<CanvasApi | null>(null);
  const saved = useSavedDoc(state.doc);
  const nodes = useNodeDefs(graph);
  const { defs } = nodes;
  const palette = usePaletteSearch(graph, setStatus);
  const validation = useGraphValidation(graph, state.doc, setStatus);
  const { gate, diagByNode, diagByPin } = validation;
  const { createNode, tidy } = useGraphEdits({ doc: state.doc, nodes, dispatch, setStatus, setPicker });

  const requestClose = async () => {
    if (saved.dirty && !await askConfirm({
      title: 'Discard unsaved changes?', danger: true, confirmLabel: 'Discard',
      message: 'Closing the Blueprint editor discards the unsaved graph changes.',
    })) return;
    onClose();
  };

  const files = useGraphFiles({
    graph, doc: state.doc, dispatch, nodes, saved, validation, setStatus,
    confirm: askConfirm, showSourceMode: () => setMode('source'),
  });

  const clipboard = useGraphClipboard(state, dispatch);
  const [menu, setMenu] = useState<{ x: number; y: number } | null>(null);

  const paneActive = useIsPaneActive();
  useBlueprintKeys({ paneActive, picker, menu, setPicker, setMenu, dispatch });

  useEffect(() => setLS('scriptName', state.doc.header.scriptName), [state.doc.header.scriptName]);

  return (
    <div className="papyrus-overlay">
      <div className="papyrus-modal glass-panel nif-modal-wide" onClick={(e) => e.stopPropagation()}>
        <PanelHeader
          mode={mode}
          onGraph={() => setMode('graph')}
          files={files}
          validation={validation}
          unavailable={unavailable}
          dirty={saved.dirty}
          canTidy={state.doc.nodes.length > 0}
          onTidy={tidy}
          onClose={requestClose}
        />

        {unavailable && (
          <div className="papyrus-warn">
            Graph bridge not available -- run the desktop app rather than the dev server.
          </div>
        )}

        <div className="bp-body">
          <PaletteList
            palette={palette}
            disabled={unavailable}
            onPick={(type) => {
              const center = canvasApi.current?.centerWorld() ?? { x: 100, y: 100 };
              void createNode(type, center.x, center.y);
            }}
          />

          <div className={`bp-stage ${gate === 'error' ? 'bp-gate-error' : ''}`}>
            {mode === 'graph' ? (
              <BlueprintCanvas
                doc={state.doc}
                defs={defs}
                selection={state.selection}
                diagByNode={diagByNode}
                diagByPin={diagByPin}
                dispatch={dispatch}
                onRequestNode={(x, y, from) => setPicker({ x, y, from })}
                apiRef={canvasApi}
                onContextMenu={(e) => setMenu({ x: e.clientX, y: e.clientY })}
              />
            ) : (
              <pre className="papyrus-output-body bp-source">{files.source || 'No source yet.'}</pre>
            )}

            {menu && (
              <CanvasMenu menu={menu} state={state} clipboard={clipboard} tidy={tidy}
                          dispatch={dispatch} onClose={() => setMenu(null)} />
            )}

            {picker && (
              <NodePicker
                palette={palette}
                onPick={(type) => void createNode(type, picker.x, picker.y, picker.from)}
                onClose={() => setPicker(null)}
              />
            )}
          </div>

          <SidePanel
            header={state.doc.header}
            diagnostics={validation.validation?.diagnostics ?? []}
            status={status}
            dispatch={dispatch}
            onFocusNode={(nodeId) => canvasApi.current?.focusNode(nodeId)}
          />
        </div>
      </div>
    </div>
  );
}
