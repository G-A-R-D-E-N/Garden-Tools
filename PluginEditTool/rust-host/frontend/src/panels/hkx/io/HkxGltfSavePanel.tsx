import { useState } from 'react';
import { FileInput } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import { describeGltfSave, saveGltfAnimation } from './hkxWriteClient';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface Props {
  host?: HkxHost;
  skeletonPath: string;
  templatePath: string;
  disabled: boolean;
}

export default function HkxGltfSavePanel({ host, skeletonPath, templatePath, disabled }: Props) {
  const [template, setTemplate] = useState(templatePath);
  const [skeleton, setSkeleton] = useState(skeletonPath);
  const [gltf, setGltf] = useState('');
  const [output, setOutput] = useState('');
  const [animation, setAnimation] = useState('');
  const [skin, setSkin] = useState('');
  const [replaceAnnotations, setReplaceAnnotations] = useState(false);
  const [replaceMotion, setReplaceMotion] = useState(false);
  const [overwrite, setOverwrite] = useState(false);
  const [addTracks, setAddTracks] = useState(false);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const [seenTemplate, setSeenTemplate] = useState(templatePath);
  if (seenTemplate !== templatePath) {
    setSeenTemplate(templatePath);
    setTemplate(templatePath);
  }
  const [seenSkeleton, setSeenSkeleton] = useState(skeletonPath);
  if (seenSkeleton !== skeletonPath) {
    setSeenSkeleton(skeletonPath);
    setSkeleton(skeletonPath);
  }

  const save = async () => {
    if (!host) return;
    setBusy(true);
    setError('');
    setNotice('');
    try {
      const saved = await saveGltfAnimation(host, {
        templatePath: template, skeletonPath: skeleton, gltfPath: gltf, outputPath: output, animation, skin,
        replaceAnnotations, replaceMotion, overwrite, addTracks,
      });
      setNotice(describeGltfSave(saved));
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const off = disabled || busy;
  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><FileInput size={13} /> Save glTF animation into a template</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Template HKX</span>
          <input value={template} disabled={off} aria-label="Template HKX path"
                 placeholder="Template .hkx (one clip and its binding)" onChange={e => setTemplate(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton HKX</span>
          <input value={skeleton} disabled={off} aria-label="Skeleton HKX path"
                 placeholder="Skeleton .hkx" onChange={e => setSkeleton(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Source glTF / glb</span>
          <input value={gltf} disabled={off} aria-label="glTF path"
                 placeholder="glTF or glb file" onChange={e => setGltf(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Output HKX</span>
          <input value={output} disabled={off} aria-label="Output HKX path"
                 placeholder="New .hkx to write" onChange={e => setOutput(e.target.value)} />
        </div>
        <div className="hkx-field-row">
          <div className="hkx-field">
            <span className="hkx-field-label">Animation name</span>
            <input value={animation} disabled={off} aria-label="glTF animation name"
                   placeholder="animation name (optional)" onChange={e => setAnimation(e.target.value)} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">Skin name</span>
            <input value={skin} disabled={off} aria-label="glTF skin name"
                   placeholder="skin name (optional)" onChange={e => setSkin(e.target.value)} />
          </div>
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={replaceAnnotations} disabled={off}
                 onChange={e => setReplaceAnnotations(e.target.checked)} />
          replace the template's notes
        </label>
        <label className="hkx-check">
          <input type="checkbox" checked={replaceMotion} disabled={off}
                 onChange={e => setReplaceMotion(e.target.checked)} />
          replace the template's root motion
        </label>
        <label className="hkx-check">
          <input type="checkbox" checked={addTracks} disabled={off}
                 onChange={e => setAddTracks(e.target.checked)} />
          add tracks for bones the template lacks
        </label>
        <label className="hkx-check">
          <input type="checkbox" checked={overwrite} disabled={off}
                 onChange={e => setOverwrite(e.target.checked)} />
          overwrite an existing output
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !host || !template.trim() || !skeleton.trim() || !gltf.trim() || !output.trim()}
                  onClick={() => void save()}>
            Save animation
          </button>
        </div>
      </div>
      {notice && <div className="hkx-status" role="status">{notice}</div>}
      {error && <div className="papyrus-banner error" role="alert"><span className="papyrus-banner-text">{error}</span></div>}
    </div>
  );
}
