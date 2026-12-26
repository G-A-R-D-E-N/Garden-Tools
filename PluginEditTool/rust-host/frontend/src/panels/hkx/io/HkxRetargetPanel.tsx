import { useState } from 'react';
import { Shuffle } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import HkxRetargetLimbs from './HkxRetargetLimbs';
import {
  describeBatch, describeRetarget, retargetBatch, retargetClip, type HkxBatchReply, type HkxBonePair, type HkxGripRow,
  type HkxLimb, type HkxRetargetReply, type HkxRetargetRequest,
} from './hkxRetargetClient';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface Props {
  host?: HkxHost;
  skeletonPath: string;
  clipPath: string;
  disabled: boolean;
}

interface Mapping {
  key: string;
  reply: HkxRetargetReply;
}

export default function HkxRetargetPanel({ host, skeletonPath, clipPath, disabled }: Props) {
  const [clip, setClip] = useState(clipPath);
  const [source, setSource] = useState(skeletonPath);
  const [target, setTarget] = useState('');
  const [output, setOutput] = useState('');
  const [matchNames, setMatchNames] = useState(true);
  const [overwrite, setOverwrite] = useState(false);
  const [mapping, setMapping] = useState<Mapping | null>(null);
  const [overridesByPair, setOverridesByPair] = useState<Record<string, Record<string, string>>>({});
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const [feet, setFeet] = useState<HkxLimb[]>([]);
  const [grips, setGrips] = useState<HkxGripRow[]>([]);
  const [sourcePose, setSourcePose] = useState('');
  const [targetPose, setTargetPose] = useState('');
  const [clipFolder, setClipFolder] = useState('');
  const [outputFolder, setOutputFolder] = useState('');
  const [failed, setFailed] = useState<HkxBatchReply['failed']>([]);

  const [seenClip, setSeenClip] = useState(clipPath);
  if (seenClip !== clipPath) {
    setSeenClip(clipPath);
    setClip(clipPath);
  }
  const [seenSkeleton, setSeenSkeleton] = useState(skeletonPath);
  if (seenSkeleton !== skeletonPath) {
    setSeenSkeleton(skeletonPath);
    setSource(skeletonPath);
  }

  const pairKey = JSON.stringify([source.trim(), target.trim()]);
  const key = JSON.stringify([source.trim(), target.trim(), matchNames]);
  const current = mapping?.key === key ? mapping : null;
  const overrides = overridesByPair[pairKey] ?? {};
  const pairs: HkxBonePair[] = Object.entries(overrides)
    .map(([bone, from]) => ({ source: from, target: bone }));

  const request = (clipPath: string, outputPath: string): HkxRetargetRequest => ({
    clipPath, sourcePath: source, targetPath: target, outputPath, boneMap: pairs, matchNames, overwrite, feet, grips,
    sourcePosePath: sourcePose, targetPosePath: targetPose,
  });

  const attempt = async (work: (bridge: HkxHost) => Promise<void>) => {
    if (!host) return;
    setBusy(true);
    setError('');
    setNotice('');
    setFailed([]);
    try {
      await work(host);
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const run = (save: boolean) => attempt(async bridge => {
    const reply = await retargetClip(bridge, save ? request(clip, output) : request('', ''));
    if (!save) setMapping({ key, reply });
    if (reply.ok) setNotice(describeRetarget(reply));
    else setError(`${reply.status}: ${reply.message}`);
  });

  const runFolder = () => attempt(async bridge => {
    const reply = await retargetBatch(bridge, request(clipFolder, outputFolder));
    setFailed(reply.failed);
    setNotice(describeBatch(reply));
  });

  const choose = (bone: string, from: string) => {
    setOverridesByPair(prev => ({
      ...prev,
      [pairKey]: { ...(prev[pairKey] ?? {}), [bone]: from },
    }));
  };

  const off = disabled || busy;
  const noRigs = off || !host || !source.trim() || !target.trim();
  const sourceOf = new Map<string, string>(current?.reply.mapped.map(pair => [pair.target, pair.source] as const));
  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Shuffle size={13} /> Retarget animation</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Clip HKX</span>
          <input value={clip} disabled={off} aria-label="Clip HKX path"
                 placeholder="Animation .hkx made for the source skeleton" onChange={e => setClip(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Source skeleton HKX</span>
          <input value={source} disabled={off} aria-label="Source skeleton HKX path"
                 placeholder="Skeleton the clip was made for" onChange={e => setSource(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Target skeleton HKX</span>
          <input value={target} disabled={off} aria-label="Target skeleton HKX path"
                 placeholder="Skeleton to move the clip to" onChange={e => setTarget(e.target.value)} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Output HKX</span>
          <input value={output} disabled={off} aria-label="Retargeted HKX path"
                 placeholder="New .hkx to write" onChange={e => setOutput(e.target.value)} />
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={matchNames} disabled={off} onChange={e => setMatchNames(e.target.checked)} />
          match bones by name
        </label>
        <label className="hkx-check">
          <input type="checkbox" checked={overwrite} disabled={off} onChange={e => setOverwrite(e.target.checked)} />
          overwrite an existing output
        </label>
        <div className="hkx-field">
          <span className="hkx-field-label">Calibration poses (optional, both or neither)</span>
          <input value={sourcePose} disabled={off} aria-label="Source calibration pose HKX path"
                 placeholder="Source skeleton posed like the target pose" onChange={e => setSourcePose(e.target.value)} />
          <input value={targetPose} disabled={off} aria-label="Target calibration pose HKX path"
                 placeholder="Target skeleton in the matching pose" onChange={e => setTargetPose(e.target.value)} />
        </div>
        <HkxRetargetLimbs feet={feet} grips={grips} bones={current?.reply.target_bones ?? []} disabled={off}
                          onFeet={setFeet} onGrips={setGrips} />
        <div className="hkx-tool-note">
          Differences between the two reference poses (T pose against A pose) carry into the result unless a calibration
          pose pair is given. Only the feet and hands listed above are pinned, and additive clips take none of them.
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={noRigs} onClick={() => void run(false)}>
            Show bone mapping
          </button>
          <button className="sidebar-action-btn" disabled={noRigs || !clip.trim() || !output.trim()}
                  onClick={() => void run(true)}>
            Retarget and save
          </button>
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">Whole folder</span>
          <input value={clipFolder} disabled={off} aria-label="Clip folder path"
                 placeholder="Folder of .hkx clips made for the source skeleton" onChange={e => setClipFolder(e.target.value)} />
          <input value={outputFolder} disabled={off} aria-label="Retargeted folder path"
                 placeholder="Folder to write, outside the clip folder" onChange={e => setOutputFolder(e.target.value)} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={noRigs || !clipFolder.trim() || !outputFolder.trim()}
                  onClick={() => void runFolder()}>
            Retarget folder
          </button>
        </div>
        {failed.length > 0 && (
          <ul className="hkx-list" aria-label="Clips that were not saved">
            {failed.map(entry => <li key={entry.clip}>{entry.clip}: {entry.reason}</li>)}
          </ul>
        )}
        {current && (
          <ul className="hkx-list">
            {current.reply.target_bones.map((bone, index) => (
              <li key={`${index}:${bone}`}>
                <span className="hkx-field-label">{bone}</span>
                <select value={overrides[bone] ?? sourceOf.get(bone) ?? ''} disabled={off}
                        aria-label={`Source bone for ${bone}`} onChange={e => choose(bone, e.target.value)}>
                  <option value="">(reference pose)</option>
                  {current.reply.source_bones.map((from, at) => <option key={`${at}:${from}`} value={from}>{from}</option>)}
                </select>
              </li>
            ))}
          </ul>
        )}
      </div>
      {notice && <div className="hkx-status" role="status">{notice}</div>}
      {error && <div className="papyrus-banner error" role="alert"><span className="papyrus-banner-text">{error}</span></div>}
    </div>
  );
}
