import { ChevronLeft, ChevronRight, Play } from 'lucide-react';
import type { HkxBone } from '../../core/backend';
type RigPartition = { name: string; named: boolean; start_bone: number; num_bones: number };
type RigSlot = { name: string; named: boolean };
type RigLike = { partitions?: RigPartition[]; float_slots?: RigSlot[] } | null;
const PLAYBACK_SPEEDS = [0.25, 0.5, 1, 1.5, 2];
function normalizeSpeed(value: number): number { return Number.isFinite(value) && value > 0 ? value : 1; }
function fmt(v: readonly number[]): string { return v.map(n => n.toFixed(3)).join(', '); }
export interface HkxPlaybackDetailsProps {
  clip: { duration: number; frameCount: number } | null;
  time: number;
  setPlaying: React.Dispatch<React.SetStateAction<boolean>>;
  playing: boolean;
  moveTo: (t: number) => void;
  stepFrame: (d: number) => void;
  duration: number;
  stale: boolean;
  speed: number;
  setSpeed: (v: number) => void;
  frameIndex: number;
  localBones: HkxBone[] | null;
  selected: number;
  setSelected: (i: number) => void;
  bone: HkxBone | null | undefined;
  rig: RigLike;
}
export function HkxPlaybackDetails({
  clip, time, setPlaying, playing, moveTo, stepFrame, duration, stale, speed, setSpeed, frameIndex,
  localBones, selected, setSelected, bone, rig,
}: HkxPlaybackDetailsProps) {
  return (<>
                  {clip && (
                    <div className="hkx-tool-card">
                      <div className="hkx-timeline">
                        <div className="nif-geo-info">{clip.duration.toFixed(3)} s · {clip.frameCount} frames</div>
                        <input type="range" aria-label="Time" min={0} max={clip.duration} step="any" value={time}
                          onChange={e => { setPlaying(false); moveTo(Number(e.target.value)); }} />
                        <div className="hkx-controls">
                          <button className="sidebar-action-btn" title="Step back one frame" onClick={() => stepFrame(-1)}>
                            <ChevronLeft size={14} />
                          </button>
                          <button className="sidebar-action-btn" disabled={duration <= 0 || stale} onClick={() => setPlaying(p => !p)}>
                            {playing ? 'Pause' : <><Play size={13} /> Play</>}
                          </button>
                          <button className="sidebar-action-btn" title="Step forward one frame" onClick={() => stepFrame(1)}>
                            <ChevronRight size={14} />
                          </button>
                          <label className="hkx-check">
                            Speed
                            <select value={speed} aria-label="Playback speed" onChange={e => setSpeed(normalizeSpeed(Number(e.target.value)))}>
                              {PLAYBACK_SPEEDS.map(value => <option key={value} value={value}>{value}x</option>)}
                            </select>
                          </label>
                          <span className="hkx-time">{time.toFixed(3)} s · frame {frameIndex}</span>
                        </div>
                      </div>
                    </div>
                  )}

                  {localBones && (
                    <div className="hkx-tool-card">
                      <div className="nif-geo-info">Bones (local pose at this time)</div>
                      <ul className="hkx-bones">
                        {localBones.map((b, i) => (
                          <li key={i}>
                            <button className={i === selected ? 'active' : ''} onClick={() => setSelected(i)}>{b.name}</button>
                          </li>
                        ))}
                      </ul>
                      {bone && (
                        <div className="hkx-bone-detail">
                          <div>{bone.name}</div>
                          <div>translation: {fmt(bone.translation)}</div>
                          <div>rotation (x, y, z, w): {fmt(bone.rotation)}</div>
                        </div>
                      )}
                    </div>
                  )}

                  {rig && (rig.partitions?.length ?? 0) > 0 && (
                    <div className="hkx-tool-card">
                      <div className="nif-geo-info">Partitions</div>
                      <ul className="hkx-bones">
                        {(rig.partitions ?? []).map((p, i) => (
                          <li key={i}>{p.named ? p.name : `partition ${i}`} · bones {p.start_bone}–{p.start_bone + p.num_bones - 1}</li>
                        ))}
                      </ul>
                    </div>
                  )}

                  {rig && (rig.float_slots?.length ?? 0) > 0 && (
                    <div className="hkx-tool-card">
                      <div className="nif-geo-info">Float slots</div>
                      <ul className="hkx-bones">
                        {(rig.float_slots ?? []).map((s, i) => (
                          <li key={i}>{s.named ? s.name : `slot ${i}`}</li>
                        ))}
                      </ul>
                    </div>
                  )}
  </>);
}
