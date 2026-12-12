import { useEffect, useState } from 'react';
import { Shapes, SlidersHorizontal } from 'lucide-react';
import type { NifHost } from '../../core/backend';
import { EditorTabPanel, EditorTabs } from '../../Editors/EditorTabs';
import {
  BRUSH_MODES, createRemap, describeBrushReport, describeOsdApply, describeRemapRead, describeRemapValidation,
  describeSkinBinding, describeSkinEditReport, describeSkinReport, describeTransferReport, plural, readInfluencedBy,
  readInfluences, readOsd, readOsp, readRemap, readSkinBinding, readSkinReport, remapAction, runBrush, runOsdApply,
  runSkinEdit, runTransfer, transferArgs, validateRemap, type BrushFalloff, type BrushMode, type OsdSet, type OspSet,
  type RemapData, type SkinFinding, type SkinInfluence, type TransferMethod,
} from './skinToolsClient';

const message = (e: unknown) => (e instanceof Error ? e.message : String(e));
const MAX_INFLUENCES = 4;

type SkinTab = 'influences' | 'bone' | 'mirror' | 'check';

const TABS = [
  { id: 'influences', label: 'Influences' },
  { id: 'bone', label: 'Bone' },
  { id: 'mirror', label: 'Mirror' },
  { id: 'check', label: 'Check' },
];

interface Props {
  nif: NifHost;
  nifPath: string;
  shapes: { id: number; name: string }[];
  disabled: boolean;
  expectedSource?: string;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  onBusyChange?: (busy: boolean) => void;
}

const rows = (list: SkinInfluence[]): SkinInfluence[] => {
  const kept = list.slice(0, MAX_INFLUENCES);
  while (kept.length < MAX_INFLUENCES) kept.push({ bone: -1, name: '', weight: 0 });
  return kept;
};

