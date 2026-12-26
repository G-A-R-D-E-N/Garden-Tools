import { useState } from 'react';
import {
  describeSkinBinding, describeSkinReport, readInfluencedBy, readSkinBinding, readSkinReport, type SkinFinding,
} from './skinToolsClient';
import { message } from './skinToolsShared';
import type { SkinEditor } from './useSkinEditor';

export function InfluencesTab({ skin }: { skin: SkinEditor }) {
  const { block, bones, vertex, influences, setRow, idle, load, apply } = skin;
  const chosen = influences.filter(value => value.bone >= 0 && value.weight > 0);

  return (
    <div className="nif-editor-actions">
      <button className="sidebar-action-btn" disabled={idle} onClick={() => void load(block, vertex)}>
        Read influences
      </button>
      {influences.map((value, at) => (
        <span key={at} className="nif-vc-colour">
          <select className="nif-in" value={value.bone} disabled={idle} aria-label={`Influence ${at} bone`}
                  onChange={e => setRow(at, { bone: Number(e.target.value) })}>
            <option value={-1}>bone…</option>
            {bones.map((name, index) => <option key={index} value={index}>{name || `bone ${index}`}</option>)}
          </select>
          <input className="nif-in nif-num" type="number" min={0} max={1} step={0.05} value={value.weight}
                 disabled={idle} aria-label={`Influence ${at} weight`}
                 onChange={e => setRow(at, { weight: Number(e.target.value) })} />
        </span>
      ))}
      <button className="sidebar-action-btn" disabled={idle || chosen.length === 0}
              onClick={() => void apply({
                kind: 'set_influences', block, vertex,
                influences: chosen.map(value => ({ bone: value.bone, weight: value.weight })),
              })}>
        Set influences
      </button>
    </div>
  );
}

export function BoneTab({ skin }: { skin: SkinEditor }) {
  const {
    nif, nifPath, block, bones, boneIndex, setBoneIndex, fromBone, setFromBone, toBone, setToBone, idle,
    setNotice, setError, apply,
  } = skin;
  const [minimum, setMinimum] = useState(0.01);
  const [keepSource, setKeepSource] = useState(false);
  const copyOk = fromBone >= 0 && toBone >= 0 && fromBone !== toBone && fromBone < bones.length && toBone < bones.length;
  const bonesOk = bones.length > 1;

  return (
    <>
      <div className="nif-editor-actions">
        <select className="nif-in" value={boneIndex} disabled={idle || !bonesOk} aria-label="Skin tools bone"
                onChange={e => setBoneIndex(Number(e.target.value))}>
          {bones.map((name, index) => <option key={index} value={index}>{name || `bone ${index}`}</option>)}
        </select>
        <input className="nif-in nif-num" type="number" min={0} max={1} step={0.01} value={minimum}
               disabled={idle} aria-label="Skin tools minimum" title="Smallest weight the bone must carry"
               onChange={e => setMinimum(Number(e.target.value))} />
        <button className="sidebar-action-btn" disabled={idle || !bonesOk}
                onClick={() => void (async () => {
                  try {
                    const found = await readInfluencedBy(nif, nifPath, block, boneIndex, minimum);
                    setNotice(found.vertices.length === 0
                      ? `${found.boneName || `bone ${found.bone}`} moves no vertex at or above ${minimum}`
                      : `${found.boneName || `bone ${found.bone}`} moves ${found.vertices.length} vertices, ` +
                        `weight ${found.weight.toFixed(3)}, box ${found.min.map(v => v.toFixed(2)).join(', ')} .. ` +
                        found.max.map(v => v.toFixed(2)).join(', '));
                  } catch (e) {
                    setError(message(e));
                  }
                })()}>
          Influenced by
        </button>
      </div>
      <div className="nif-editor-actions">
        <select className="nif-in" value={fromBone} disabled={idle || !bonesOk} aria-label="Copy weight from"
                onChange={e => setFromBone(Number(e.target.value))}>
          {bones.map((name, index) => <option key={index} value={index}>{name || `bone ${index}`}</option>)}
        </select>
        <select className="nif-in" value={toBone} disabled={idle || !bonesOk} aria-label="Copy weight to"
                onChange={e => setToBone(Number(e.target.value))}>
          {bones.map((name, index) => <option key={index} value={index}>{name || `bone ${index}`}</option>)}
        </select>
        <label className="nif-flabel">
          <input type="checkbox" checked={keepSource} disabled={idle}
                 onChange={e => setKeepSource(e.target.checked)} />
          keep source
        </label>
        <button className="sidebar-action-btn" disabled={idle || !copyOk}
                onClick={() => void apply({ kind: 'copy_bone', block, fromBone, toBone, keepSource })}>
          Copy bone weight
        </button>
      </div>
    </>
  );
}

