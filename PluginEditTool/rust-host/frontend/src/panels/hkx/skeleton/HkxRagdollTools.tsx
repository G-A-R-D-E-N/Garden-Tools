import { useState } from 'react';
import { Activity } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import type { Impulse, PoseBone, RagdollConstraintRow, RagdollFrame, RagdollView } from './hkxRagdollClient';
import { fixed } from '../hkxParse';
import { LimitEditor, PinnedConstraint, PreviewAndSave, PreviewJoints, RagdollRows } from './HkxRagdollPanels';
import HkxRagdollShapeTools from './HkxRagdollShapeTools';
import type { RagdollScene } from './hkxRagdollScene';
import { useRagdollSession, type RagdollSession } from './useRagdollSession';

const vector = (values: number[]) => values.map(v => fixed(v)).join(', ');

function usedAxes(row: RagdollConstraintRow, side: 'a' | 'b'): [string, number | undefined][] {
  if (row.kind === 'ragdoll') {
    return side === 'a'
      ? [['twist', row.twist_axis], ['twist reference', row.twist_ref_axis], ['cone twist', row.cone_twist_axis]]
      : [['twist reference', row.twist_ref_axis], ['cone reference', row.cone_ref_axis]];
  }
  if (row.kind === 'limited_hinge') return [['hinge', row.limit_axis]];
  return [];
}

function FrameRow({ row, side, frame }: { row: RagdollConstraintRow; side: 'a' | 'b'; frame: RagdollFrame | null | undefined }) {
  const body = side === 'a' ? row.body_a : row.body_b;
  const label = `${side.toUpperCase()} (body ${body})`;
  if (!frame) {
    return (
      <tr>
        <th scope="row">{label}</th>
        <td colSpan={6}>no readable frame</td>
      </tr>
    );
  }
  const roles = usedAxes(row, side).filter(([, axis]) => axis !== undefined).map(([role, axis]) => `${role} ${'XYZ'[axis as number]}`);
  return (
    <tr>
      <th scope="row">{label}</th>
      <td>{vector(frame.pivot)}</td>
      <td>{vector(frame.world_pivot)}</td>
      {frame.axes.map((axis, i) => <td key={i}>{vector(axis)}</td>)}
      <td>{roles.join(', ') || '-'}</td>
    </tr>
  );
}

function HkxRagdollConstraintFrames({ row }: { row: RagdollConstraintRow }) {
  if (row.frame_a === undefined && row.frame_b === undefined) return null;
  return (
    <div className="hkx-table-wrap">
      <table aria-label="Constraint frames">
        <thead>
          <tr>
            {['Frame', 'Pivot (body)', 'Pivot (reference pose)', 'Axis X', 'Axis Y', 'Axis Z', 'Used as'].map(title => (
              <th key={title} scope="col">{title}</th>
            ))}
          </tr>
        </thead>
        <tbody>
          <FrameRow row={row} side="a" frame={row.frame_a} />
          <FrameRow row={row} side="b" frame={row.frame_b} />
        </tbody>
      </table>
    </div>
  );
}

const AXES = ['x', 'y', 'z'];
const BLANK = ['', '', ''];

const numbers = (texts: string[]) => texts.map(text => (text.trim() === '' ? 0 : Number(text)));
const filled = (texts: string[]) => texts.some(text => text.trim() !== '');

