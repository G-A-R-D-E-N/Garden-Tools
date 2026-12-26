import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import { describeReference, type HkxObjectView } from './hkxObjects';
import { describeRootMotion, readRootMotion } from '../animation/hkxRootMotion';
import { describeProject, readProjectIndex, type HkxProjectIndex } from './hkxProjectIndex';
import type { PackSources } from './usePackSources';
import type { PackTask } from './usePackTask';

export function PackObjectsPanel({ view, chosen, onChoose }: {
  view: HkxObjectView | null;
  chosen: number;
  onChoose: (at: number) => void;
}) {
  if (!view) return null;
  const object = view.objects.length > 0 ? view.objects[Math.min(chosen, view.objects.length - 1)] : null;
  return (
    <div className="hkx-tool-body">
      <ul className="hkx-list" role="list" aria-label="Packfile objects">
        {view.objects.map((entry, at) => (
          <li key={`${entry.index}:${entry.offset}`}>
            <button className={at === chosen ? 'sidebar-action-btn active' : 'sidebar-action-btn'} onClick={() => onChoose(at)}>
              {entry.index}: {entry.class_name || '(unnamed)'} @0x{entry.offset.toString(16)} · {entry.size} bytes
              {entry.layout_known ? '' : ' (no layout)'}
            </button>
          </li>
        ))}
      </ul>
      {object ? (
        <div className="hkx-tool-body">
          <div className="hkx-status" aria-label="Object detail">
            {object.class_name} · signature 0x{object.signature.toString(16)} · {object.fields.length} fields ·{' '}
            {object.references.length} references
          </div>
          <ul className="hkx-list" role="list" aria-label="Object fields">
            {object.fields.map(field => (
              <li key={field.name}>{field.name} at {field.offset} ({field.size} bytes): {field.hex || '(empty)'}</li>
            ))}
          </ul>
          <ul className="hkx-list" role="list" aria-label="Object references">
            {object.references.map(reference => (
              <li key={`${reference.source}:${reference.target_offset}`}>{describeReference(reference)}</li>
            ))}
          </ul>
        </div>
      ) : null}
      {view.diagnostics.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Packfile diagnostics">
          {view.diagnostics.map(line => <li key={line}>{line}</li>)}
        </ul>
      ) : null}
    </div>
  );
}

export function PackRootMotionPanel({ host, sources, task, locked }: {
  host?: HkxHost;
  sources: PackSources;
  task: PackTask;
  locked: boolean;
}) {
  const [bone, setBone] = useState(0);
  const { skeleton, animation, motion, setMotion, pending } = sources;

  const readMotion = async () => {
    if (!host || !skeleton.trim() || !animation.trim()) return;
    await task.load(() => readRootMotion(host, skeleton.trim(), animation.trim(), bone, 64), setMotion, describeRootMotion);
  };

  return (
    <div className="hkx-tool-body">
      <div className="hkx-field">
        <span className="hkx-field-label">Skeleton file</span>
        <input value={skeleton} disabled={locked || pending.length > 0} aria-label="Root motion skeleton"
               placeholder="Skeleton .hkx" onChange={e => sources.typeSkeleton(e.target.value)} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Animation clip</span>
        <input value={animation} disabled={locked} aria-label="Root motion clip"
               placeholder="Animation .hkx" onChange={e => sources.typeAnimation(e.target.value)} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Bone index</span>
        <input type="number" min={0} step={1} value={bone}
               disabled={locked} aria-label="Root motion bone"
               onChange={e => setBone(Number(e.target.value))} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !skeleton.trim() || !animation.trim()}
                onClick={() => void readMotion()}>
          Read root motion
        </button>
      </div>
      {motion ? (
        <ul className="hkx-list" role="list" aria-label="Root motion samples">
          <li>
            {motion.bone_name} on track {motion.track}: {motion.frame_count} frames, {motion.duration.toFixed(3)} s,
            velocity {motion.velocity.map(value => value.toFixed(3)).join(', ')}
          </li>
          {motion.samples.map(sample => (
            <li key={sample.frame}>
              frame {sample.frame} at {sample.time.toFixed(3)} s: {sample.translation.map(v => v.toFixed(3)).join(', ')}
              {sample.frame > 0 ? ` (+${sample.delta.map(v => v.toFixed(3)).join(', ')})` : ''}
            </li>
          ))}
        </ul>
      ) : null}
    </div>
  );
}

function ProjectIndexLists({ index }: { index: HkxProjectIndex }) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Project files">
        {index.files.map(file => (
          <li key={file.name}>
            {file.name}: {file.object_count} objects, {file.behavior_objects} behavior,{' '}
            {file.animation_objects} animation, {file.skeleton_objects} skeleton
          </li>
        ))}
      </ul>
      {index.duplicates.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Project duplicates">
          {index.duplicates.map(group => <li key={group.join('|')}>same behavior bytes: {group.join(', ')}</li>)}
        </ul>
      ) : null}
      {index.unreadable.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Project unreadable">
          {index.unreadable.map(entry => <li key={entry.name}>{entry.name}: {entry.error}</li>)}
        </ul>
      ) : null}
      {index.diagnostics.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Project diagnostics">
          {index.diagnostics.map(line => <li key={line}>{line}</li>)}
        </ul>
      ) : null}
    </>
  );
}

export function PackProjectPanel({ host, task, locked }: { host?: HkxHost; task: PackTask; locked: boolean }) {
  const [root, setRoot] = useState('');
  const [query, setQuery] = useState('');
  const [index, setIndex] = useState<HkxProjectIndex | null>(null);

  const readIndex = async () => {
    if (!host || !root.trim()) return;
    await task.load(() => readProjectIndex(host, root.trim(), query, 400), setIndex, describeProject);
  };

  return (
    <div className="hkx-tool-body">
      <div className="hkx-field">
        <span className="hkx-field-label">Project root folder</span>
        <input value={root} disabled={locked} aria-label="Project root"
               placeholder="Folder to scan" onChange={e => setRoot(e.target.value)} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Filter query</span>
        <input value={query} disabled={locked} aria-label="Project query"
               placeholder="name or class filter" onChange={e => setQuery(e.target.value)} />
      </div>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !root.trim()}
                onClick={() => void readIndex()}>
          Read index
        </button>
      </div>
      {index ? <ProjectIndexLists index={index} /> : null}
    </div>
  );
}
