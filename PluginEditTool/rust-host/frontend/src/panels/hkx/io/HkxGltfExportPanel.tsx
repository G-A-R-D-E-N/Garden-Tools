import { useState } from 'react';
import { FileOutput } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import { messageOf } from '../hkxPanelParsing';
import { describeGltfExport, exportGltfAnimation } from './hkxWriteClient';

interface Props {
  host?: HkxHost;
  skeletonPath: string;
  clipPath: string;
  disabled: boolean;
}

export default function HkxGltfExportPanel({ host, skeletonPath, clipPath, disabled }: Props) {
  const [clip, setClip] = useState(clipPath);
  const [skeleton, setSkeleton] = useState(skeletonPath);
  const [output, setOutput] = useState('');
  const [name, setName] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [result, setResult] = useState<{ text: string; failed: boolean; clip: string; skeleton: string } | null>(null);
  const [busy, setBusy] = useState(false);

  const [seenClip, setSeenClip] = useState(clipPath);
  if (seenClip !== clipPath) {
    setSeenClip(clipPath);
    setClip(clipPath);
  }
  const [seenSkeleton, setSeenSkeleton] = useState(skeletonPath);
  if (seenSkeleton !== skeletonPath) {
    setSeenSkeleton(skeletonPath);
    setSkeleton(skeletonPath);
  }

  const run = async () => {
    if (!host) return;
    setBusy(true);
    setResult(null);
    try {
      const saved = await exportGltfAnimation(host, {
        clipPath: clip, skeletonPath: skeleton, outputPath: output, name, overwrite,
      });
      setResult({ text: describeGltfExport(saved), failed: false, clip, skeleton });
    } catch (e) {
      setResult({ text: messageOf(e), failed: true, clip, skeleton });
    } finally {
      setBusy(false);
    }
  };

  const off = disabled || busy;
  const shown = result && (result.clip === clip && result.skeleton === skeleton
    ? result.text : `For ${result.clip} with ${result.skeleton}: ${result.text}`);
  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><FileOutput size={13} /> Export animation to glTF</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Clip HKX</span>
          <input value={clip} disabled={off} aria-label="Export clip HKX path"
                 placeholder="Animation .hkx" onChange={e => setClip(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Skeleton HKX</span>
          <input value={skeleton} disabled={off} aria-label="Export skeleton HKX path"
                 placeholder="Skeleton .hkx" onChange={e => setSkeleton(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Output glb</span>
          <input value={output} disabled={off} aria-label="Output glb path"
                 placeholder="New .glb to write" onChange={e => setOutput(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Animation name</span>
          <input value={name} disabled={off} aria-label="Exported animation name"
                 placeholder="animation name (optional)" onChange={e => setName(e.target.value)} />
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={overwrite} disabled={off}
                 onChange={e => setOverwrite(e.target.checked)} />
          overwrite an existing glb
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !host || !clip.trim() || !skeleton.trim() || !output.trim()}
                  onClick={() => void run()}>
            Export glb
          </button>
        </div>
      </div>
      {result && !result.failed && <div className="hkx-status" role="status">{shown}</div>}
      {result?.failed && <div className="papyrus-banner error" role="alert"><span className="papyrus-banner-text">{shown}</span></div>}
    </div>
  );
}
