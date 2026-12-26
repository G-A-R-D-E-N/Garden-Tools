import { useState } from 'react';
import { Megaphone, X } from 'lucide-react';
import { getCreations } from '../../core/backend';
import type { Creation } from '../../core/hosts/creations';
import DraftEditor from './DraftEditor';
import { useCutoff, useHostCall, useListing } from './useCreations';
import '../papyrus/PapyrusPanel.css';
import '../archive/ArchivePanel.css';
import './CreationsPanel.css';

interface TableProps {
  items: Creation[];
  picked: ReadonlySet<string>;
  onToggle: (id: string) => void;
}

function ListingTable({ items, picked, onToggle }: TableProps) {
  return (
    <table className="archive-table">
      <thead>
        <tr><th /><th>Title</th><th>Author</th><th>Price</th><th>Released</th></tr>
      </thead>
      <tbody>
        {items.map(item => (
          <tr key={item.id}>
            <td>
              <input type="checkbox" checked={picked.has(item.id)} onChange={() => onToggle(item.id)}
                aria-label={`Pick ${item.title}`} />
            </td>
            <td title={item.overview || item.description}>{item.title}</td>
            <td>{item.author}</td>
            <td>{item.price}</td>
            <td>{item.published}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

const matches = (item: Creation, needle: string, since: string) =>
  (!since || item.published >= since) &&
  [item.title, item.author, ...item.categories].some(text => text.toLowerCase().includes(needle));

export default function CreationsPanel({ onClose }: { onClose: () => void }) {
  const host = getCreations();
  const { busy, error, setError, notice, run } = useHostCall();
  const listing = useListing(host, run);
  const [filter, setFilter] = useState('');
  const [since, setSince] = useCutoff(host, setError);

  const needle = filter.trim().toLowerCase();
  const shown = listing.items.filter(item => matches(item, needle, since));
  const picked = listing.items.filter(item => listing.picked.has(item.id));

  const saveImages = () => run(async () => {
    if (!host) return;
    const folder = await host.BrowseForImageFolder();
    if (!folder) return;
    const reply = await host.SaveImages(folder, picked.map(item => item.id));
    const done = `${reply.saved} images saved to ${reply.folder}, ${reply.skipped} already there.`;
    return [done, ...reply.failed].join(' ');
  });

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel archive-modal creations-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Megaphone size={16} /> Creation Posts</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!host && <div className="papyrus-warn">Creation Posts needs the FO4IDE host.</div>}

        <div className="archive-toolbar">
          <button className="papyrus-run" disabled={!host || busy} onClick={listing.fetchFirst}>
            {busy ? 'Working…' : 'Fetch listing'}
          </button>
          {listing.hasMore && (
            <button className="sidebar-action-btn" disabled={busy} onClick={listing.fetchMore}>Load more</button>
          )}
          <input className="archive-path-input" value={filter} onChange={e => setFilter(e.target.value)}
            placeholder="Filter by title, author or category…" aria-label="Filter Creations" />
          <label className="archive-meta">
            Released since <input type="date" value={since} onChange={e => setSince(e.target.value)} />
          </label>
          <button className="sidebar-action-btn" disabled={!host || busy || picked.length === 0} onClick={saveImages}>
            Save images of {picked.length} picked
          </button>
        </div>

        <div className="archive-body">
          {error && <div className="papyrus-banner error"><span className="papyrus-banner-text">{error}</span></div>}
          {notice && <div className="archive-meta" role="status">{notice}</div>}
          <div className="archive-meta">
            {listing.items.length} loaded, {shown.length} shown, {picked.length} picked. Paid Fallout 4 Creations,
            newest created first. Nothing is requested until you press a button.
          </div>
          {listing.items.length > 0 && (
            <div className="creations-listing">
              <ListingTable items={shown} picked={listing.picked} onToggle={listing.toggle} />
            </div>
          )}
          <DraftEditor host={host} picked={picked} busy={busy} run={run} setError={setError} />
        </div>
      </div>
    </div>
  );
}
