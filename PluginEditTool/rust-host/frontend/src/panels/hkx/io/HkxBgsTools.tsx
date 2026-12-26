import { useState } from 'react';
import { Boxes } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import { EditorTabPanel, EditorTabs } from '../../../Editors/EditorTabs';
import { describeObjectView, readObjects } from './hkxObjects';
import { PackBehaviorPanel, PackMapperPanel, PackRagdollPanel } from './PackModelPanels';
import PackSkeletonPanel from './PackSkeletonPanel';
import { PackObjectsPanel, PackProjectPanel, PackRootMotionPanel } from './PackViewPanels';
import { usePackSources } from './usePackSources';
import { usePackTask } from './usePackTask';

type PackTab = 'objects' | 'root' | 'bones' | 'behavior' | 'ragdoll' | 'mapper' | 'project';

const TABS = [
  { id: 'objects', label: 'Objects' },
  { id: 'root', label: 'Root motion' },
  { id: 'bones', label: 'Skeleton' },
  { id: 'behavior', label: 'Behavior' },
  { id: 'ragdoll', label: 'Ragdoll' },
  { id: 'mapper', label: 'Mapper' },
  { id: 'project', label: 'Project' },
];

interface Props {
  host?: HkxHost;
  initialPath: string;
  skeletonPath: string;
  animationPath: string;
  disabled: boolean;
}

export default function HkxBgsTools({ host, initialPath, skeletonPath, animationPath, disabled }: Props) {
  const [tab, setTab] = useState<PackTab>('objects');
  const [prefix, setPrefix] = useState('');
  const [knownOnly, setKnownOnly] = useState(false);
  const [chosen, setChosen] = useState(0);
  const task = usePackTask();
  const sources = usePackSources(initialPath, skeletonPath, animationPath, task.busy);
  const { path, view, setView } = sources;
  const locked = disabled || task.busy;

  const read = async () => {
    if (!host || !path.trim()) return;
    await task.run(async () => {
      const found = await readObjects(host, path.trim(), prefix, knownOnly, 200);
      setView(found);
      setChosen(0);
      task.setNotice(describeObjectView(found));
    }, () => setView(null));
  };

  const panel = { host, sources, task, locked };

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Boxes size={13} /> Packfile tools</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Packfile (.hkx)</span>
          <input value={path} disabled={locked} aria-label="Packfile path"
                 placeholder="Path to a .hkx file"
                 onChange={e => sources.typePath(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Class prefix</span>
          <input value={prefix} disabled={locked} aria-label="Class prefix"
                 placeholder="class prefix"
                 onChange={e => setPrefix(e.target.value)} />
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={knownOnly} disabled={locked}
                 onChange={e => setKnownOnly(e.target.checked)} />
          known classes only
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={locked || !path.trim()} onClick={() => void read()}>
            Inspect objects
          </button>
        </div>
      </div>

      <EditorTabs ariaLabel="Packfile tools" idPrefix="pack" tabs={TABS} active={tab}
                  onChange={id => setTab(id as PackTab)} />

      <EditorTabPanel id="objects" idPrefix="pack" active={tab === 'objects'}>
        <PackObjectsPanel view={view} chosen={chosen} onChoose={setChosen} />
      </EditorTabPanel>
      <EditorTabPanel id="root" idPrefix="pack" active={tab === 'root'}>
        <PackRootMotionPanel {...panel} />
      </EditorTabPanel>
      <EditorTabPanel id="bones" idPrefix="pack" active={tab === 'bones'}>
        <PackSkeletonPanel {...panel} />
      </EditorTabPanel>
      <EditorTabPanel id="behavior" idPrefix="pack" active={tab === 'behavior'}>
        <PackBehaviorPanel {...panel} />
      </EditorTabPanel>
      <EditorTabPanel id="ragdoll" idPrefix="pack" active={tab === 'ragdoll'}>
        <PackRagdollPanel {...panel} />
      </EditorTabPanel>
      <EditorTabPanel id="mapper" idPrefix="pack" active={tab === 'mapper'}>
        <PackMapperPanel {...panel} />
      </EditorTabPanel>
      <EditorTabPanel id="project" idPrefix="pack" active={tab === 'project'}>
        <PackProjectPanel host={host} task={task} locked={locked} />
      </EditorTabPanel>

      {task.error ? <div className="papyrus-warn" role="alert">{task.error}</div> : null}
      {task.notice ? <div className="hkx-status" role="status">{task.notice}</div> : null}
    </div>
  );
}
