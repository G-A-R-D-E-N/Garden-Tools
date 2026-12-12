import { useState } from 'react';
import { UserCheck } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import {
  describeCharacter, describeFinding, describeRepair, describeSave, describeStep, isCleanCharacter, readCharacterCheck,
  readCharacterSave, readCharacterSavePlan,
  type HkxCharacterPaths, type HkxCharacterReport, type HkxCharacterSavePlan, type HkxCharacterSaveResult,
  type HkxCharacterSaveTargets,
} from './hkxCharacterClient';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

const Lines = ({ label, items, warn }: { label: string; items: string[]; warn?: boolean }) =>
  items.length > 0 ? (
    <ul className={warn ? 'hkx-list-warn' : 'hkx-list'} role="list" aria-label={label}>
      {items.map((item, i) => <li key={`${i}:${item}`}>{item}</li>)}
    </ul>
  ) : null;

interface Props {
  host?: HkxHost;
  disabled: boolean;
  defaultDataFolder?: string;
  defaultMo2Instance?: string;
  autoPaths?: Partial<HkxCharacterPaths>;
}

const emptyPaths: HkxCharacterPaths = {
  skeleton: '', ragdoll: '', mapper: '', bodyNif: '', skeletonNif: '', projectHkx: '', dataFolder: '', mo2Instance: '', mo2Profile: '',
};
const emptyTargets: HkxCharacterSaveTargets = {
  skeletonOut: '', ragdollOut: '', mapperOut: '', skin: '', skinOut: '', edits: '', ragdollEdits: '', mapperEdits: '',
  mapperIndex: '', skinEdits: '', overwrite: false,
};

const trimAll = <T extends object>(value: T): T =>
  Object.fromEntries(Object.entries(value).map(([k, v]) => [k, typeof v === 'string' ? v.trim() : v])) as T;

