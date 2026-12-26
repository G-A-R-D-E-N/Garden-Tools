import { useState } from 'react';
import { FolderOpen, Pause, Play, X } from 'lucide-react';
import type { WeaponSession } from './useWeaponFit';
import { ClipBatch } from './WeaponClips';
import { defaultSheet, summariseClipping, type ClipFrame } from './weaponModel';

const AUTO = '__auto';

function Choice({ label, value, options, onChange }: {
  label: string;
  value: string;
  options: [string, string][];
  onChange: (next: string) => void;
}) {
  return (
    <label className="papyrus-field">
      <span>{label}</span>
      <select className="nif-in" aria-label={label} value={value} onChange={e => onChange(e.target.value)}>
        {options.map(([id, text]) => <option key={id} value={id}>{text}</option>)}
      </select>
    </label>
  );
}

const named = (names: string[], current: string): [string, string][] =>
  (names.includes(current) || !current ? names : [current, ...names]).map(name => [name, name]);

export function ScopeFields({ session }: { session: WeaponSession }) {
  const { report, options, update } = session;
  const chosen = report?.connect_point;
  return (
    <>
      <Choice label="Connect point" value={options.connectPoint ?? AUTO}
              options={[
                [AUTO, chosen && options.connectPoint === null ? `Automatic (${chosen})` : 'Automatic'],
                ['', 'None (weapon origin)'],
                ...named(report?.connect_points ?? [], options.connectPoint ?? ''),
              ]}
              onChange={next => update({ connectPoint: next === AUTO ? null : next })} />
      <Choice label="Part to move" value={options.target}
              options={[['', 'Whole mesh'], ...named(report?.targets ?? [], options.target)]}
              onChange={target => update({ target })} />
    </>
  );
}

