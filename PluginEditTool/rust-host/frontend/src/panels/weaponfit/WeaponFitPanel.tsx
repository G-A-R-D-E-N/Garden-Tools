import { useState } from 'react';
import { Crosshair, Ruler, X } from 'lucide-react';
import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import './WeaponFit.css';
import { useTextureLoad } from './useTextureLoad';
import { useWeaponFit } from './useWeaponFit';
import WeaponViewport from './WeaponViewport';
import { WeaponOffsetFields, WeaponPathFields } from './WeaponInputs';
import { ClipFinder } from './WeaponClips';
import {
  ClippingFields, ExportFields, FitFields, PlaybackBar, RigFields, ScopeFields, SheetFields, SheetPreview,
} from './WeaponControls';

export default function WeaponFitPanel({ onClose }: { onClose: () => void }) {
  const session = useWeaponFit();
  const [sightView, setSightView] = useState(false);
  const [fov, setFov] = useState(50);
  const { tab, changeTab, scene, report, options, update, busy, error, unavailable, search } = session;
  const [textured, setTextured] = useState(true);
  const textureRoot = textured ? search.fields.dataFolder.trim() : null;
  const loadWeapon = useTextureLoad(scene?.paths.weapon, textureRoot);
  const loadAttachment = useTextureLoad(scene?.paths.attachment, textureRoot);
  const loadBody = useTextureLoad(scene?.paths.body, textureRoot);

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Crosshair size={16} /> Weapon Fit</span>
          <div className="papyrus-modes">
            <button className={`papyrus-mode ${tab === 'scope' ? 'active' : ''}`} onClick={() => changeTab('scope')}>
              <Crosshair size={14} /> Scope aligner
            </button>
            <button className={`papyrus-mode ${tab === 'fit' ? 'active' : ''}`} onClick={() => changeTab('fit')}>
              <Ruler size={14} /> Fit new weapon
            </button>
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">NIF bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="papyrus-body">
          <div className="papyrus-form">
            <WeaponPathFields session={session} />
            <ClipFinder session={session} />
            {busy && <div className="weapon-busy">{busy}</div>}
            {error && <div className="weapon-error" role="alert">{error}</div>}
            {!!report?.warnings.length && (
              <ul className="weapon-notes">
                {report.warnings.map(warning => <li key={warning} className="weapon-warning">{warning}</li>)}
              </ul>
            )}
            {scene && (
              <>
                {tab === 'scope' && <ScopeFields session={session} />}
                <RigFields session={session} />
                {tab === 'fit' && <FitFields session={session} />}
                <WeaponOffsetFields offset={options.offset} onChange={offset => update({ offset })} />
                {tab === 'fit' && <ClippingFields session={session} />}
                {tab === 'fit' && <SheetFields session={session} />}
                <ExportFields session={session} />
              </>
            )}
          </div>

          <div className="weapon-output">
            <WeaponViewport weapon={scene?.weapon ?? null} attachment={scene?.attachment ?? null}
                            body={scene?.body ?? null} report={report}
                            sightView={sightView && !!report?.rig?.camera} fov={fov}
                            loadWeapon={loadWeapon} loadAttachment={loadAttachment} loadBody={loadBody} />
            <PlaybackBar session={session} sightView={sightView && !!report?.rig?.camera} onSightView={setSightView}
                         fov={fov} onFov={setFov} textured={textured} onTextured={setTextured} />
            <SheetPreview session={session} />
          </div>
        </div>
      </div>
    </div>
  );
}
