import { AlertTriangle, CheckCircle2, Search, X, XCircle } from 'lucide-react';
import type { BpDiagnostic, BpDocument } from './graphModel';
import type { useGraphClipboard } from './clipboard';
import type { GraphAction, GraphState } from './graphReducer';
import type { Gate, usePaletteSearch } from './panelHooks';

type Palette = ReturnType<typeof usePaletteSearch>;
export type Mode = 'graph' | 'source';

export function PanelHeader({ mode, onGraph, files, validation, unavailable, dirty, canTidy, onTidy, onClose }: {
  mode: Mode;
  onGraph: () => void;
  files: { busy: boolean; showSource: () => void; open: () => void; save: () => void; compile: () => void };
  validation: { gate: Gate; errorCount: number; warningCount: number };
  unavailable: boolean;
  dirty: boolean;
  canTidy: boolean;
  onTidy: () => void;
  onClose: () => void;
}) {
  const { gate } = validation;
  const locked = unavailable || files.busy;
  return (
    <div className="papyrus-header">
      <div className="papyrus-title">Blueprint</div>
      <div className="papyrus-modes">
        <button className={`papyrus-mode ${mode === 'graph' ? 'active' : ''}`}
                onClick={onGraph}>Graph</button>
        <button className={`papyrus-mode ${mode === 'source' ? 'active' : ''}`}
                onClick={files.showSource} disabled={locked}>Source</button>
      </div>
      <BuildGate gate={gate} errors={validation.errorCount} warnings={validation.warningCount} />
      <div className="bp-actions">
        <button className="sidebar-action-btn" onClick={onTidy}
                disabled={!canTidy}
                title="Arrange the graph left to right along its execution flow">
          Tidy
        </button>
        <button className="sidebar-action-btn" onClick={files.open} disabled={locked}>Open</button>
        <button className="sidebar-action-btn" onClick={files.save} disabled={locked}>
          Save{dirty ? ' *' : ''}
        </button>
        <button className="sidebar-action-btn" onClick={files.compile}
                disabled={locked || gate === 'error'}
                title={gate === 'error' ? 'Fix the problems first' : 'Compile to .pex'}>
          Compile
        </button>
      </div>
      <button className="papyrus-close" onClick={onClose}><X size={18} /></button>
    </div>
  );
}

function BuildGate({ gate, errors, warnings }: { gate: Gate; errors: number; warnings: number }) {
  if (gate === 'stale') return <div className="bp-gate bp-gate-stale">checking</div>;
  if (gate === 'error') {
    return (
      <div className="bp-gate bp-gate-bad">
        <XCircle size={14} /> {errors} error{errors === 1 ? '' : 's'}
      </div>
    );
  }
  if (gate === 'warn') {
    return (
      <div className="bp-gate bp-gate-warn">
        <AlertTriangle size={14} /> {warnings} warning{warnings === 1 ? '' : 's'}
      </div>
    );
  }
  return <div className="bp-gate bp-gate-ok"><CheckCircle2 size={14} /> Compiles</div>;
}

export function PaletteList({ palette, disabled, onPick }: {
  palette: Palette;
  disabled: boolean;
  onPick: (type: string) => void;
}) {
  const { search, setSearch, entries, total } = palette;
  return (
    <div className="bp-palette">
      <div className="bp-palette-search">
        <Search size={14} />
        <input
          value={search}
          placeholder="Search nodes"
          onChange={(e) => setSearch(e.target.value)}
          disabled={disabled}
        />
      </div>
      <div className="bp-palette-list">
        {entries.map((entry) => (
          <button
            key={entry.id}
            className="bp-palette-row"
            title={entry.signature}
            onClick={() => onPick(entry.id)}
          >
            <span className="bp-palette-name">{entry.title}</span>
            <span className="bp-palette-cat">{entry.category}</span>
          </button>
        ))}
      </div>
      {total > entries.length && (
        <div className="bp-palette-more">
          {entries.length} of {total}, keep typing
        </div>
      )}
    </div>
  );
}