export function FitFields({ session }: { session: WeaponSession }) {
  const { report, proposal, options, update, propose, scene, busy } = session;
  const nodes = report?.nodes ?? [];
  return (
    <fieldset className="weapon-group">
      <legend>Fit</legend>
      <label className="weapon-check">
        <input type="checkbox" checked={options.matchLength} onChange={e => update({ matchLength: e.target.checked })} />
        Scale the proposal to the reference length
      </label>
      <label className="weapon-check">
        <input type="checkbox" checked={options.copyPoints} onChange={e => update({ copyPoints: e.target.checked })} />
        Copy missing connect points from the reference
      </label>
      <button type="button" className="sidebar-action-btn" onClick={propose} disabled={!scene || !!busy}>
        Propose alignment
      </button>
      {proposal && (
        <ul className="weapon-notes" data-testid="weapon-proposal">
          <li>Position: {proposal.translation}</li>
          <li>Rotation: {proposal.rotation}</li>
          <li>Scale: {proposal.scale}</li>
          {proposal.anchors.length > 0 && <li>Shared points: {proposal.anchors.join(', ')}</li>}
        </ul>
      )}
      {!!report?.parts?.length && (
        <table className="weapon-table">
          <thead><tr><th>Shape</th><th>Animated node</th><th>Why</th></tr></thead>
          <tbody>
            {report.parts.map(part => (
              <tr key={part.block}>
                <td>{part.name || `block ${part.block}`}</td>
                <td>
                  <select className="nif-in" aria-label={`Node for ${part.name || part.block}`}
                          value={options.parts[part.block] ?? part.node}
                          onChange={e => update({ parts: { ...options.parts, [part.block]: e.target.value } })}>
                    <option value="">static</option>
                    {named(nodes, part.node).map(([id, text]) => <option key={id} value={id}>{text}</option>)}
                  </select>
                </td>
                <td>{part.method}</td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </fieldset>
  );
}

export function ClippingFields({ session }: { session: WeaponSession }) {
  const { options, update, checkClipping, clipping, scene, busy, setPlaying } = session;
  const summary = clipping ? summariseClipping(clipping.frames) : null;
  const jump = (row: ClipFrame) => {
    setPlaying(false);
    update({ time: row.time });
  };
  return (
    <fieldset className="weapon-group">
      <legend>Clipping</legend>
      <label className="papyrus-field">
        <span>Frames to sample</span>
        <input type="number" className="nif-in" min={1} max={240} aria-label="Frames to sample" value={options.frames}
               onChange={e => update({ frames: Math.max(1, Math.min(240, Math.round(Number(e.target.value)) || 1)) })} />
      </label>
      <label className="papyrus-field">
        <span>Ignore depth below</span>
        <input type="number" className="nif-in" min={0} step={0.05} aria-label="Ignore depth below" value={options.tolerance}
               onChange={e => update({ tolerance: Math.max(0, Number(e.target.value) || 0) })} />
      </label>
      <button type="button" className="sidebar-action-btn" onClick={checkClipping} disabled={!scene || !!busy}>
        Check clipping
      </button>
      <ClipBatch session={session} />
      {clipping && summary && (
        <ul className="weapon-notes" data-testid="weapon-clipping">
          <li>
            {!clipping.bodyChecked && 'Body not checked: load a body NIF, a skeleton and an animation.'}
            {clipping.bodyChecked && summary.framesWithBody === 0 && 'No more body overlap than the reference weapon.'}
            {clipping.bodyChecked && summary.worstBody && (
              <button type="button" className="weapon-link" onClick={() => jump(summary.worstBody!)}>
                Body overlap in {summary.framesWithBody} of {clipping.frames.length} frames; worst at{' '}
                {summary.worstBody.time.toFixed(2)} s, {summary.worstBody.body_part}, depth {summary.worstBody.body_depth.toFixed(2)}
              </button>
            )}
          </li>
          <li>
            {!summary.worstParts && 'No new overlap between moving parts.'}
            {summary.worstParts && (
              <button type="button" className="weapon-link" onClick={() => jump(summary.worstParts!)}>
                Parts overlap in {summary.framesWithParts} of {clipping.frames.length} frames; worst at{' '}
                {summary.worstParts.time.toFixed(2)} s, {summary.worstParts.part_pair}, depth {summary.worstParts.part_depth.toFixed(2)}
              </button>
            )}
          </li>
          {clipping.warnings.map(warning => <li key={warning} className="weapon-warning">{warning}</li>)}
        </ul>
      )}
    </fieldset>
  );
}

export function PlaybackBar({ session, sightView, onSightView, fov, onFov, textured, onTextured }: {
  session: WeaponSession;
  textured: boolean;
  onTextured: (next: boolean) => void;
  sightView: boolean;
  onSightView: (next: boolean) => void;
  fov: number;
  onFov: (next: number) => void;
}) {
  const { report, options, update, playing, setPlaying } = session;
  const rig = report?.rig;
  const animated = !!rig?.animated && rig.duration > 0;
  return (
    <div className="weapon-playback">
      <button type="button" className="nif-mini-btn" title={playing ? 'Pause' : 'Play'} disabled={!animated}
              onClick={() => setPlaying(!playing)}>
        {playing ? <Pause size={14} /> : <Play size={14} />}
      </button>
      <input type="range" className="weapon-time" aria-label="Animation time" min={0} max={rig?.duration || 0} step={0.01}
             value={options.time} disabled={!animated}
             onChange={e => { setPlaying(false); update({ time: Number(e.target.value) }); }} />
      <span className="weapon-clock">{options.time.toFixed(2)} / {(rig?.duration ?? 0).toFixed(2)} s</span>
      <label className="weapon-check">
        <input type="checkbox" checked={sightView} disabled={!rig?.camera} onChange={e => onSightView(e.target.checked)} />
        Sight view
      </label>
      <label className="weapon-check">
        <input type="checkbox" checked={textured} onChange={e => onTextured(e.target.checked)} />
        Textured
      </label>
      <label className="weapon-check">
        FOV {fov}
        <input type="range" aria-label="Field of view" min={10} max={100} value={fov} onChange={e => onFov(Number(e.target.value))} />
      </label>
    </div>
  );
}

export function RigFields({ session }: { session: WeaponSession }) {
  const { report, options, update } = session;
  const bones = report?.rig?.bones ?? [];
  if (!bones.length) return null;
  return (
    <>
      <Choice label="Weapon bone" value={options.attachBone} options={named(bones, options.attachBone)}
              onChange={attachBone => update({ attachBone })} />
      <Choice label="Camera bone" value={options.cameraBone} options={named(bones, options.cameraBone)}
              onChange={cameraBone => update({ cameraBone })} />
    </>
  );
}

export function ExportFields({ session }: { session: WeaponSession }) {
  const { output, setOutput, browseOutput, overwrite, setOverwrite, exportNif, report, busy, log, unavailable } = session;
  return (
    <fieldset className="weapon-group">
      <legend>Export</legend>
      <label className="papyrus-field">
        <span>Output NIF</span>
        <div className="papyrus-input-row">
          <input value={output} aria-label="Output NIF" onChange={e => setOutput(e.target.value)} />
          <button type="button" className="nif-mini-btn" title="Browse for output" disabled={unavailable} onClick={browseOutput}>
            <FolderOpen size={14} />
          </button>
        </div>
      </label>
      <label className="weapon-check">
        <input type="checkbox" checked={overwrite} onChange={e => setOverwrite(e.target.checked)} />
        Overwrite an existing file (a .bak copy is kept)
      </label>
      <button type="button" className="sidebar-action-btn" onClick={exportNif}
              disabled={!report?.source || !output || !!busy}>
        Export NIF
      </button>
      {log && <pre className="weapon-log" data-testid="weapon-log">{log}</pre>}
    </fieldset>
  );
}

export function SheetFields({ session }: { session: WeaponSession }) {
  const { scene, contact, drawSheet, busy, unavailable } = session;
  const [output, setOutput] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const target = output.trim() || (scene ? defaultSheet(scene.paths.attachment) : '');
  const blocked = unavailable || !!busy || contact.drawing;
  return (
    <fieldset className="weapon-group">
      <legend>Compare</legend>
      <button type="button" className="sidebar-action-btn" disabled={blocked} onClick={() => drawSheet('', false)}>
        Contact sheet
      </button>
      <label className="papyrus-field">
        <span>Sheet PNG</span>
        <input value={target} aria-label="Sheet PNG" onChange={e => setOutput(e.target.value)} />
      </label>
      <label className="weapon-check">
        <input type="checkbox" checked={overwrite} onChange={e => setOverwrite(e.target.checked)} />
        Overwrite an existing picture
      </label>
      <button type="button" className="sidebar-action-btn" disabled={blocked || !target}
              onClick={() => drawSheet(target, overwrite)}>
        Save PNG
      </button>
      {contact.drawing && <div className="weapon-busy">Drawing the contact sheet...</div>}
      {contact.error && <div className="weapon-error" role="alert">{contact.error}</div>}
      {contact.sheet?.saved && (
        <pre className="weapon-log" data-testid="weapon-sheet-saved">Saved: {contact.sheet.saved}</pre>
      )}
    </fieldset>
  );
}

export function SheetPreview({ session }: { session: WeaponSession }) {
  const { sheet, reset } = session.contact;
  if (!sheet) return null;
  return (
    <div className="weapon-sheet">
      <button type="button" className="nif-mini-btn weapon-sheet-close" title="Close the contact sheet" onClick={reset}>
        <X size={14} />
      </button>
      <img src={`data:image/png;base64,${sheet.png}`} alt="Weapon contact sheet" />
    </div>
  );
}