export default function NifSkinTools(
  { nif, nifPath, shapes, disabled, expectedSource = '', appendLog, onSaved, onBusyChange }: Props,
) {
  const [tab, setTab] = useState<SkinTab>('influences');
  const [block, setBlock] = useState(-1);
  const [bones, setBones] = useState<string[]>([]);
  const [vertex, setVertex] = useState(0);
  const [influences, setInfluences] = useState<SkinInfluence[]>(rows([]));
  const [boneIndex, setBoneIndex] = useState(0);
  const [minimum, setMinimum] = useState(0.01);
  const [fromBone, setFromBone] = useState(0);
  const [toBone, setToBone] = useState(1);
  const [keepSource, setKeepSource] = useState(false);
  const [lane, setLane] = useState(0);
  const [fromPositive, setFromPositive] = useState(true);
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState('');
  const [findings, setFindings] = useState<SkinFinding[]>([]);
  const [skeletonPath, setSkeletonPath] = useState('');
  const [bindings, setBindings] = useState<string[]>([]);
  const [error, setError] = useState('');

  useEffect(() => { onBusyChange?.(busy); }, [busy, onBusyChange]);

  const load = async (target: number, index: number) => {
    if (target < 0) return;
    setBusy(true);
    setError('');
    try {
      const read = await readInfluences(nif, nifPath, target, index);
      setBones(read.bones);
      setInfluences(rows(read.influences));
      setBoneIndex(value => (value < read.bones.length ? value : 0));
      setFromBone(value => (value < read.bones.length ? value : 0));
      setToBone(value => (value < read.bones.length ? value : Math.min(1, Math.max(0, read.bones.length - 1))));
      setNotice(
        read.influences.length === 0
          ? `vertex ${index} of ${read.name} moves with no bone`
          : `vertex ${index}: ` + read.influences.map(v => `${v.name || `bone ${v.bone}`} ${v.weight.toFixed(3)}`).join(', '),
      );
    } catch (e) {
      setError(message(e));
    } finally {
      setBusy(false);
    }
  };

  const apply = async (request: Parameters<typeof runSkinEdit>[2]) => {
    if (block < 0 || busy) return;
    setBusy(true);
    setError('');
    try {
      const report = await runSkinEdit(nif, nifPath, request, expectedSource);
      if (!report.ok) {
        setError(report.refusal);
        appendLog(`✗ skin ${request.kind} refused -- ${report.refusal}`);
        return;
      }
      setNotice(describeSkinEditReport(report));
      appendLog(`✓ ${describeSkinEditReport(report)}`);
      onSaved(report.saved);
    } catch (e) {
      setError(message(e));
      appendLog(`✗ skin ${request.kind} failed -- ${message(e)}`);
    } finally {
      setBusy(false);
    }
  };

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

  const setRow = (index: number, next: Partial<SkinInfluence>) => {
    setInfluences(current => current.map((value, at) => (at === index ? { ...value, ...next } : value)));
  };

  const chosen = influences.filter(value => value.bone >= 0 && value.weight > 0);
  const idle = disabled || busy || block < 0;
  const copyOk = fromBone >= 0 && toBone >= 0 && fromBone !== toBone && fromBone < bones.length && toBone < bones.length;
  const bonesOk = bones.length > 1;

  return (
    <div className="nif-meshtools">
      <div className="nif-flags-head">
        <span className="nif-flabel"><Shapes size={12} /> Skin tools</span>
        <select className="nif-in" value={block} disabled={disabled || busy} aria-label="Skin tools shape"
                onChange={e => { const next = Number(e.target.value); setBlock(next); void load(next, vertex); }}>
          <option value={-1}>Select a shape…</option>
          {shapes.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
        </select>
        <input className="nif-in nif-num" type="number" min={0} step={1} value={vertex} disabled={disabled || busy}
               aria-label="Skin tools vertex" title="Vertex index inside the selected shape"
               onChange={e => setVertex(Number(e.target.value))} />
      </div>
      <EditorTabs ariaLabel="Skin tools" idPrefix="skin" tabs={TABS} active={tab}
                  onChange={id => setTab(id as SkinTab)} />

      <EditorTabPanel id="influences" idPrefix="skin" active={tab === 'influences'}>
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
      </EditorTabPanel>

      <EditorTabPanel id="bone" idPrefix="skin" active={tab === 'bone'}>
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
      </EditorTabPanel>

      <EditorTabPanel id="mirror" idPrefix="skin" active={tab === 'mirror'}>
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
      </EditorTabPanel>

      <EditorTabPanel id="check" idPrefix="skin" active={tab === 'check'}>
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
      </EditorTabPanel>

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
    </div>
  );
}

const NIF_FILTER = 'NIF model (*.nif)|*.nif|All files|*.*';
const OSD_FILTER = 'Outfit Studio slider data (*.osd)|*.osd|All files|*.*';
const OSP_FILTER = 'Outfit Studio project (*.osp)|*.osp|All files|*.*';

type WeightTab = 'brush' | 'transfer' | 'remap' | 'sliders';

const WEIGHT_TABS = [
  { id: 'brush', label: 'Brush' },
  { id: 'transfer', label: 'Transfer' },
  { id: 'remap', label: 'Remap' },
  { id: 'sliders', label: 'Sliders' },
];

interface NifWeightToolsProps {
  nif: NifHost;
  nifPath: string;
  shapes: { id: number; name: string }[];
  disabled: boolean;
  expectedSource?: string;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  onBusyChange?: (busy: boolean) => void;
}

export function NifWeightTools(
  { nif, nifPath, shapes, disabled, expectedSource = '', appendLog, onSaved, onBusyChange }: NifWeightToolsProps,
) {
  const [tab, setTab] = useState<WeightTab>('brush');
  const [block, setBlock] = useState(-1);
  const [bones, setBones] = useState<string[]>([]);
  const [mode, setMode] = useState<BrushMode>('add');
  const [falloff, setFalloff] = useState<BrushFalloff>('smoothstep');
  const [centre, setCentre] = useState<[number, number, number]>([0, 0, 0]);
  const [radius, setRadius] = useState(5);
  const [strength, setStrength] = useState(0.5);
  const [target, setTarget] = useState(1);
  const [bone, setBone] = useState(0);
  const [locked, setLocked] = useState<number[]>([]);
  const [sourcePath, setSourcePath] = useState('');
  const [sourceShapes, setSourceShapes] = useState<{ id: number; name: string }[]>([]);
  const [sourceBlock, setSourceBlock] = useState(-1);
  const [method, setMethod] = useState<TransferMethod>('barycentric');
  const [maxDistance, setMaxDistance] = useState(0);
  const [remap, setRemap] = useState<RemapData | null>(null);
  const [problems, setProblems] = useState<string[]>([]);
  const [osdPath, setOsdPath] = useState('');
  const [osdSets, setOsdSets] = useState<OsdSet[]>([]);
  const [dataSet, setDataSet] = useState('');
  const [ospPath, setOspPath] = useState('');
  const [ospSets, setOspSets] = useState<OspSet[]>([]);
  const [setName, setSetName] = useState('');
  const [slider, setSlider] = useState('');
  const [weight, setWeight] = useState(1);
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');

  useEffect(() => { onBusyChange?.(busy); }, [busy, onBusyChange]);

  const run = async (work: () => Promise<void>) => {
    if (busy) return;
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (e) {
      setError(message(e));
      appendLog(`✗ weight tools -- ${message(e)}`);
    } finally {
      setBusy(false);
    }
  };

  const pickShape = (next: number) => {
    setBlock(next);
    setRemap(null);
    setProblems([]);
    setBones([]);
    if (next < 0) return;
    void run(async () => {
      const read = await readInfluences(nif, nifPath, next, 0);
      setBones(read.bones);
      setBone(value => (value < read.bones.length ? value : 0));
      setLocked(current => current.filter(index => index < read.bones.length));
    });
  };

  const finish = (saved: string, text: string) => {
    setNotice(text);
    appendLog(`${saved === '' ? '•' : '✓'} ${text}`);
    if (saved !== '') onSaved(saved);
  };

  const stroke = () => run(async () => {
    const settings = { mode, falloff, center: centre, radius, strength, bone, target, locked };
    const report = await runBrush(nif, nifPath, block, settings, expectedSource);
    finish(report.saved, describeBrushReport(report));
  });

  const browseSource = () => run(async () => {
    const picked = await nif.BrowseForFile('Select the NIF to copy weights from', NIF_FILTER);
    if (!picked) return;
    const tree = JSON.parse(await nif.Tree(picked)) as {
      blocks?: { id: number; name: string; group: string }[]; error?: string;
    };
    if (tree.error) throw new Error(tree.error);
    const found = (tree.blocks ?? []).filter(b => b.group === 'Shapes').map(b => ({ id: b.id, name: b.name }));
    setSourcePath(picked);
    setSourceShapes(found);
    setSourceBlock(found.length > 0 ? found[0].id : -1);
    setNotice(found.length === 0 ? 'the source NIF has no shapes' : '');
  });

  const transfer = () => run(async () => {
    const args = transferArgs(block, sourcePath, sourceBlock, method, maxDistance);
    const report = await runTransfer(nif, nifPath, args, expectedSource);
    finish(report.saved, describeTransferReport(report));
  });

  const loadRemap = () => run(async () => {
    const report = await readRemap(nif, nifPath, block);
    setRemap(report.remap);
    setProblems([]);
    setNotice(describeRemapRead(report.remap));
  });

  const checkRemap = () => run(async () => {
    const report = await validateRemap(nif, nifPath, block);
    setProblems(report.messages);
    setNotice(describeRemapValidation(report.messages));
  });

  const action = remapAction(remap);
  const saveRemapNow = () => run(async () => {
    if (action === null) return;
    const report = await createRemap(nif, nifPath, block, expectedSource);
    setRemap(null);
    setProblems([]);
    finish(report.saved, `remap created: ${report.records} records, ${report.newBones} new bones`);
  });

  const browseOsd = () => run(async () => {
    const picked = await nif.BrowseForFile('Select the Outfit Studio .osd slider data', OSD_FILTER);
    if (!picked) return;
    const report = await readOsd(nif, nifPath, picked);
    setOsdPath(picked);
    setOsdSets(report.osdSets);
    setDataSet(report.osdSets.length > 0 ? report.osdSets[0].name : '');
    setNotice(`${plural(report.osdSets.length, 'data set', 'data sets')} in the .osd`);
  });

  const browseOsp = () => run(async () => {
    const picked = await nif.BrowseForFile('Select the Outfit Studio .osp project', OSP_FILTER);
    if (!picked) return;
    const report = await readOsp(nif, nifPath, picked);
    setOspPath(picked);
    setOspSets(report.ospSets);
    setSetName(report.ospSets.length > 0 ? report.ospSets[0].name : '');
    setSlider('');
    setNotice(`${plural(report.ospSets.reduce((sum, set) => sum + set.sliders.length, 0), 'slider', 'sliders')} in the .osp`);
  });

  const applySlider = () => run(async () => {
    const choice = { osdPath, ospPath, setName, slider, dataSet, weight };
    const report = await runOsdApply(nif, nifPath, block, choice, expectedSource);
    finish(report.saved, describeOsdApply(report));
  });

  const sliders = ospSets.find(set => set.name === setName)?.sliders ?? [];
  const idle = disabled || busy || block < 0;
  const boneOptions = bones.map((name, index) => <option key={index} value={index}>{name || `bone ${index}`}</option>);
  const setAxis = (axis: number, value: number) => setCentre(current => {
    const next: [number, number, number] = [current[0], current[1], current[2]];
    next[axis] = value;
    return next;
  });

  return (
    <div className="nif-meshtools">
      <div className="nif-flags-head">
        <span className="nif-flabel"><SlidersHorizontal size={12} /> Weight tools</span>
        <select className="nif-in" value={block} disabled={disabled || busy} aria-label="Weight tools shape"
                onChange={e => pickShape(Number(e.target.value))}>
          <option value={-1}>Select a shape…</option>
          {shapes.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
        </select>
      </div>
      <EditorTabs ariaLabel="Weight tools" idPrefix="weight" tabs={WEIGHT_TABS} active={tab}
                  onChange={id => setTab(id as WeightTab)} />

      <EditorTabPanel id="brush" idPrefix="weight" active={tab === 'brush'}>
        <div className="nif-editor-actions">
          <select className="nif-in" value={mode} disabled={idle} aria-label="Brush mode"
                  onChange={e => setMode(e.target.value as BrushMode)}>
            {BRUSH_MODES.map(m => <option key={m.id} value={m.id}>{m.label}</option>)}
          </select>
          <select className="nif-in" value={falloff} disabled={idle} aria-label="Brush falloff"
                  onChange={e => setFalloff(e.target.value as BrushFalloff)}>
            <option value="smoothstep">Smooth falloff</option>
            <option value="linear">Linear falloff</option>
            <option value="constant">No falloff</option>
          </select>
          <select className="nif-in" value={bone} disabled={idle || mode === 'smooth' || bones.length === 0}
                  aria-label="Brush bone" onChange={e => setBone(Number(e.target.value))}>
            {boneOptions}
          </select>
        </div>
        <div className="nif-editor-actions">
          {['X', 'Y', 'Z'].map((axis, at) => (
            <input key={axis} className="nif-in nif-num" type="number" step={0.1} value={centre[at]} disabled={idle}
                   aria-label={`Brush centre ${axis}`} title={`Brush centre ${axis}, global NIF units`}
                   onChange={e => setAxis(at, Number(e.target.value))} />
          ))}
          <input className="nif-in nif-num" type="number" min={0} step={0.5} value={radius} disabled={idle}
                 aria-label="Brush radius" title="Brush radius, NIF units"
                 onChange={e => setRadius(Number(e.target.value))} />
          <input className="nif-in nif-num" type="number" min={0} step={0.05} value={strength} disabled={idle}
                 aria-label="Brush strength" title="Brush strength"
                 onChange={e => setStrength(Number(e.target.value))} />
          <input className="nif-in nif-num" type="number" min={0} max={1} step={0.05} value={target}
                 disabled={idle || mode !== 'replace'} aria-label="Replace target"
                 title="Weight Replace paints toward" onChange={e => setTarget(Number(e.target.value))} />
        </div>
        <div className="nif-editor-actions">
          {bones.map((name, index) => (
            <label key={index} className="nif-flabel">
              <input type="checkbox" checked={locked.includes(index)} disabled={idle}
                     aria-label={`Lock ${name || `bone ${index}`}`}
                     onChange={e => setLocked(current => (e.target.checked
                       ? [...current, index] : current.filter(value => value !== index)))} />
              {name || `bone ${index}`}
            </label>
          ))}
        </div>
        <div className="nif-editor-actions">
          <button className="sidebar-action-btn" disabled={idle} onClick={() => void stroke()}>Paint stroke</button>
        </div>
      </EditorTabPanel>

      <EditorTabPanel id="transfer" idPrefix="weight" active={tab === 'transfer'}>
        <div className="nif-editor-actions">
          <button className="sidebar-action-btn" disabled={disabled || busy} onClick={() => void browseSource()}>
            Choose source NIF
          </button>
          <span className="nif-flabel">{sourcePath || 'no source chosen'}</span>
          <select className="nif-in" value={sourceBlock} disabled={idle || sourceShapes.length === 0}
                  aria-label="Source shape" onChange={e => setSourceBlock(Number(e.target.value))}>
            {sourceShapes.map(s => <option key={s.id} value={s.id}>{s.id}: {s.name || '(unnamed)'}</option>)}
          </select>
        </div>
        <div className="nif-editor-actions">
          <select className="nif-in" value={method} disabled={idle} aria-label="Transfer method"
                  onChange={e => setMethod(e.target.value as TransferMethod)}>
            <option value="barycentric">Barycentric</option>
            <option value="nearest_vertex">Nearest vertex</option>
          </select>
          <input className="nif-in nif-num" type="number" min={0} step={0.5} value={maxDistance} disabled={idle}
                 aria-label="Transfer maximum distance" title="Farthest a target vertex may be from the source (0 = no limit)"
                 onChange={e => setMaxDistance(Number(e.target.value))} />
          <button className="sidebar-action-btn" disabled={idle || sourcePath === ''} onClick={() => void transfer()}>
            Transfer weights
          </button>
        </div>
      </EditorTabPanel>

      <EditorTabPanel id="remap" idPrefix="weight" active={tab === 'remap'}>
        <div className="nif-editor-actions">
          <button className="sidebar-action-btn" disabled={idle} onClick={() => void loadRemap()}>Read remap</button>
          <button className="sidebar-action-btn" disabled={idle || remap === null} onClick={() => void checkRemap()}>
            Validate remap
          </button>
          {action === null ? null : (
            <button className="sidebar-action-btn" disabled={idle} onClick={() => void saveRemapNow()}>
              Create remap from skin weights
            </button>
          )}
        </div>
        {problems.length > 0 ? (
          <ul className="nif-tool-list" role="list" aria-label="Remap problems">
            {problems.map((problem, at) => <li key={at}>✗ {problem}</li>)}
          </ul>
        ) : null}
      </EditorTabPanel>

      <EditorTabPanel id="sliders" idPrefix="weight" active={tab === 'sliders'}>
        <div className="nif-editor-actions">
          <button className="sidebar-action-btn" disabled={disabled || busy} onClick={() => void browseOsd()}>
            Choose .osd
          </button>
          <span className="nif-flabel">{osdPath || 'no .osd chosen'}</span>
          <select className="nif-in" value={dataSet} disabled={idle || osdSets.length === 0 || slider !== ''}
                  aria-label="Slider data set" onChange={e => setDataSet(e.target.value)}>
            {osdSets.map(set => <option key={set.name} value={set.name}>{set.name} ({set.offsets})</option>)}
          </select>
        </div>
        <div className="nif-editor-actions">
          <button className="sidebar-action-btn" disabled={disabled || busy} onClick={() => void browseOsp()}>
            Choose .osp
          </button>
          <span className="nif-flabel">{ospPath || 'no .osp chosen (optional)'}</span>
          <select className="nif-in" value={setName} disabled={idle || ospSets.length === 0} aria-label="Outfit Studio set"
                  onChange={e => { setSetName(e.target.value); setSlider(''); }}>
            {ospSets.map(set => <option key={set.name} value={set.name}>{set.name}</option>)}
          </select>
          <select className="nif-in" value={slider} disabled={idle || sliders.length === 0} aria-label="Slider"
                  onChange={e => setSlider(e.target.value)}>
            <option value="">Apply a data set</option>
            {sliders.map(s => {
              const flagged = s.invert || s.zap || s.uv;
              return (
                <option key={s.name} value={s.name} disabled={flagged}>
                  {s.name}{flagged ? ' (invert, zap or uv: not applied)' : ''}
                </option>
              );
            })}
          </select>
        </div>
        <div className="nif-editor-actions">
          <input className="nif-in nif-num" type="number" min={0} max={1} step={0.05} value={weight} disabled={idle}
                 aria-label="Slider weight" title="Slider weight, 0 to 1; the diff is added to the shape positions"
                 onChange={e => setWeight(Number(e.target.value))} />
          <button className="sidebar-action-btn" disabled={idle || osdPath === ''} onClick={() => void applySlider()}>
            Apply slider
          </button>
        </div>
      </EditorTabPanel>

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
    </div>
  );
}
