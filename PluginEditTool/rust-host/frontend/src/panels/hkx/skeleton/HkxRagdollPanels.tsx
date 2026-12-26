import { useState } from 'react';
import {
  blockedReason, changedLimits, describeJoint, limitFieldsOf, previewLimitsOf, storedLimits,
  type LimitField, type LimitValues, type PoseBone, type PreviewReply, type RagdollConstraintRow, type RagdollView,
} from './hkxRagdollClient';
import type { RagdollSession } from './useRagdollSession';
import { fixed } from '../hkxParse';

const vector = (values?: number[]) => (values?.length ? values.map(v => fixed(v)).join(', ') : '-');
const index = (value?: number) => (value === undefined || value < 0 ? '-' : value);

export function RagdollRows({ view, session }: { view: RagdollView; session: RagdollSession }) {
  const { selection } = session;
  return (
    <>
      <div className="hkx-table-wrap">
        <table aria-label="Ragdoll bodies">
          <thead>
            <tr>
              {['Body', 'Shape', 'Bone', 'Mass', 'Centre of mass', 'Position', 'Rotation'].map(title => (
                <th key={title} scope="col">{title}</th>
              ))}
            </tr>
          </thead>
          <tbody>
            {view.bodies.map(body => {
              const shape = view.shapes?.find(s => s.id === body.shape_id);
              return (
                <tr key={body.id}>
                  <th scope="row">
                    <button className="sidebar-action-btn" aria-pressed={selection.body === body.id}
                            onClick={() => session.selectBody(body.id)}>
                      body {body.id} {body.name.trim()}
                    </button>
                  </th>
                  <td>{shape ? `${shape.kind} ${shape.id}` : (body.shape_id ?? -1) < 0 ? '-' : `shape ${body.shape_id}`}</td>
                  <td>{index(body.bone_index)}</td>
                  <td>{body.mass ? fixed(body.mass) : '-'}</td>
                  <td>{body.center_of_mass?.some(v => v !== 0) ? vector(body.center_of_mass) : '-'}</td>
                  <td>{vector(body.position)}</td>
                  <td>{vector(body.rotation)}</td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
      <ul className="hkx-list" role="list" aria-label="Ragdoll constraints">
        {view.constraints.map(c => (
          <li key={c.id}>
            <button className="sidebar-action-btn" aria-pressed={selection.constraint === c.id} data-constraint={c.id}
                    onClick={() => session.selectConstraint(c.id)}>
              constraint {c.id} ({c.kind}) {c.body_a} to {c.body_b}
            </button>
          </li>
        ))}
      </ul>
    </>
  );
}

export function PinnedConstraint({ view, session }: { view: RagdollView; session: RagdollSession }) {
  const rows = session.pinned.flatMap(id => view.constraints.filter(c => c.id === id));
  if (rows.length === 0) return null;
  const bodyName = (id: number) => `body ${id} ${view.bodies.find(b => b.id === id)?.name.trim() ?? ''}`.trim();

  return (
    <div className="hkx-table-wrap" role="region" aria-label="Pinned constraint">
      <table aria-label="Pinned constraints">
        <thead>
          <tr>
            {['Constraint', 'Bodies', 'Limits', 'Staged', 'Preview', 'Actions'].map(title => (
              <th key={title} scope="col">{title}</th>
            ))}
          </tr>
        </thead>
        <tbody>
          {rows.map(row => {
            const stored = storedLimits(row);
            const limits = limitFieldsOf(row).map(field => `${field} ${fixed(stored[field] ?? null)}`).join(', ');
            const staged = Object.entries(session.staged[row.id] ?? {}).map(([field, value]) => `${field} ${value}`).join(', ');
            const joint = session.preview?.constraints.find(j => j.constraint === row.id);
            return (
              <tr key={row.id}>
                <th scope="row">constraint {row.id} ({row.kind})</th>
                <td>{bodyName(row.body_a)} to {bodyName(row.body_b)}</td>
                <td>limits: {limits || 'none editable'}</td>
                <td>{staged ? `staged: ${staged}` : '-'}</td>
                <td>{joint ? describeJoint(joint) : '-'}</td>
                <td>
                  <button className="sidebar-action-btn"
                          onClick={() => { if (session.selection.constraint !== row.id) session.selectConstraint(row.id); }}>
                    Edit limits
                  </button>
                  <button className="sidebar-action-btn" onClick={event => {
                    event.currentTarget.closest('.hkx-tool-card')?.querySelector<HTMLElement>(`[data-constraint="${row.id}"]`)?.focus();
                    session.togglePin(row.id);
                  }}>
                    Unpin
                  </button>
                </td>
              </tr>
            );
          })}
        </tbody>
      </table>
    </div>
  );
}

export function LimitEditor({ row, session }: { row: RagdollConstraintRow; session: RagdollSession }) {
  const { draft, setDraft, previewOverrides, staged, busy } = session;
  const rowFields = limitFieldsOf(row);
  const rowOverride = previewOverrides[row.id];

  const draftValues = (): LimitValues => {
    const values: LimitValues = {};
    for (const [field, text] of Object.entries(draft) as [LimitField, string][]) {
      if (blockedReason(row, field)) continue;
      if (text.trim() !== '' && Number.isFinite(Number(text))) values[field] = Number(text);
    }
    return values;
  };

  const previewLimit = () => {
    const override = previewLimitsOf(draftValues());
    if (Object.keys(override).length > 0) session.setPreviewOverrides({ ...previewOverrides, [row.id]: override });
  };

  const stageEdit = () => {
    const changed = changedLimits(row, draftValues(), staged[row.id]);
    if (Object.keys(changed).length > 0) session.setStaged({ ...staged, [row.id]: changed });
  };

  return (
    <div className="hkx-tool-body" role="group" aria-label="Limit editing">
      {rowFields.length === 0 ? <span className="hkx-tool-note">constraint {row.id} has no editable limits</span> : null}
      {rowOverride ? (
        <span className="hkx-status" role="note" aria-label="Preview override values">
          preview override: {Object.entries(rowOverride).map(([field, value]) => `${field} ${value}`).join(', ')}
        </span>
      ) : null}
      {rowFields.map(field => {
        const blocked = blockedReason(row, field);
        return (
          <label className="hkx-field" key={field} title={field === 'friction' ? 'angular friction maximum torque; its unit is not confirmed' : undefined}>
            <span className="hkx-field-label">{field}</span>
            <input type="number" step="0.01" aria-label={field} value={draft[field] ?? ''}
                   disabled={blocked !== null} title={blocked ?? undefined}
                   onChange={e => setDraft({ ...draft, [field]: e.target.value })} />
            {blocked ? <span className="papyrus-warn" role="note" aria-label={`${field} read only`}>{field} is read only: {blocked}</span> : null}
          </label>
        );
      })}
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={busy || rowFields.length === 0} onClick={previewLimit}>
          Preview limit
        </button>
        <button className="sidebar-action-btn" disabled={busy || rowFields.length === 0} onClick={stageEdit}>
          Stage edit
        </button>
        <button className="sidebar-action-btn" aria-pressed={session.pinned.includes(row.id)}
                onClick={() => session.togglePin(row.id)}>
          Pin constraint
        </button>
      </div>
    </div>
  );
}

export function PreviewAndSave({ view, session, disabled, poseBones }: {
  view: RagdollView;
  session: RagdollSession;
  disabled: boolean;
  poseBones?: PoseBone[] | null;
}) {
  const [outPath, setOutPath] = useState('');
  const [usePose, setUsePose] = useState(false);
  const { busy, staged, stagedShapes } = session;
  const poseCount = poseBones?.length ?? 0;
  const poseMismatch = poseCount > 0 && view.poseBoneCount != null && view.poseBoneCount !== poseCount;
  const canPose = poseCount > 0 && !poseMismatch;
  const stagedCount = Object.keys(staged).length + Object.keys(stagedShapes.capsules).length +
    Object.keys(stagedShapes.materials).length;
  const overrideCount = Object.keys(session.previewOverrides).length;
  const locked = disabled || busy;

  return (
    <div className="hkx-tool-body" role="group" aria-label="Preview and save">
      <span className="hkx-status" role="note" aria-label="Edit counts">{overrideCount} preview override(s), {stagedCount} staged edit(s)</span>
      <label className="hkx-check">
        <input type="checkbox" checked={usePose && canPose} disabled={!canPose} aria-label="Pose from loaded clip"
               onChange={() => setUsePose(!usePose)} /> pose from loaded clip
      </label>
      {poseMismatch ? (
        <span className="papyrus-warn" role="note" aria-label="Pose mismatch">
          the loaded clip has {poseCount} bones but this ragdoll expects {view.poseBoneCount}, so it cannot pose it
        </span>
      ) : null}
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked}
                onClick={() => void session.simulate(usePose && canPose ? poseBones ?? undefined : undefined)}>
          Run preview
        </button>
        <button className="sidebar-action-btn" disabled={busy} onClick={session.recover}>
          Recover
        </button>
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Save output path</span>
        <input value={outPath} disabled={locked} aria-label="Save as path"
               placeholder="Save the staged edits to a new .hkx" onChange={e => setOutPath(e.target.value)} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !outPath.trim() || stagedCount === 0}
                onClick={() => void session.save(outPath.trim())}>
          Save as
        </button>
      </div>
    </div>
  );
}

export function PreviewJoints({ preview }: { preview: PreviewReply }) {
  return (
    <ul className="hkx-list" role="list" aria-label="Preview joints">
      {preview.constraints.map(joint => (
        <li key={joint.constraint} className={joint.violation > 1e-3 ? 'papyrus-warn' : undefined}>
          {describeJoint(joint)}{joint.overridden ? ' (preview override)' : ''}
        </li>
      ))}
    </ul>
  );
}
