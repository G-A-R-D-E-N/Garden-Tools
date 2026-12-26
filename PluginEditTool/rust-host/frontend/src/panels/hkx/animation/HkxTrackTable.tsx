import { useState } from 'react';
import { Table as TableIcon } from 'lucide-react';
import type { HkxAnimationInspect, HkxHost } from '../../../core/backend';
import HkxTrackCurves from './HkxTrackCurves';
import { filterTracks, trackRows } from './hkxTrackRows';
import { useTrackRequests } from './useTrackRequests';

interface Props {
  host?: HkxHost;
  clipPath: string;
  skeletonPath?: string;
  disabled: boolean;
}

function TrackMatches({ names, filter, locked, onShow }: {
  names: HkxAnimationInspect;
  filter: string;
  locked: boolean;
  onShow: (track: number) => void;
}) {
  const matches = filterTracks(names, filter);
  return (
    <div className="hkx-action-row" role="group" aria-label="Matching tracks">
      {matches.length === 0 ? <span className="hkx-status">no track matches</span> : (
        <>
          <span className="hkx-status">
            {matches.length} of {names.tracks?.length ?? 0} tracks
            {names.track_name_source && names.track_name_source !== 'none' ? ` named from the ${names.track_name_source} skeleton` : ''}
          </span>
          {matches.map(match => (
            <button key={match.index} className="sidebar-action-btn" disabled={locked}
                    onClick={() => onShow(match.index)}>
              {match.index} {match.name}
            </button>
          ))}
        </>
      )}
    </div>
  );
}

function TrackFrames({ reply }: { reply: HkxAnimationInspect }) {
  const page = reply.track;
  const flags = reply.tracks?.find(track => track.index === page?.index);
  const table = trackRows(reply);
  const trackName = page ? reply.tracks?.find(track => track.index === page.index)?.name : undefined;
  if (!page) return null;
  return (
    <>
      <div className="hkx-status" role="status">
        Track {page.index}{trackName ? ` (${trackName})` : ''} of {reply.track_count}: {page.frames} frames
        {page.truncated ? `, first ${page.shown} shown` : ''}
        {flags ? ` · animated: ${[flags.translation_animated && 'translation', flags.rotation_animated && 'rotation',
          flags.scale_animated && 'scale'].filter(Boolean).join(', ') || 'none'}` : ''}
      </div>
      <HkxTrackCurves page={page} scaled={table.scaled} />
      <div className="hkx-table-wrap">
        <table className="nif-flags-table" aria-label="Track frames">
          <thead>
            <tr><th>Frame</th><th>Time (s)</th><th>Translation</th><th>Rotation</th><th>Scale</th></tr>
          </thead>
          <tbody>
            {table.rows.map(row => (
              <tr key={row.frame}>
                <td>{row.frame}</td><td>{row.time.toFixed(3)}</td><td>{row.position}</td><td>{row.rotation}</td><td>{row.scale}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </>
  );
}

export default function HkxTrackTable({ host, clipPath, skeletonPath = '', disabled }: Props) {
  const [filter, setFilter] = useState('');
  const { index, typeIndex, reply, names, error, busy, findTracks, show } = useTrackRequests(host, clipPath, skeletonPath);
  const locked = disabled || busy;

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><TableIcon size={13} /> Clip tracks</div>
      <div className="hkx-tool-body">
        <div className="hkx-field-row">
          <div className="hkx-field">
            <span className="hkx-field-label">Track index</span>
            <input value={index} disabled={locked} aria-label="Track index"
                   onChange={e => typeIndex(e.target.value)} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">Bone name filter</span>
            <input value={filter} disabled={locked} aria-label="Track filter"
                   placeholder="Filter tracks by bone name" onChange={e => setFilter(e.target.value)} />
          </div>
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={locked || !clipPath}
                  onClick={() => void show()}>
            Show track
          </button>
          <button className="sidebar-action-btn" disabled={locked || !clipPath}
                  onClick={() => void findTracks()}>
            Find tracks
          </button>
        </div>
      </div>
      {names ? <TrackMatches names={names} filter={filter} locked={locked} onShow={track => void show(track)} /> : null}
      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {reply ? <TrackFrames reply={reply} /> : null}
    </div>
  );
}
