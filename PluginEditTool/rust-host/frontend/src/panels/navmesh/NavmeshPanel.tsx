import { useMemo, useRef, useState } from 'react';
import type { PointerEvent as ReactPointerEvent, WheelEvent as ReactWheelEvent } from 'react';
import { Route, X, XCircle } from 'lucide-react';
import { getCell } from '../../core/backend';
import {
  auditSummary, describeTriangle, doorTriangles, edgeSegments, findingLabel, findingTriangles, fitView,
  hasUnnamedFlags, loadAudit, loadGeometry, loadNavmeshInfo, panView, trianglePoints, viewBoxText, zoomView,
  type AuditKind, type AuditResult, type NavmeshGeometry, type NavmeshInfo, type View,
} from './navmeshModel';
import '../papyrus/PapyrusPanel.css';
import './NavmeshPanel.css';

const DEFAULT_ASPECT = 1.6;

function errorText(e: unknown): string {
  return e instanceof Error ? e.message : String(e);
}

function triangleClasses(triangle: NavmeshGeometry['triangles'][number], door: boolean, mark: AuditKind | undefined, selected: boolean) {
  const classes = ['navmesh-tri'];
  if (hasUnnamedFlags(triangle)) classes.push('navmesh-tri-flags');
  if (door) classes.push('navmesh-tri-door');
  if (mark === 'island') classes.push('navmesh-tri-island');
  else if (mark) classes.push('navmesh-tri-problem');
  if (selected) classes.push('navmesh-tri-selected');
  return classes.join(' ');
}

function useNavmeshView() {
  const [view, setView] = useState<View>({ x: 0, y: 0, w: 100 * DEFAULT_ASPECT, h: 100 });
  const drag = useRef<{ x: number; y: number; moved: boolean } | null>(null);
  const svgRef = useRef<SVGSVGElement | null>(null);

  const aspect = () => {
    const rect = svgRef.current?.getBoundingClientRect();
    return rect && rect.width > 0 && rect.height > 0 ? rect.width / rect.height : DEFAULT_ASPECT;
  };

  const worldPoint = (clientX: number, clientY: number): [number, number] | null => {
    const rect = svgRef.current?.getBoundingClientRect();
    if (!rect || rect.width <= 0 || rect.height <= 0) return null;
    return [view.x + ((clientX - rect.left) / rect.width) * view.w, view.y + ((clientY - rect.top) / rect.height) * view.h];
  };

  const onWheel = (event: ReactWheelEvent<SVGSVGElement>) => {
    const at = worldPoint(event.clientX, event.clientY) ?? [view.x + view.w / 2, view.y + view.h / 2];
    setView(zoomView(view, event.deltaY < 0 ? 1.25 : 0.8, at[0], at[1]));
  };

  const onPointerDown = (event: ReactPointerEvent<SVGSVGElement>) => {
    drag.current = { x: event.clientX, y: event.clientY, moved: false };
    event.currentTarget.setPointerCapture?.(event.pointerId);
  };

  const onPointerMove = (event: ReactPointerEvent<SVGSVGElement>) => {
    const start = drag.current;
    const rect = svgRef.current?.getBoundingClientRect();
    if (!start || !rect || rect.width <= 0) return;
    const dx = event.clientX - start.x;
    const dy = event.clientY - start.y;
    if (!start.moved && Math.abs(dx) + Math.abs(dy) < 4) return;
    start.moved = true;
    drag.current = { x: event.clientX, y: event.clientY, moved: true };
    setView(panView(view, (dx / rect.width) * view.w, (dy / rect.height) * view.h));
  };

  const dragged = () => !!drag.current?.moved;

  const onPointerUp = () => { if (!drag.current?.moved) drag.current = null; };
  const fit = (vertices: NavmeshGeometry['vertices']) => setView(fitView(vertices, aspect()));

  return { view, svgRef, fit, onWheel, onPointerDown, onPointerMove, onPointerUp, dragged };
}

