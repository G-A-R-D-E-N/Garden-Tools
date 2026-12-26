import type { HkxAnimationEntry, HkxAnimationIndexReply } from './hkxAnimationIndexClient';
import { PAGE, type OpenAsset, type RunIndex } from './useAnimationIndex';

interface Actions {
  off: boolean;
  onRun: RunIndex;
  onOpen: OpenAsset;
  onPickSkeleton: (path: string) => void;
  onPickAnimation: (path: string) => void;
}

function IndexEntry({ entry, offset, off, onRun, onOpen, onPickSkeleton, onPickAnimation }: Actions & {
  entry: HkxAnimationEntry;
  offset: number;
}) {
  return (
    <li>
      <span>
        {entry.path} [{entry.kind}] from {entry.provider.label}
        {entry.provider.origin === 'archive' ? ' (archive)' : ''}
        {entry.shadowed.length > 0 ? `, shadows ${entry.shadowed.map(p => p.label).join(', ')}` : ''}
      </span>
      {entry.kind === 'animation' ? (
        <button className="sidebar-action-btn" disabled={off} aria-label={`Use animation ${entry.path}`}
                onClick={() => void onOpen(entry.provider, entry.path, onPickAnimation)}>Use as animation</button>
      ) : null}
      {entry.kind === 'skeleton' ? (
        <button className="sidebar-action-btn" disabled={off} aria-label={`Use skeleton ${entry.path}`}
                onClick={() => void onOpen(entry.provider, entry.path, onPickSkeleton)}>Use as skeleton</button>
      ) : null}
      <button className="sidebar-action-btn" disabled={off} aria-label={`Match actor ${entry.path}`}
              onClick={() => void onRun({ resolvePath: entry.path, offset })}>
        Match actor
      </button>
    </li>
  );
}

export default function HkxAnimationIndexResults({ reply, ...actions }: Actions & { reply: HkxAnimationIndexReply }) {
  const { off, onRun } = actions;
  const hidden = reply.facets.projects.hidden + reply.facets.races.hidden + reply.facets.characters.hidden;
  return (
    <>
      <datalist id="hkx-index-projects">{reply.facets.projects.values.map(v => <option key={v} value={v} />)}</datalist>
      <datalist id="hkx-index-races">{reply.facets.races.values.map(v => <option key={v} value={v} />)}</datalist>
      <datalist id="hkx-index-characters">{reply.facets.characters.values.map(v => <option key={v} value={v} />)}</datalist>
      <div className="hkx-status" aria-label="Index sources">
        Winning order: {reply.sources.map(source => source.label).join(' > ')}
      </div>
      {reply.notes.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Index notes">
          {reply.notes.map(note => <li key={note}>{note}</li>)}
        </ul>
      ) : null}
      {hidden > 0 ? (
        <div className="hkx-tool-note">{hidden} filter suggestion(s) are not listed; type the name to filter by it.</div>
      ) : null}
      <ul className="hkx-list" role="list" aria-label="Animation index entries">
        {reply.entries.map(entry => <IndexEntry key={entry.path} entry={entry} offset={reply.offset} {...actions} />)}
      </ul>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={off || reply.offset === 0}
                onClick={() => void onRun({ offset: Math.max(0, reply.offset - PAGE) })}>Previous page</button>
        <button className="sidebar-action-btn" disabled={off || !reply.truncated}
                onClick={() => void onRun({ offset: reply.offset + PAGE })}>Next page</button>
      </div>
    </>
  );
}