export function CanvasMenu({ menu, state, clipboard, tidy, dispatch, onClose }: {
  menu: { x: number; y: number };
  state: GraphState;
  clipboard: ReturnType<typeof useGraphClipboard>;
  tidy: () => void;
  dispatch: (action: GraphAction) => void;
  onClose: () => void;
}) {
  const noNodes = state.selection.nodes.length === 0;
  const act = (work: () => void) => () => { work(); onClose(); };
  return (
    <>
      <div className="bp-menu-backdrop" onPointerDown={onClose} />
      <div className="bp-menu" style={{ left: menu.x, top: menu.y }}>
        <button disabled={noNodes} onClick={act(() => clipboard.copy())}>
          Copy<span>Ctrl+C</span>
        </button>
        <button disabled={noNodes} onClick={act(() => clipboard.cut())}>
          Cut<span>Ctrl+X</span>
        </button>
        <button disabled={!clipboard.canPaste} onClick={act(() => clipboard.paste())}>
          Paste<span>Ctrl+V</span>
        </button>
        <button disabled={noNodes} onClick={act(() => clipboard.duplicate())}>
          Duplicate<span>Ctrl+D</span>
        </button>
        <div className="bp-menu-rule" />
        <button disabled={state.doc.nodes.length === 0} onClick={act(tidy)}>
          Tidy layout<span></span>
        </button>
        <div className="bp-menu-rule" />
        <button disabled={noNodes && state.selection.wires.length === 0}
                onClick={act(() => dispatch({ type: 'DELETE_SELECTION' }))}>
          Delete<span>Del</span>
        </button>
      </div>
    </>
  );
}

export function NodePicker({ palette, onPick, onClose }: {
  palette: Palette;
  onPick: (type: string) => void;
  onClose: () => void;
}) {
  return (
    <div className="bp-popover" style={{ left: 16, top: 16 }}>
      <div className="bp-popover-head">
        Add node
        <button onClick={onClose}><X size={14} /></button>
      </div>
      <input
        autoFocus
        placeholder="Search"
        onChange={(e) => palette.setSearch(e.target.value)}
      />
      <div className="bp-popover-list">
        {palette.entries.slice(0, 20).map((entry) => (
          <button key={entry.id} onClick={() => onPick(entry.id)}>
            {entry.title}
            <span>{entry.category}</span>
          </button>
        ))}
      </div>
    </div>
  );
}

export function SidePanel({ header, diagnostics, status, dispatch, onFocusNode }: {
  header: BpDocument['header'];
  diagnostics: BpDiagnostic[];
  status: string;
  dispatch: (action: GraphAction) => void;
  onFocusNode: (nodeId: string) => void;
}) {
  return (
    <div className="bp-side">
      <div className="bp-side-section">
        <label>Script name</label>
        <input
          value={header.scriptName}
          onChange={(e) =>
            dispatch({ type: 'SET_HEADER', header: { scriptName: e.target.value } })}
        />
        <label>Extends</label>
        <input
          value={header.extends ?? ''}
          placeholder="ObjectReference"
          onChange={(e) =>
            dispatch({ type: 'SET_HEADER', header: { extends: e.target.value || null } })}
        />
      </div>

      <div className="bp-side-section bp-diagnostics">
        <label>Problems</label>
        {diagnostics.length === 0 && (
          <div className="bp-diag-empty">Nothing to report.</div>
        )}
        {diagnostics.map((diagnostic, index) => (
          <button
            key={`${diagnostic.code}-${index}`}
            className={`bp-diag-row bp-diag-${diagnostic.severity}`}
            onClick={() => diagnostic.nodeId && onFocusNode(diagnostic.nodeId)}
            title={diagnostic.code}
          >
            <span className="bp-diag-code">{diagnostic.code}</span>
            <span className="bp-diag-message">{diagnostic.message}</span>
          </button>
        ))}
      </div>

      {status && <div className="bp-status">{status}</div>}
    </div>
  );
}