type NavmeshCanvas = ReturnType<typeof useNavmeshView>;

function useNavmeshAudit(cell: ReturnType<typeof getCell>, setError: (error: string) => void) {
  const [scope, setScope] = useState('');
  const [audit, setAudit] = useState<AuditResult | null>(null);
  const [auditing, setAuditing] = useState(false);
  const auditSeq = useRef(0);

  const reset = () => {
    auditSeq.current++;
    setAudit(null);
    setAuditing(false);
  };

  const run = async (target: string, busy: boolean) => {
    if (busy || !cell || !target) return;
    const seq = ++auditSeq.current;
    setAuditing(true);
    setError('');
    try {
      const result = await loadAudit(cell, target);
      if (seq === auditSeq.current) setAudit(result);
    } catch (e) {
      if (seq !== auditSeq.current) return;
      setAudit(null);
      setError('Audit failed: ' + errorText(e));
    } finally {
      if (seq === auditSeq.current) setAuditing(false);
    }
  };

  return { scope, setScope, audit, auditing, reset, run };
}

function useNavmeshLoader(
  cell: ReturnType<typeof getCell>,
  fit: NavmeshCanvas['fit'],
  setError: (error: string) => void,
  resetAudit: () => void,
) {
  const [cellId, setCellId] = useState('');
  const [navmeshId, setNavmeshId] = useState('');
  const [info, setInfo] = useState<NavmeshInfo | null>(null);
  const [geometry, setGeometry] = useState<NavmeshGeometry | null>(null);
  const [selected, setSelected] = useState<number | null>(null);
  const [loading, setLoading] = useState(false);
  const [loadedCell, setLoadedCell] = useState('');
  const loadSeq = useRef(0);

  const openMesh = async (navmesh: string, triangle: number | null = null, direct = false) => {
    if (!cell) return;
    const seq = ++loadSeq.current;
    setLoading(true);
    setError('');
    try {
      const loaded = await loadGeometry(cell, navmesh);
      if (seq !== loadSeq.current) return;
      if (direct) {
        resetAudit();
        setInfo(null);
        setLoadedCell('');
      }
      setGeometry(loaded);
      setSelected(triangle);
      fit(loaded.vertices);
    } catch (e) {
      if (seq === loadSeq.current) setError('Could not read navmesh: ' + errorText(e));
    } finally {
      if (seq === loadSeq.current) setLoading(false);
    }
  };

  const loadCell = async (busy: boolean) => {
    const target = cellId.trim();
    if (busy || !cell || !target) return;
    const seq = ++loadSeq.current;
    resetAudit();
    setLoading(true);
    setError('');
    try {
      const loaded = await loadNavmeshInfo(cell, target);
      if (seq !== loadSeq.current) return;
      setInfo(loaded);
      setLoadedCell(target);
      const first = loaded.navmeshes.find(entry => !entry.error);
      if (first) await openMesh(first.formKey);
      else {
        setGeometry(null);
        setLoading(false);
      }
    } catch (e) {
      if (seq !== loadSeq.current) return;
      setInfo(null);
      setGeometry(null);
      setError('Could not read cell: ' + errorText(e));
      setLoading(false);
    }
  };

  const openNavmesh = async (busy: boolean) => {
    const target = navmeshId.trim();
    if (busy || !cell || !target) return;
    const known = info?.navmeshes.find(entry => entry.formKey.toLowerCase() === target.toLowerCase());
    await openMesh(known?.formKey ?? target, null, !known);
  };

  const pickTriangle = (index: number) => setSelected(index);

  return {
    cellId, setCellId, navmeshId, setNavmeshId, info, geometry, selected, loading, loadedCell,
    openMesh, openNavmesh, loadCell, pickTriangle,
  };
}

