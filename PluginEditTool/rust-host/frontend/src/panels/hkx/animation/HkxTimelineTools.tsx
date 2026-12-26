import { useState } from 'react';
import { Scissors } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import { buildOp, describeClipEdit, editClip, OP_FIELDS, parseOps, type HkxClipEditReply } from './hkxTimelineClient';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface Props {
  host?: HkxHost;
  initialPath: string;
  initialSkeletonPath?: string;
  disabled: boolean;
}

function appendOp(ops: string, built: unknown): string {
  let list: unknown;
  try {
    list = JSON.parse(ops);
  } catch {
    throw new Error('edit ops are not valid JSON, fix the text before adding an op');
  }
  if (!Array.isArray(list)) throw new Error('edit ops must be a list, fix the text before adding an op');
  return JSON.stringify([...list, built]);
}

function OpForm({ ops, off, onAdded, onError, onClear }: {
  ops: string;
  off: boolean;
  onAdded: (next: string) => void;
  onError: (message: string) => void;
  onClear: () => void;
}) {
  const [formOp, setFormOp] = useState('trim');
  const [formValues, setFormValues] = useState<Record<string, string>>({});

  const addOp = () => {
    try {
      onAdded(appendOp(ops, buildOp(formOp, formValues)));
      setFormValues({});
    } catch (e) {
      onError(messageOf(e));
    }
  };

  return (
    <>
      <div className="hkx-field">
        <span className="hkx-field-label">Op to add</span>
        <select value={formOp} disabled={off} aria-label="Op to add"
                onChange={e => { setFormOp(e.target.value); setFormValues({}); }}>
          {Object.keys(OP_FIELDS).map(name => <option key={name} value={name}>{name}</option>)}
        </select>
      </div>
      {OP_FIELDS[formOp].map(field => field.kind === 'flag' ? (
        <label className="hkx-check" key={`${formOp}.${field.name}`}>
          <input type="checkbox" checked={formValues[field.name] === 'true'} disabled={off}
                 onChange={e => setFormValues({ ...formValues, [field.name]: e.target.checked ? 'true' : '' })} /> {field.label}
        </label>
      ) : (
        <div className="hkx-field" key={`${formOp}.${field.name}`}>
          <span className="hkx-field-label">{field.label}</span>
          <input value={formValues[field.name] ?? ''}
                 disabled={off} aria-label={field.label}
                 placeholder={field.optional ? `${field.label} (optional)` : field.label}
                 onChange={e => setFormValues({ ...formValues, [field.name]: e.target.value })} />
        </div>
      ))}
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={off} onClick={addOp}>Add op</button>
        <button className="sidebar-action-btn" disabled={off} onClick={onClear}>Clear ops</button>
      </div>
    </>
  );
}

export default function HkxTimelineTools({ host, initialPath, initialSkeletonPath = '', disabled }: Props) {
  const [path, setPath] = useState(initialPath);
  const [skeletonPath, setSkeletonPath] = useState(initialSkeletonPath);
  const [seenPath, setSeenPath] = useState(initialPath);
  const [seenSkeleton, setSeenSkeleton] = useState(initialSkeletonPath);
  const [ops, setOps] = useState('[{"op":"trim","first":0,"last":1}]');
  const [outPath, setOutPath] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [spline, setSpline] = useState<boolean | null>(null);
  const [previewed, setPreview] = useState<{ reply: HkxClipEditReply; inputs: string } | null>(null);
  const inputs = JSON.stringify([path, skeletonPath]);
  const preview = previewed?.inputs === inputs ? previewed.reply : null;
  const [notice, setNotice] = useState<{ text: string; inputs?: string } | null>(null);
  const status = notice && (notice.inputs ?? inputs) === inputs ? notice.text : '';
  if (seenPath !== initialPath) {
    setSeenPath(initialPath);
    setPath(initialPath);
    setPreview(null);
    setNotice(null);
  }
  if (seenSkeleton !== initialSkeletonPath) {
    setSeenSkeleton(initialSkeletonPath);
    setSkeletonPath(initialSkeletonPath);
    setPreview(null);
    setNotice(null);
  }
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const locked = disabled || busy;

  const run = async (save: boolean) => {
    if (!host || !path.trim()) return;
    setBusy(true);
    setError('');
    try {
      const reply = await editClip(host, path.trim(), parseOps(ops), save ? outPath.trim() : '',
        save && preview ? preview.source : '', overwrite, spline, skeletonPath.trim());
      setPreview(save ? null : { reply, inputs });
      setNotice({ text: describeClipEdit(reply), inputs: save ? undefined : inputs });
    } catch (e) {
      setError(messageOf(e));
      setNotice(null);
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Scissors size={13} /> Clip timeline edit</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Animation clip (.hkx)</span>
          <input value={path} disabled={locked} aria-label="Clip path"
                 placeholder="Path to the animation .hkx" onChange={e => { setPath(e.target.value); setPreview(null); }} />
        </div>
        <OpForm ops={ops} off={locked} onError={setError}
                onAdded={next => { setOps(next); setPreview(null); setError(''); }}
                onClear={() => { setOps('[]'); setPreview(null); }} />
        <div className="hkx-field">
          <span className="hkx-field-label">Edit operations JSON</span>
          <textarea value={ops} disabled={locked} aria-label="Edit ops" rows={4}
                    onChange={e => { setOps(e.target.value); setPreview(null); }} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton for mirror_pose (.hkx)</span>
          <input value={skeletonPath} disabled={locked} aria-label="Mirror skeleton path"
                 placeholder="Only needed by mirror_pose" onChange={e => { setSkeletonPath(e.target.value); setPreview(null); }} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Output clip (.hkx)</span>
          <input value={outPath} disabled={locked} aria-label="Output path"
                 placeholder="Output .hkx (needed to save)" onChange={e => setOutPath(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Storage format</span>
          <select value={spline === null ? 'keep' : spline ? 'spline' : 'plain'} disabled={locked}
                  aria-label="Clip storage"
                  onChange={e => { setSpline(e.target.value === 'keep' ? null : e.target.value === 'spline'); setPreview(null); }}>
            <option value="keep">Keep the source's storage</option>
            <option value="spline">Spline compressed</option>
            <option value="plain">Uncompressed</option>
          </select>
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={overwrite} disabled={locked}
                 onChange={e => { setOverwrite(e.target.checked); setPreview(null); }} /> Replace an existing file
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={locked || !path.trim()}
                  onClick={() => void run(false)}>
            Preview edit
          </button>
          <button className="sidebar-action-btn" disabled={locked || !path.trim() || !outPath.trim() || !preview}
                  onClick={() => void run(true)}>
            Save edit
          </button>
        </div>
      </div>

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {status ? <div className="hkx-status" role="status">{status}</div> : null}
    </div>
  );
}
