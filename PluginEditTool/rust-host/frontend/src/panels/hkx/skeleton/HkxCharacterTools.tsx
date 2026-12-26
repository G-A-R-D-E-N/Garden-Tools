import { useState } from 'react';
import { UserCheck } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import type { HkxCharacterPaths, HkxCharacterSaveTargets } from './hkxCharacterClient';
import HkxCharacterPathFields from './HkxCharacterPathFields';
import { CharacterPlanView, CharacterReportView, CharacterSavedView } from './HkxCharacterResults';
import HkxCharacterSaveFields from './HkxCharacterSaveFields';
import { useCharacterActions } from './useCharacterActions';
import { useCharacterPaths } from './useCharacterPaths';

interface Props {
  host?: HkxHost;
  disabled: boolean;
  defaultDataFolder?: string;
  defaultMo2Instance?: string;
  autoPaths?: Partial<HkxCharacterPaths>;
}

const emptyTargets: HkxCharacterSaveTargets = {
  skeletonOut: '', ragdollOut: '', mapperOut: '', skin: '', skinOut: '', edits: '', ragdollEdits: '', mapperEdits: '',
  mapperIndex: '', skinEdits: '', overwrite: false,
};

export default function HkxCharacterTools({
  host,
  disabled,
  defaultDataFolder = '',
  defaultMo2Instance = '',
  autoPaths,
}: Props) {
  const paths = useCharacterPaths(defaultDataFolder, defaultMo2Instance, autoPaths);
  const [targets, setTargets] = useState<HkxCharacterSaveTargets>(emptyTargets);
  const { trimmed } = paths;
  const actions = useCharacterActions(host, trimmed, targets);
  const { report, plan, saved, notice, error } = actions;
  const off = disabled || actions.busy;
  const nothingToSave = !trimmed.skeleton && !trimmed.ragdoll && !trimmed.mapper && !actions.skin;

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><UserCheck size={13} /> Character workspace</div>
      <div className="hkx-tool-body">
        <HkxCharacterPathFields paths={paths} off={off} />
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !trimmed.skeleton} onClick={() => void actions.check()}>
            Check character
          </button>
        </div>
      </div>

      {report ? <CharacterReportView report={report} /> : null}

      <div className="hkx-tool-header"><UserCheck size={13} /> Save the character</div>
      <div className="hkx-tool-body">
        <HkxCharacterSaveFields targets={targets} onChange={setTargets} off={off} />
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || nothingToSave} onClick={() => void actions.planSave()}>
            Plan save
          </button>
          <button className="sidebar-action-btn" disabled={off || !actions.planCurrent} onClick={() => void actions.save()}>
            Save
          </button>
        </div>
        <div className="hkx-tool-note">
          Plan save writes nothing. Save runs the planned chain in order (skeleton, ragdoll, mapper, skin): nothing is written unless every step
          checks out first, each step is written atomically and read back, and if a step fails the files already written are listed. Change a field after planning and the plan must be run again.
          Constraint add and remove (lane RC) is not part of this panel; a ragdoll file it writes is checked and planned here unchanged.
        </div>
      </div>

      {plan ? <CharacterPlanView plan={plan} /> : null}
      {saved ? <CharacterSavedView saved={saved} /> : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}
