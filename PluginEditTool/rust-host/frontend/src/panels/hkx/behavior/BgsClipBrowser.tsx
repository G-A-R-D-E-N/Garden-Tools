import { useMemo, useState } from 'react';
import { Film } from 'lucide-react';
import { CLIP_OWNER, type HkxAuthoringClip, type HkxAuthoringModel, type HkxBehaviorEdit } from './behaviorAuthoringClient';
import { parseStrictNumber } from './bgsGraphLayout';

export interface BgsClipBrowserProps {
  model: HkxAuthoringModel | null;
  activeClipIndex: number | null;
  onSelectClip: (clipIndex: number) => void;
  onLiveSpeedChange: (speed: number) => void;
  onQueueEdit: (edit: HkxBehaviorEdit) => void;
  disabled: boolean;
}

interface ClipDrafts {
  speed: string | null;
  start: string | null;
  cropStart: string | null;
  cropEnd: string | null;
}

const NO_DRAFTS: ClipDrafts = { speed: null, start: null, cropStart: null, cropEnd: null };

function LiveClipProperties({ clip, drafts, fieldError, onDraft, onSpeed, onCommit }: {
  clip: HkxAuthoringClip; drafts: ClipDrafts; fieldError: string; onDraft: (change: Partial<ClipDrafts>) => void;
  onSpeed: (raw: string) => void; onCommit: (fieldName: string, raw: string | null) => void;
}) {
  return (
    <div style={{ display: 'flex', flexDirection: 'column', gap: 5, marginTop: 4 }}>
      <div className="bgs-section-title">Live Clip Properties</div>
      {fieldError && <div className="papyrus-warn">{fieldError}</div>}
      <div className="bgs-prop-row">
        <span>Speed</span>
        <input
          aria-label="Live clip speed"
          value={drafts.speed ?? String(clip.playback_speed ?? 1)}
          onChange={e => onSpeed(e.target.value)}
          onBlur={() => onCommit('playbackSpeed', drafts.speed)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>Start time</span>
        <input
          aria-label="Live clip start time"
          value={drafts.start ?? String(clip.start_time ?? 0)}
          onChange={e => onDraft({ start: e.target.value })}
          onBlur={() => onCommit('startTime', drafts.start)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>Crop start</span>
        <input
          aria-label="Live clip crop start"
          value={drafts.cropStart ?? String(clip.crop_start ?? 0)}
          onChange={e => onDraft({ cropStart: e.target.value })}
          onBlur={() => onCommit('cropStartAmountLocalTime', drafts.cropStart)}
        />
      </div>
      <div className="bgs-prop-row">
        <span>Crop end</span>
        <input
          aria-label="Live clip crop end"
          value={drafts.cropEnd ?? String(clip.crop_end ?? 0)}
          onChange={e => onDraft({ cropEnd: e.target.value })}
          onBlur={() => onCommit('cropEndAmountLocalTime', drafts.cropEnd)}
        />
      </div>
    </div>
  );
}

export default function BgsClipBrowser({
  model,
  activeClipIndex,
  onSelectClip,
  onLiveSpeedChange,
  onQueueEdit,
  disabled,
}: BgsClipBrowserProps) {
  const [query, setQuery] = useState('');
  const [drafts, setDrafts] = useState<ClipDrafts>(NO_DRAFTS);
  const [fieldError, setFieldError] = useState('');

  const clips = useMemo(() => {
    if (!model) return [];
    const q = query.trim().toLowerCase();
    return model.clips
      .map((clip, index) => ({
        clip,
        index,
        nodeName: model.nodes[clip.node]?.name || `Clip #${index}`,
      }))
      .filter(
        item =>
          !q ||
          item.nodeName.toLowerCase().includes(q) ||
          item.clip.animation.toLowerCase().includes(q),
      );
  }, [model, query]);

  if (!model || model.clips.length === 0) return null;

  const activeClip = activeClipIndex !== null ? model.clips[activeClipIndex] ?? null : null;

  const pickClip = (index: number) => {
    setDrafts(NO_DRAFTS);
    setFieldError('');
    onSelectClip(index);
  };

  const patch = (change: Partial<ClipDrafts>) => setDrafts(d => ({ ...d, ...change }));

  const handleSpeedInput = (raw: string) => {
    patch({ speed: raw });
    const parsed = parseStrictNumber(raw, false);
    if (parsed.ok && parsed.value > 0) {
      setFieldError('');
      onLiveSpeedChange(parsed.value);
    }
  };

  const commitField = (fieldName: string, raw: string | null) => {
    if (activeClipIndex === null || raw === null) return;
    const parsed = parseStrictNumber(raw, false);
    if (!parsed.ok) {
      setFieldError(`${fieldName}: ${parsed.reason}`);
      return;
    }
    setFieldError('');
    onQueueEdit({
      kind: 'set_generator_field',
      flags: CLIP_OWNER,
      index: activeClipIndex,
      name: fieldName,
      real: parsed.value,
    });
  };

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Film size={13} /> Behavior Clips ({model.clips.length})</div>
      <div className="hkx-tool-body bgs-clip-browser">
        <input
          className="bgs-filter-input"
          aria-label="Filter behavior clips"
          value={query}
          onChange={e => setQuery(e.target.value)}
          placeholder="Filter clips by name or animation…"
        />
        <div className="bgs-clip-list" role="list" aria-label="Behavior clip list">
          {clips.map(item => (
            <button
              key={item.index}
              type="button"
              disabled={disabled}
              className={`bgs-clip-item ${activeClipIndex === item.index ? 'active' : ''}`}
              onClick={() => pickClip(item.index)}
              title={`${item.nodeName} → ${item.clip.animation}`}
            >
              <span className="bgs-clip-name">
                <strong>{item.nodeName}</strong> · {item.clip.animation.split(/[\\/]/).pop() ?? item.clip.animation}
              </span>
              <span className="bgs-clip-speed">{(item.clip.playback_speed ?? 1).toFixed(2)}x</span>
            </button>
          ))}
        </div>

        {activeClip && activeClipIndex !== null && (
          <LiveClipProperties clip={activeClip} drafts={drafts} fieldError={fieldError} onDraft={patch}
                              onSpeed={handleSpeedInput} onCommit={commitField} />
        )}
      </div>
    </div>
  );
}