export function MirrorTab({ skin }: { skin: SkinEditor }) {
  const { block, idle, apply } = skin;
  const [lane, setLane] = useState(0);
  const [fromPositive, setFromPositive] = useState(true);

  return (
    <div className="nif-editor-actions">
      <select className="nif-in" value={lane} disabled={idle} aria-label="Mirror axis"
              onChange={e => setLane(Number(e.target.value))}>
        <option value={0}>Mirror X</option>
        <option value={1}>Mirror Y</option>
        <option value={2}>Mirror Z</option>
      </select>
      <label className="nif-flabel">
        <input type="checkbox" checked={fromPositive} disabled={idle}
               onChange={e => setFromPositive(e.target.checked)} />
        from positive side
      </label>
      <button className="sidebar-action-btn" disabled={idle}
              onClick={() => void apply({ kind: 'mirror_weights', block, lane, fromPositive })}>
        Mirror weights
      </button>
    </div>
  );
}

export function CheckTab({ skin }: { skin: SkinEditor }) {
  const { nif, nifPath, appendLog, block, busy, setBusy, idle, setNotice, setError } = skin;
  const [findings, setFindings] = useState<SkinFinding[]>([]);
  const [skeletonPath, setSkeletonPath] = useState('');
  const [bindings, setBindings] = useState<string[]>([]);

  const check = async () => {
    if (block < 0 || busy) return;
    setBusy(true);
    setError('');
    try {
      const report = await readSkinReport(nif, nifPath, block);
      setFindings(report.findings);
      setNotice(describeSkinReport(report));
      appendLog(`${report.ok ? '✓' : '✗'} ${describeSkinReport(report)}`);
    } catch (e) {
      setError(message(e));
    } finally {
      setBusy(false);
    }
  };

  const checkBinding = async () => {
    if (block < 0 || busy || skeletonPath.trim() === '') return;
    setBusy(true);
    setError('');
    try {
      const reports = await readSkinBinding(nif, nifPath, block, skeletonPath.trim());
      const lines = reports.map(describeSkinBinding);
      setBindings(lines);
      setNotice(lines[0] ?? '');
      lines.forEach((line, at) => appendLog(`${reports[at].complete ? '✓' : '✗'} ${line}`));
    } catch (e) {
      setBindings([]);
      setError(message(e));
    } finally {
      setBusy(false);
    }
  };

  return (
    <>
      <div className="nif-editor-actions">
        <button className="sidebar-action-btn" disabled={idle} onClick={() => void check()}>
          Check weights
        </button>
        <input className="nif-in" type="text" value={skeletonPath} disabled={idle}
               aria-label="Skeleton HKX path" placeholder="skeleton.hkx"
               onChange={e => setSkeletonPath(e.target.value)} />
        <button className="sidebar-action-btn" disabled={idle || skeletonPath.trim() === ''}
                onClick={() => void checkBinding()}>
          Check against skeleton
        </button>
      </div>
      {bindings.length > 0 ? (
        <ul className="nif-tool-list" role="list" aria-label="Skeleton binding">
          {bindings.map((line, at) => <li key={at}>{line}</li>)}
        </ul>
      ) : null}
      {findings.length > 0 ? (
        <ul className="nif-tool-list" role="list" aria-label="Skin findings">
          {findings.map((finding, at) => (
            <li key={at}>{finding.level === 'error' ? '✗' : '!'} {finding.where}: {finding.what}</li>
          ))}
        </ul>
      ) : null}
    </>
  );
}
