import { useRef, useState } from 'react';
import { ChevronDown, ChevronRight, GitCompare } from 'lucide-react';
import type { ArchiveCompareResult, ArchiveHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { parseArchiveReply } from './archiveReplies';

interface Compared { result: ArchiveCompareResult; a: string; b: string }

function CompareResults({ compare, stale }: { compare: Compared; stale: boolean }) {
  return (
    <div className="archive-compare-results">
      {stale && (
        <div className="nif-view-empty">These results were produced for different paths. Compare again to refresh.</div>
      )}
      <div className="archive-compare-summary">
        <span className="archive-compare-added">+{compare.result.added?.length ?? 0} added</span>
        <span className="archive-compare-removed">−{compare.result.removed?.length ?? 0} removed</span>
        <span className="archive-compare-changed">~{compare.result.changed?.length ?? 0} changed</span>
        <span className="archive-compare-identical">{compare.result.identicalCount ?? 0} identical</span>
      </div>
      {(['added', 'removed', 'changed'] as const).map(kind => {
        const list = compare.result[kind];
        if (!list || list.length === 0) return null;
        return (
          <div key={kind} className={`archive-compare-list archive-compare-list-${kind}`}>
            <div className="archive-compare-list-head">{kind.toUpperCase()} ({list.length})</div>
            {list.slice(0, 200).map(p => <div key={p} className="archive-compare-list-row">{p}</div>)}
            {list.length > 200 && <div className="archive-compare-list-row archive-compare-more">…and {list.length - 200} more</div>}
          </div>
        );
      })}
    </div>
  );
}

function useCompare(archive: ArchiveHost | undefined, archivePath: string) {
  const [compareB, setCompareB] = useState('');
  const [busy, setBusy] = useState(false);
  const [compare, setCompare] = useState<Compared | null>(null);
  const requestRef = useRef(0);
  const [error, setError] = useState('');

  const browse = async () => {
    if (!archive) return;
    const p = await archive.BrowseForFile('Select the archive to compare against', 'Bethesda archive (*.ba2;*.bsa)|*.ba2;*.bsa|All files|*.*');
    if (p) setCompareB(p);
  };

  const run = async () => {
    if (!archive || !archivePath.trim() || !compareB.trim()) return;
    const requestId = ++requestRef.current;
    const requestedA = archivePath;
    const requestedB = compareB;
    setBusy(true); setError(''); setCompare(null);
    try {
      const raw = await archive.Compare(requestedA, requestedB);
      if (requestId !== requestRef.current) return;
      const parsed = parseArchiveReply<ArchiveCompareResult>(raw);
      if (!parsed || typeof parsed !== 'object') throw new Error('the compare reply could not be read');
      if (parsed.error) throw new Error(parsed.error);
      setCompare({ result: parsed, a: requestedA, b: requestedB });
    } catch (e) {
      if (requestId === requestRef.current) setError('Could not compare: ' + errorText(e));
    } finally {
      if (requestId === requestRef.current) setBusy(false);
    }
  };

  return { compareB, setCompareB, busy, compare, error, browse, run };
}

export default function ArchiveCompareSection({ archive, archivePath }: { archive: ArchiveHost | undefined; archivePath: string }) {
  const [open, setOpen] = useState(false);
  const { compareB, setCompareB, busy, compare, error, browse, run } = useCompare(archive, archivePath);
  const unavailable = !archive;
  const stale = compare !== null && (compare.a !== archivePath || compare.b !== compareB);
  return (
    <div className="archive-compare-section">
      <button className="archive-compare-toggle" onClick={() => setOpen(o => !o)}>
        {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
        <GitCompare size={13} /> Compare with another archive
      </button>
      {open && (
        <div className="archive-compare-body">
          <div className="archive-compare-row">
            <span className="archive-compare-label">A:</span>
            <span className="archive-compare-path">{archivePath || '(pick an archive above first)'}</span>
          </div>
          <div className="archive-compare-row">
            <span className="archive-compare-label">B:</span>
            <input className="archive-path-input" value={compareB} onChange={e => setCompareB(e.target.value)} placeholder="Path to the archive to compare against…" />
            <button className="sidebar-action-btn" onClick={browse} disabled={unavailable}>Browse…</button>
            <button className="papyrus-run" onClick={run} disabled={busy || unavailable || !archivePath.trim() || !compareB.trim()}>
              {busy ? 'Comparing…' : 'Compare'}
            </button>
          </div>

          {error && <div className="nif-view-empty">{error}</div>}

          {compare && <CompareResults compare={compare} stale={stale} />}
        </div>
      )}
    </div>
  );
}