export default function HkxCharacterTools({
  host,
  disabled,
  defaultDataFolder = '',
  defaultMo2Instance = '',
  autoPaths,
}: Props) {
  const [paths, setPaths] = useState<HkxCharacterPaths>(emptyPaths);
  const [editedFields, setEditedFields] = useState<Partial<Record<keyof HkxCharacterPaths, boolean>>>({});
  const [editedDataFolder, setEditedDataFolder] = useState(false);
  const [editedMo2Instance, setEditedMo2Instance] = useState(false);
  const [targets, setTargets] = useState<HkxCharacterSaveTargets>(emptyTargets);
  const [report, setReport] = useState<HkxCharacterReport | null>(null);
  const [plan, setPlan] = useState<HkxCharacterSavePlan | null>(null);
  const [planKey, setPlanKey] = useState('');
  const [saved, setSaved] = useState<HkxCharacterSaveResult | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const off = disabled || busy;
  const shownDataFolder = editedDataFolder ? paths.dataFolder : defaultDataFolder;
  const shownMo2Instance = editedMo2Instance ? paths.mo2Instance : defaultMo2Instance;
  const effectivePaths: HkxCharacterPaths = {
    ...paths,
    skeleton: editedFields.skeleton ? paths.skeleton : (autoPaths?.skeleton || paths.skeleton),
    ragdoll: editedFields.ragdoll ? paths.ragdoll : (autoPaths?.ragdoll || paths.ragdoll),
    mapper: editedFields.mapper ? paths.mapper : (autoPaths?.mapper || paths.mapper),
    bodyNif: editedFields.bodyNif ? paths.bodyNif : (autoPaths?.bodyNif || paths.bodyNif),
    skeletonNif: editedFields.skeletonNif ? paths.skeletonNif : (autoPaths?.skeletonNif || paths.skeletonNif),
    projectHkx: editedFields.projectHkx ? paths.projectHkx : (autoPaths?.projectHkx || paths.projectHkx),
  };
  const trimmedRaw = trimAll(effectivePaths);
  const trimmed: HkxCharacterPaths = {
    ...trimmedRaw,
    dataFolder: shownDataFolder.trim(),
    mo2Instance: shownMo2Instance.trim(),
  };
  const hasCustomOverride = editedDataFolder || editedMo2Instance || trimmedRaw.mo2Profile !== '';
  const hasGlobalDefaults = defaultDataFolder.trim() !== '' || defaultMo2Instance.trim() !== '';
  const globalMo2StillActive = !editedMo2Instance && defaultMo2Instance.trim() !== '';
  const globalDataStillActive = !editedDataFolder && defaultDataFolder.trim() !== '';
  const overrideSummary = hasCustomOverride
    ? globalMo2StillActive
      ? 'Game / MO2 paths: custom overrides active (global MO2 still active)'
      : globalDataStillActive
        ? 'Game / MO2 paths: custom overrides active (global Data folder still active)'
        : 'Game / MO2 paths: custom overrides active'
    : hasGlobalDefaults
      ? 'Game / MO2 paths: using global Settings'
      : 'Game / MO2 paths (optional, for clip links)';
  const clean = trimAll(targets);
  const currentKey = JSON.stringify([trimmed, clean]);
  const planCurrent = plan !== null && plan.ok && planKey === currentKey;
  const setPath = (key: keyof HkxCharacterPaths) => (e: { target: { value: string } }) => {
    setEditedFields(prev => ({ ...prev, [key]: true }));
    setPaths(p => ({ ...p, [key]: e.target.value }));
  };
  const setTarget = (key: keyof HkxCharacterSaveTargets) => (e: { target: { value: string } }) =>
    setTargets(t => ({ ...t, [key]: e.target.value }));

  const run = async (work: () => Promise<string>) => {
    if (!host) return;
    setBusy(true);
    setError('');
    setNotice('');
    try {
      setNotice(await work());
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const check = () => run(async () => {
    setReport(null);
    const found = await readCharacterCheck(host!, trimmed);
    setReport(found);
    return describeCharacter(found);
  });

  const planSave = () => run(async () => {
    setPlan(null);
    setSaved(null);
    const found = await readCharacterSavePlan(host!, trimmed, { ...clean, edits: targets.edits });
    setPlan(found);
    setPlanKey(currentKey);
    return found.ok ? `Save plan: ${found.steps.length} step(s), nothing written` : 'Save plan refused, nothing written';
  });

  const save = () => run(async () => {
    const result = await readCharacterSave(host!, trimmed, clean, plan);
    setSaved(result);
    setPlan(null);
    setPlanKey('');
    if (!result.saved) throw new Error(describeSave(result));
    return describeSave(result);
  });

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><UserCheck size={13} /> Character workspace</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton (.hkx)</span>
          <input value={effectivePaths.skeleton} disabled={off} aria-label="Character skeleton hkx"
                 placeholder="Rig file (.hkx) of the character" onChange={setPath('skeleton')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Ragdoll (.hkx)</span>
          <input value={effectivePaths.ragdoll} disabled={off} aria-label="Character ragdoll hkx"
                 placeholder="Ragdoll .hkx (optional, empty means the skeleton file)" onChange={setPath('ragdoll')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Mapper (.hkx)</span>
          <input value={effectivePaths.mapper} disabled={off} aria-label="Character mapper hkx"
                 placeholder="Mapper file (.hkx, optional, empty means the ragdoll or skeleton file)" onChange={setPath('mapper')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skinned body (.nif)</span>
          <input value={effectivePaths.bodyNif} disabled={off} aria-label="Character body nif"
                 placeholder="Skinned body .nif (optional)" onChange={setPath('bodyNif')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton rig (.nif)</span>
          <input value={effectivePaths.skeletonNif} disabled={off} aria-label="Character skeleton nif"
                 placeholder="Rig .nif for helper bones (optional)" onChange={setPath('skeletonNif')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Project file (.hkx)</span>
          <input value={effectivePaths.projectHkx} disabled={off} aria-label="Character project hkx"
                 placeholder="Project file for the clip links (optional, Data-relative, e.g. Actors/Foo/Foo.hkx)" onChange={setPath('projectHkx')} />
        </div>
        <details className="hkx-override">
          <summary>{overrideSummary}</summary>
          <div className="hkx-override-body">
            <div className="hkx-field">
              <span className="hkx-field-label">Data folder</span>
              <input value={shownDataFolder} disabled={off} aria-label="Character data folder"
                     placeholder="Data folder for the clip links (needs the project file)"
                     onChange={e => { setEditedDataFolder(true); setPath('dataFolder')(e); }} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">MO2 instance folder</span>
              <input value={shownMo2Instance} disabled={off} aria-label="Character MO2 instance"
                     placeholder="MO2 instance folder (optional, instead of the data folder)"
                     onChange={e => { setEditedMo2Instance(true); setPath('mo2Instance')(e); }} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">MO2 profile</span>
              <input value={paths.mo2Profile} disabled={off} aria-label="Character MO2 profile"
                     placeholder="MO2 profile (optional)" onChange={setPath('mo2Profile')} />
            </div>
          </div>
        </details>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !trimmed.skeleton} onClick={() => void check()}>
            Check character
          </button>
        </div>
      </div>

      {report ? (
        <>
          <div className={isCleanCharacter(report) ? 'hkx-status' : 'papyrus-warn'} aria-label="Character verdict">
            {isCleanCharacter(report) ? 'Clean' : 'Not clean'}
          </div>
          <div className="hkx-status" aria-label="Character skeleton summary">
            {report.skeleton.name}: {report.skeleton.bones} bone(s), {report.skeleton.mirror.pairs} mirror pair(s)
          </div>
          <div className="hkx-status" aria-label="Character ragdoll summary">
            {report.ragdoll.present
              ? `Ragdoll: ${report.ragdoll.bodies} body(ies), ${report.ragdoll.constraints} constraint(s), ${report.ragdoll.bone_bindings} binding(s)`
              : `No ragdoll: ${report.ragdoll.headline || report.ragdoll.status}`}
          </div>
          <Lines label="Character mappers" items={report.mappers.map(m => `mapper ${m.object_index}: ${m.rows} row(s), ${m.chains} chain(s)`)} />
          <div className="hkx-status" aria-label="Character animation links">
            {report.chain?.checked
              ? `Animation links: ${report.chain.animations} clip(s), ${report.chain.missing_animations} missing, ${report.chain.links} link(s) from ${report.chain.root}`
              : 'Animation links: not checked (give a project file and a data folder)'}
          </div>
          <Lines label="Character findings" items={report.findings.map(describeFinding)} warn />
          <Lines label="Character skin shapes"
                 items={report.skin.shapes.map(s =>
                   `${s.binding.name || `block ${s.binding.block}`}: ${s.binding.vertices} vertex(es), ${s.skin_errors} skin error(s), ${s.unbound_vertices} unbound`)} />
          <Lines label="Character skin repairs"
                 items={report.skin.shapes.flatMap(s => s.repairs.map(r => describeRepair(s, r)))} warn />
          <Lines label="Character skin refused" items={report.skin.refused.map(r => `block ${r.block} ${r.name}: ${r.reason}`)} warn />
          <div className="hkx-tool-note">
            Repairs are suggestions: apply them with the NIF shape and skin edit tools, then check again.
          </div>
        </>
      ) : null}

      <div className="hkx-tool-header"><UserCheck size={13} /> Save the character</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton output path</span>
          <input value={targets.skeletonOut} disabled={off} aria-label="Plan skeleton out"
                 placeholder="Skeleton out path (empty saves in place)" onChange={setTarget('skeletonOut')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton edits JSON</span>
          <input value={targets.edits} disabled={off} aria-label="Plan skeleton edits"
                 placeholder='Skeleton edits JSON, e.g. [{"kind":"rename","bone":2,"name":"Skull"}]' onChange={setTarget('edits')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Ragdoll output path</span>
          <input value={targets.ragdollOut} disabled={off} aria-label="Plan ragdoll out"
                 placeholder="Ragdoll out path" onChange={setTarget('ragdollOut')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Ragdoll edits JSON</span>
          <input value={targets.ragdollEdits} disabled={off} aria-label="Plan ragdoll edits"
                 placeholder='Ragdoll edits JSON, e.g. {"bodies":[{"body":0,"mass":2}]}' onChange={setTarget('ragdollEdits')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Mapper output path</span>
          <input value={targets.mapperOut} disabled={off} aria-label="Plan mapper out"
                 placeholder="Mapper out path" onChange={setTarget('mapperOut')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Mapper edits JSON</span>
          <input value={targets.mapperEdits} disabled={off} aria-label="Plan mapper edits"
                 placeholder='Mapper edits JSON list, e.g. [{"kind":"recompute_row","row":0}]' onChange={setTarget('mapperEdits')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Mapper index</span>
          <input value={targets.mapperIndex} disabled={off} aria-label="Plan mapper index"
                 placeholder="Mapper index in the file (default 0)" onChange={setTarget('mapperIndex')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skinned NIF source</span>
          <input value={targets.skin} disabled={off} aria-label="Plan skin nif"
                 placeholder="Skinned .nif source" onChange={setTarget('skin')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skinned NIF output path</span>
          <input value={targets.skinOut} disabled={off} aria-label="Plan skin out"
                 placeholder="Skinned .nif out path" onChange={setTarget('skinOut')} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skin edits JSON</span>
          <input value={targets.skinEdits} disabled={off} aria-label="Plan skin edits"
                 placeholder='Skin edits JSON list, e.g. [{"kind":"copy_bone","block":3,"from_bone":1,"to_bone":2}]' onChange={setTarget('skinEdits')} />
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={targets.overwrite} disabled={off} aria-label="Plan overwrite"
                 onChange={e => setTargets(t => ({ ...t, overwrite: e.target.checked }))} />
          Replace out files that already exist
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn"
                  disabled={off || (!trimmed.skeleton && !trimmed.ragdoll && !trimmed.mapper && !clean.skin)}
                  onClick={() => void planSave()}>
            Plan save
          </button>
          <button className="sidebar-action-btn" disabled={off || !planCurrent} onClick={() => void save()}>
            Save
          </button>
        </div>
        <div className="hkx-tool-note">
          Plan save writes nothing. Save runs the planned chain in order (skeleton, ragdoll, mapper, skin): nothing is written unless every step
          checks out first, each step is written atomically and read back, and if a step fails the files already written are listed. Change a field after planning and the plan must be run again.
          Constraint add and remove (lane RC) is not part of this panel; a ragdoll file it writes is checked and planned here unchanged.
        </div>
      </div>

      {plan ? (
        <>
          <div className={plan.ok ? 'hkx-status' : 'papyrus-warn'} aria-label="Plan verdict">
            {plan.ok ? 'Plan ready' : 'Plan refused'}
            {plan.shifted_references > 0 ? `, ${plan.shifted_references} reference(s) would shift` : ''}
          </div>
          <Lines label="Plan steps" items={plan.steps.map(describeStep)} />
          <Lines label="Plan findings" items={plan.findings.map(describeFinding)} warn />
        </>
      ) : null}

      {saved ? (
        <>
          <div className={saved.saved ? 'hkx-status' : 'papyrus-warn'} aria-label="Save verdict">{describeSave(saved)}</div>
          <Lines label="Files written" items={saved.written} />
          <Lines label="Save findings" items={saved.findings.map(describeFinding)} warn />
        </>
      ) : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}
