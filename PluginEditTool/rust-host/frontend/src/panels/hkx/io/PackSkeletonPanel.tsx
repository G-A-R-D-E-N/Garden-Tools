import type { HkxHost } from '../../../core/backend';
import { describeBone, describePendingEdit, type HkxSkeletonDocument, type HkxSkeletonEditKind } from '../skeleton/hkxSkeletonDocument';
import type { PackSources } from './usePackSources';
import type { PackTask } from './usePackTask';
import { useSkeletonEdit, type SkeletonEdit } from './useSkeletonEdit';

function SkeletonEditFields({ edit, locked }: { edit: SkeletonEdit; locked: boolean }) {
  const { editKind } = edit;
  return (
    <>
      <div className="hkx-field-row">
        <div className="hkx-field">
          <span className="hkx-field-label">Edit action</span>
          <select value={editKind} disabled={locked} aria-label="Skeleton edit"
                  onChange={e => edit.setEditKind(e.target.value as HkxSkeletonEditKind)}>
            <option value="rename">Rename</option>
            <option value="reparent">Reparent</option>
            <option value="remove">Remove</option>
            <option value="set_pose">Reference pose</option>
            <option value="set_lock">Translation lock</option>
          </select>
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Bone index</span>
          <input type="number" min={0} step={1} value={edit.editBone}
                 disabled={locked} aria-label="Skeleton edit bone"
                 onChange={e => { edit.setEditBone(Number(e.target.value)); edit.setPoseText(null); }} />
        </div>
      </div>
      <div className="hkx-field-row">
        <div className="hkx-field">
          <span className="hkx-field-label">New name</span>
          <input value={edit.editName} disabled={locked || editKind !== 'rename'}
                 aria-label="Skeleton edit name" placeholder="new name"
                 onChange={e => edit.setEditName(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">New parent</span>
          <input type="number" min={-1} step={1} value={edit.editParent}
                 disabled={locked || editKind !== 'reparent'} aria-label="Skeleton edit parent"
                 onChange={e => edit.setEditParent(Number(e.target.value))} />
        </div>
      </div>
      {(['translation', 'rotation', 'scale'] as const).map(lane => (
        <div className="hkx-field" key={lane}>
          <span className="hkx-field-label">Reference {lane}</span>
          <input value={edit.poseField(lane)}
                 disabled={locked || editKind !== 'set_pose'} aria-label={`Skeleton edit ${lane}`}
                 placeholder={lane === 'rotation' ? 'x, y, z, w' : 'x, y, z'}
                 onChange={e => edit.typePose(lane, e.target.value)} />
        </div>
      ))}
      <label className="hkx-check">
        <input type="checkbox" checked={edit.editLocked} disabled={locked || editKind !== 'set_lock'}
               aria-label="Skeleton edit locked" onChange={e => edit.setEditLocked(e.target.checked)} />
        locked
      </label>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked} onClick={() => void edit.applyEdit()}>
          Apply edit
        </button>
      </div>
    </>
  );
}

function SkeletonSaveFields({ edit, document, sources, locked }: {
  edit: SkeletonEdit;
  document: HkxSkeletonDocument;
  sources: PackSources;
  locked: boolean;
}) {
  const { pending } = sources;
  const clean = pending.length === 0;
  return (
    <>
      {pending.length > 0 ? (
        <ul className="hkx-list" role="list" aria-label="Unsaved skeleton edits">
          {pending.map((entry, at) => <li key={at}>{at + 1}. {describePendingEdit(entry)}</li>)}
        </ul>
      ) : null}
      {pending.length > 0 && document.saveable === false ? (
        <div className="papyrus-warn" role="note" aria-label="Skeleton save refusal">
          These edits cannot be saved: {document.save_refusal ?? 'the writer refused them'}
        </div>
      ) : null}
      <div className="hkx-field">
        <span className="hkx-field-label">Save path</span>
        <input value={edit.saveTo} disabled={locked || clean}
               aria-label="Skeleton save path" placeholder="Save as .hkx (blank overwrites this file)"
               onChange={e => edit.setSaveTo(e.target.value)} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn"
                disabled={locked || clean || document.saveable === false}
                onClick={() => void edit.saveEdits()}>
          Save skeleton
        </button>
        <button className="sidebar-action-btn" disabled={locked || clean}
                onClick={() => void edit.discardEdits()}>
          Discard edits
        </button>
      </div>
    </>
  );
}

export default function PackSkeletonPanel({ host, sources, task, locked }: {
  host?: HkxHost;
  sources: PackSources;
  task: PackTask;
  locked: boolean;
}) {
  const edit = useSkeletonEdit(host, sources, task);
  const { skeleton, document, pending } = sources;
  return (
    <div className="hkx-tool-body">
      <div className="hkx-field">
        <span className="hkx-field-label">Skeleton file</span>
        <input value={skeleton} disabled={locked || pending.length > 0} aria-label="Skeleton path"
               placeholder="Skeleton .hkx" onChange={e => sources.typeSkeleton(e.target.value)} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !skeleton.trim() || pending.length > 0}
                onClick={() => void edit.loadDocument()}>
          Read skeleton
        </button>
      </div>
      {document ? (
        <>
          <div className="hkx-status" aria-label="Skeleton summary">
            {document.name || '(unnamed)'}: {document.bone_count} bones, roots {document.roots.join(', ') || 'none'}
          </div>
          <ul className="hkx-list" role="list" aria-label="Skeleton bones">
            {document.bones.map(entry => <li key={entry.index}>{describeBone(entry)}</li>)}
          </ul>
          <SkeletonEditFields edit={edit} locked={locked} />
          <SkeletonSaveFields edit={edit} document={document} sources={sources} locked={locked} />
          {document.diagnostics.length > 0 ? (
            <ul className="hkx-list-warn" role="list" aria-label="Skeleton diagnostics">
              {document.diagnostics.map(line => <li key={line}>{line}</li>)}
            </ul>
          ) : null}
        </>
      ) : null}
    </div>
  );
}