function NavmeshStage({ geometry, info, busy, selected, audit, canvas, onPick }: {
  geometry: NavmeshGeometry | null;
  info: NavmeshInfo | null;
  busy: boolean;
  selected: number | null;
  audit: AuditResult | null;
  canvas: NavmeshCanvas;
  onPick: (index: number) => void;
}) {
  const { view, svgRef, onWheel, onPointerDown, onPointerMove, onPointerUp } = canvas;
  const doors = useMemo(() => (geometry ? doorTriangles(geometry) : new Set<number>()), [geometry]);
  const segments = useMemo(() => (geometry ? edgeSegments(geometry) : []), [geometry]);
  const marked = useMemo(
    () => (geometry && audit ? findingTriangles(audit.items, geometry.navmesh) : new Map<number, AuditKind>()),
    [geometry, audit],
  );
  const pick = (index: number) => { if (!canvas.dragged()) onPick(index); };

  return (
    <div className="navmesh-stage">
      {!geometry && (
        <div className="navmesh-empty">
          {info && info.navmeshes.length === 0 ? 'This cell has no navmesh.' : busy ? 'Reading navmesh…' : 'Load a cell to draw its navmesh.'}
        </div>
      )}
      {geometry && (
        <svg ref={svgRef} className="navmesh-svg" viewBox={viewBoxText(view)} data-testid="navmesh-svg"
             onWheel={onWheel} onPointerDown={onPointerDown} onPointerMove={onPointerMove}
             onPointerUp={onPointerUp}>
          {geometry.triangles.map(triangle => {
            const points = trianglePoints(geometry, triangle);
            if (!points) return null;
            const mark = marked.get(triangle.index);
            const classes = triangleClasses(triangle, doors.has(triangle.index), mark, selected === triangle.index);
            return (
              <polygon key={triangle.index} className={classes} points={points}
                       data-testid={`tri-${triangle.index}`} onClick={() => pick(triangle.index)} />
            );
          })}
          {segments.map(segment => (
            <line key={`${segment.triangle}-${segment.edge}`} className={`navmesh-edge navmesh-edge-${segment.kind}`}
                  x1={segment.x1} y1={segment.y1} x2={segment.x2} y2={segment.y2} />
          ))}
        </svg>
      )}
      <div className="navmesh-legend">
        <span className="navmesh-chip navmesh-chip-door">door</span>
        <span className="navmesh-chip navmesh-chip-flags">other flag bits set</span>
        <span className="navmesh-chip navmesh-chip-island">island</span>
        <span className="navmesh-chip navmesh-chip-problem">seam or broken link</span>
        <span className="navmesh-chip navmesh-chip-open">free edge</span>
        <span className="navmesh-chip navmesh-chip-link">edge link</span>
      </div>
    </div>
  );
}

function TriangleDetails({ geometry, selected }: { geometry: NavmeshGeometry | null; selected: number | null }) {
  const details = useMemo(
    () => (geometry && selected !== null ? describeTriangle(geometry, selected) : null),
    [geometry, selected],
  );

  return (
    <div className="navmesh-section">
      <div className="navmesh-heading">Triangle</div>
      {!details && <div className="navmesh-hint">Click a triangle to see its edges, flags and doors.</div>}
      {details && (
        <div data-testid="triangle-details">
          <div>Triangle {details.index}</div>
          <div>Flags {details.flagsHex}, traversal {details.traversalHex}, clearance {details.clearance}</div>
          {details.flagNames.length > 0 && <div>Flags: {details.flagNames.join(', ')}</div>}
          {details.cover.map(line => <div key={line}>Cover {line}</div>)}
          {details.edges.map(edge => (
            <div key={edge.edge} className="navmesh-edge-row">
              Edge {edge.edge} (vertex {edge.from} to {edge.to}): {edge.text}
            </div>
          ))}
          {details.doors.map(door => <div key={door}>Door {door}</div>)}
        </div>
      )}
    </div>
  );
}

