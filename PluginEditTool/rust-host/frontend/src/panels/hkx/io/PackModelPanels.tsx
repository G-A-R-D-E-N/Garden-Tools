import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import HkxMapperEditor from '../behavior/HkxMapperEditor';
import HkxBehaviorEditor from '../behavior/HkxBehaviorEditor';
import { describeBehavior, describeBehaviorModel, describeModelNode, readBehavior, readBehaviorModel, type HkxBehaviorGraph, type HkxBehaviorModel } from '../behavior/hkxBehaviorGraph';
import { describeConstraint, describeRagdoll, readRagdoll, type HkxRagdoll } from '../skeleton/hkxRagdoll';
import { describeMapperRow, describeMappers, readMappers, type HkxMapperFile } from '../behavior/hkxMappers';
import { fixed } from '../hkxParse';
import type { PackSources } from './usePackSources';
import type { PackTask } from './usePackTask';

interface PanelProps {
  host?: HkxHost;
  sources: PackSources;
  task: PackTask;
  locked: boolean;
}

function TypedGraph({ model }: { model: HkxBehaviorModel }) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Typed graph nodes">
        {model.nodes.map((node, at) => <li key={node.object}>{describeModelNode(model, node, at)}</li>)}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Typed graph events">
        {model.events.map((event, at) => <li key={`${at}:${event.name}`}>event {at}: {event.name}</li>)}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Typed graph variables">
        {model.variables.map((variable, at) => <li key={`${at}:${variable.name}`}>variable {at}: {variable.name}</li>)}
      </ul>
      {model.diagnostics.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Typed graph diagnostics">
          {model.diagnostics.map(line => <li key={line}>{line}</li>)}
        </ul>
      ) : null}
    </>
  );
}

function BehaviorLinks({ graph }: { graph: HkxBehaviorGraph }) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Behavior nodes">
        {graph.nodes.map(node => (
          <li key={node.object}>
            object {node.object}: {node.class_name} · {node.size} bytes · out {node.references_out} in {node.references_in}
            {node.layout_known ? '' : ' (no layout)'}
          </li>
        ))}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Behavior links">
        {graph.links.map(link => (
          <li key={`${link.from}:${link.to}:${link.member}`}>
            {link.from} to {link.to} via {link.member || '(unnamed member)'}
          </li>
        ))}
      </ul>
      {graph.diagnostics.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Behavior diagnostics">
          {graph.diagnostics.map(line => <li key={line}>{line}</li>)}
        </ul>
      ) : null}
    </>
  );
}

export function PackBehaviorPanel({ host, sources, task, locked }: PanelProps) {
  const { path, graph, setGraph, model, setModel } = sources;

  const readModel = async () => {
    if (!host || !path.trim()) return;
    await task.load(() => readBehaviorModel(host, path.trim(), 2000), setModel, describeBehaviorModel);
  };

  const readGraph = async () => {
    if (!host || !path.trim()) return;
    await task.load(() => readBehavior(host, path.trim(), 200), setGraph, describeBehavior);
  };

  return (
    <div className="hkx-tool-body">
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !path.trim()}
                onClick={() => void readGraph()}>
          Read behavior
        </button>
        <button className="sidebar-action-btn" disabled={locked || !path.trim()}
                onClick={() => void readModel()}>
          Read typed graph
        </button>
      </div>
      <HkxBehaviorEditor host={host} path={path.trim()} disabled={locked} />
      {model ? <TypedGraph model={model} /> : null}
      {graph ? <BehaviorLinks graph={graph} /> : null}
    </div>
  );
}