function HkxRagdollImpulses({ view, session, disabled }: {
  view: RagdollView;
  session: RagdollSession;
  disabled: boolean;
}) {
  const [picked, setPicked] = useState<number | null>(null);
  const [linear, setLinear] = useState<string[]>(BLANK);
  const [angular, setAngular] = useState<string[]>(BLANK);
  const { impulses, setImpulses, bodyCollision, setBodyCollision, busy, selection } = session;
  const locked = disabled || busy;
  const body = picked ?? selection.body ?? view.bodies[0]?.id ?? null;
  const valid = [...numbers(linear), ...numbers(angular)].every(Number.isFinite) && (filled(linear) || filled(angular));

  const add = () => {
    if (body === null || !valid) return;
    const push: Impulse = { body, linear: numbers(linear) };
    if (filled(angular)) push.angular = numbers(angular);
    setImpulses([...impulses, push]);
  };

  const fields = (label: string, values: string[], set: (next: string[]) => void) => (
    <div className="hkx-field">
      <span className="hkx-field-label">{label}</span>
      {AXES.map((axis, i) => (
        <input key={axis} type="number" step="any" aria-label={`${label} ${axis}`} placeholder={axis} value={values[i]}
               disabled={locked} onChange={e => set(values.map((old, at) => (at === i ? e.target.value : old)))} />
      ))}
    </div>
  );

  return (
    <div className="hkx-tool-body" role="group" aria-label="Preview forces">
      <label className="hkx-check">
        <input type="checkbox" checked={bodyCollision} disabled={locked} aria-label="Body collision"
               onChange={() => setBodyCollision(!bodyCollision)} /> body collision
      </label>
      <label className="hkx-field">
        <span className="hkx-field-label">Impulse body</span>
        <select aria-label="Impulse body" value={body ?? ''} disabled={locked} onChange={e => setPicked(Number(e.target.value))}>
          {view.bodies.map(b => <option key={b.id} value={b.id}>{b.id}: {b.name.trim()}</option>)}
        </select>
      </label>
      {fields('linear impulse', linear, setLinear)}
      {fields('angular impulse', angular, setAngular)}
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || body === null || !valid} onClick={add}>Add impulse</button>
      </div>
      {impulses.length > 0 ? (
        <ul className="hkx-list" role="list" aria-label="Preview impulses">
          {impulses.map((push, i) => (
            <li key={i}>
              body {push.body} linear {push.linear.join(', ')}{push.angular ? ` angular ${push.angular.join(', ')}` : ''}
              <button className="sidebar-action-btn" disabled={locked}
                      onClick={() => setImpulses(impulses.filter((_, at) => at !== i))}>
                Remove impulse {i + 1}
              </button>
            </li>
          ))}
        </ul>
      ) : null}
    </div>
  );
}

interface Props {
  host?: HkxHost;
  disabled: boolean;
  onScene?: (scene: RagdollScene | null) => void;
  poseBones?: PoseBone[] | null;
  initialPath?: string;
}

export default function HkxRagdollTools({ host, disabled, onScene, poseBones, initialPath = '' }: Props) {
  const [pathOverride, setPathOverride] = useState<string | null>(null);
  const path = pathOverride ?? initialPath;
  const setPath = (next: string) => setPathOverride(next);
  const session = useRagdollSession(host, onScene);
  const { view, selection, overlays, preview, notice, error, busy } = session;
  const locked = disabled || busy;
  const row = view?.constraints.find(c => c.id === selection.constraint) ?? null;

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Activity size={13} /> Ragdoll limits and preview</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Ragdoll file (.hkx)</span>
          <input value={path} disabled={locked} aria-label="Ragdoll path"
                 placeholder="Path to a ragdoll .hkx" onChange={e => setPath(e.target.value)} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={locked || !path.trim()} onClick={() => void session.load(path.trim())}>
            Load ragdoll
          </button>
        </div>
      </div>

      <div className="hkx-action-row" role="group" aria-label="Overlays">
        {(['skeleton', 'mesh', 'ragdoll'] as const).map(key => (
          <label className="hkx-check" key={key} title={key === 'mesh' ? 'The HKX viewport has no mesh data to draw' : undefined}>
            <input type="checkbox" checked={overlays[key]} disabled={key === 'mesh'}
                   onChange={() => session.toggle(key)} /> {key} overlay
          </label>
        ))}
      </div>

      {view ? <RagdollRows view={view} session={session} /> : null}
      {view ? (
        <HkxRagdollShapeTools key={`shapes-${session.loadCount}`} view={view} staged={session.stagedShapes} busy={busy}
                              onStage={session.setStagedShapes} />
      ) : null}
      {view ? <PinnedConstraint view={view} session={session} /> : null}
      {row ? <LimitEditor row={row} session={session} /> : null}
      {row ? <HkxRagdollConstraintFrames row={row} /> : null}
      {view ? <HkxRagdollImpulses key={`impulses-${session.loadCount}`} view={view} session={session} disabled={disabled} /> : null}
      {view ? <PreviewAndSave view={view} session={session} disabled={disabled} poseBones={poseBones} /> : null}
      {preview ? <PreviewJoints preview={preview} /> : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}