function AuditSection({ scope, setScope, audit, disabled, onRun, onOpen }: {
  scope: string;
  setScope: (scope: string) => void;
  audit: AuditResult | null;
  disabled: boolean;
  onRun: () => void;
  onOpen: (navmesh: string, triangle: number) => void;
}) {
  return (
    <div className="navmesh-section">
      <div className="navmesh-heading">Audit</div>
      <div className="navmesh-audit-row">
        <input className="navmesh-input" value={scope} onChange={e => setScope(e.target.value)}
               placeholder="Worldspace or cell (defaults to the loaded cell)…"
               onKeyDown={e => { if (e.key === 'Enter') onRun(); }} />
        <button className="papyrus-run" onClick={onRun} disabled={disabled}>Audit</button>
      </div>
      {audit && (
        <div data-testid="audit-result">
          <div className="navmesh-hint">{auditSummary(audit)}</div>
          {audit.truncated && <div className="navmesh-hint">Showing the first {audit.items.length} of {audit.total} findings.</div>}
          <div className="navmesh-findings">
            {audit.items.map((finding, index) => (
              <button key={index} className="navmesh-finding" onClick={() => onOpen(finding.navmesh, finding.triangle)}>
                {finding.navmesh} triangle {finding.triangle}: {findingLabel(finding)}
              </button>
            ))}
          </div>
        </div>
      )}
    </div>
  );
}

export default function NavmeshPanel({ onClose }: { onClose: () => void }) {
  const cell = getCell();
  const [error, setError] = useState('');
  const canvas = useNavmeshView();
  const { scope, setScope, audit, auditing, reset, run } = useNavmeshAudit(cell, setError);
  const {
    cellId, setCellId, navmeshId, setNavmeshId, info, geometry, selected, loading, loadedCell,
    openMesh, openNavmesh, loadCell, pickTriangle,
  } = useNavmeshLoader(cell, canvas.fit, setError, reset);
  const busy = loading || auditing;
  const auditTarget = scope.trim() || loadedCell;

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel navmesh-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Route size={16} /> Navmesh viewer</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!cell && <div className="papyrus-warn">Cell bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="navmesh-toolbar">
          <input className="navmesh-input" value={cellId} onChange={e => setCellId(e.target.value)}
                 placeholder="Cell FormKey or EditorID…" onKeyDown={e => { if (e.key === 'Enter') loadCell(busy); }} />
          <button className="papyrus-run" onClick={() => loadCell(busy)} disabled={busy || !cell || !cellId.trim()}>Load</button>
          <input className="navmesh-input" value={navmeshId} onChange={e => setNavmeshId(e.target.value)}
                 placeholder="Navmesh FormKey…" onKeyDown={e => { if (e.key === 'Enter') openNavmesh(busy); }} />
          <button className="papyrus-run" onClick={() => openNavmesh(busy)} disabled={busy || !cell || !navmeshId.trim()}>
            Open navmesh
          </button>
          {info && info.navmeshes.length > 0 && (
            <select className="navmesh-select" value={geometry?.navmesh ?? ''} aria-label="Navmesh"
                    onChange={e => openMesh(e.target.value)}>
              {info.navmeshes.map(entry => (
                <option key={entry.formKey} value={entry.formKey} disabled={!!entry.error}>
                  {entry.formKey}{entry.triangleCount !== undefined ? ` (${entry.triangleCount} triangles)` : ''}
                </option>
              ))}
            </select>
          )}
          <button className="papyrus-run" onClick={() => geometry && canvas.fit(geometry.vertices)}
                  disabled={!geometry}>Fit</button>
        </div>

        {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}

        <div className="navmesh-body">
          <NavmeshStage geometry={geometry} info={info} busy={busy} selected={selected} audit={audit}
                        canvas={canvas} onPick={pickTriangle} />

          <div className="navmesh-side">
            <TriangleDetails geometry={geometry} selected={selected} />
            <AuditSection scope={scope} setScope={setScope} audit={audit} disabled={busy || !cell || !auditTarget}
                          onRun={() => run(auditTarget, busy)} onOpen={openMesh} />
          </div>
        </div>
      </div>
    </div>
  );
}