function RagdollLoaded({ ragdoll }: { ragdoll: HkxRagdoll }) {
  return (
    <>
      <div className="hkx-status" aria-label="Ragdoll skeletons">
        physics skeleton {ragdoll.skeleton ? `${ragdoll.skeleton.name} (${ragdoll.skeleton.bone_count} bones)` : 'none'},
        {' '}animation skeleton {ragdoll.animation_skeleton ? `${ragdoll.animation_skeleton.name} (${ragdoll.animation_skeleton.bone_count} bones)` : 'none'}
      </div>
      <ul className="hkx-list" role="list" aria-label="Ragdoll bodies">
        {(ragdoll.bodies ?? []).map(body => (
          <li key={body.id}>
            {body.id}: {body.name || '(unnamed)'} shape {body.shape_id}, bone {body.bone_index}, mass {fixed(body.mass)}
          </li>
        ))}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Ragdoll constraints">
        {(ragdoll.constraints ?? []).map(constraint => <li key={constraint.id}>{describeConstraint(constraint)}</li>)}
      </ul>
      {(ragdoll.validation ?? []).length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Ragdoll validation">
          {(ragdoll.validation ?? []).map(finding => (
            <li key={`${finding.where}:${finding.message}`}>{finding.level} {finding.where}: {finding.message}</li>
          ))}
        </ul>
      ) : null}
    </>
  );
}

export function PackRagdollPanel({ host, sources, task, locked }: PanelProps) {
  const { path, ragdoll, setRagdoll } = sources;

  const readRagdollFile = async () => {
    if (!host || !path.trim()) return;
    await task.load(() => readRagdoll(host, path.trim(), 2000), setRagdoll, describeRagdoll);
  };

  return (
    <div className="hkx-tool-body">
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !path.trim()}
                onClick={() => void readRagdollFile()}>
          Read ragdoll
        </button>
      </div>
      {ragdoll ? (
        <>
          {ragdoll.loaded ? <RagdollLoaded ragdoll={ragdoll} /> : null}
          {ragdoll.findings.length > 0 ? (
            <ul className="hkx-list-warn" role="list" aria-label="Ragdoll load findings">
              {ragdoll.findings.map(finding => (
                <li key={finding.message}>{finding.severity}: {finding.message}{finding.hint ? ` ${finding.hint}` : ''}</li>
              ))}
            </ul>
          ) : null}
        </>
      ) : null}
    </div>
  );
}

function MapperList({ mappers }: { mappers: HkxMapperFile['mappers'] }) {
  return mappers.map(mapper => (
    <div className="hkx-tool-body" key={mapper.object_index}>
      <div className="hkx-status" aria-label="Mapper summary">
        object {mapper.object_index}: {mapper.skeleton_a.name} ({mapper.skeleton_a.bone_count} bones) to{' '}
        {mapper.skeleton_b.name} ({mapper.skeleton_b.bone_count} bones), type {mapper.mapping_type},
        {' '}{mapper.unmapped_bones.length} unmapped bones{mapper.keep_unmapped_local ? ', unmapped bones keep local pose' : ''}
      </div>
      <ul className="hkx-list" role="list" aria-label="Mapper rows">
        {mapper.rows.map((row, at) => <li key={`${at}:${row.bone_a}:${row.bone_b}`}>{describeMapperRow(row)}</li>)}
      </ul>
      <ul className="hkx-list" role="list" aria-label="Mapper chains">
        {mapper.chains.map((chain, at) => (
          <li key={`${at}:${chain.start_bone_a}`}>
            chain A {chain.start_bone_a} to {chain.end_bone_a}, B {chain.start_bone_b} to {chain.end_bone_b}
          </li>
        ))}
      </ul>
    </div>
  ));
}

export function PackMapperPanel({ host, sources, task, locked }: PanelProps) {
  const [recompute, setRecompute] = useState(false);
  const { path, mapperFile, setMapperFile } = sources;

  const readMapperFile = async () => {
    if (!host || !path.trim()) return;
    await task.load(() => readMappers(host, path.trim(), recompute, 2000), setMapperFile, describeMappers);
  };

  return (
    <div className="hkx-tool-body">
      <label className="hkx-check">
        <input type="checkbox" checked={recompute} disabled={locked}
               onChange={e => setRecompute(e.target.checked)} />
        recompute rows from the reference poses
      </label>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={locked || !path.trim()}
                onClick={() => void readMapperFile()}>
          Read mappers
        </button>
      </div>
      {mapperFile ? <MapperList mappers={mapperFile.mappers} /> : null}
      {mapperFile ? (
        <HkxMapperEditor host={host} path={path.trim()} sourceSha={mapperFile.source_sha256 ?? ''}
                         mapperCount={mapperFile.mapper_count} disabled={locked}
                         onNotice={task.setNotice} onError={task.setError} />
      ) : null}
    </div>
  );
}
