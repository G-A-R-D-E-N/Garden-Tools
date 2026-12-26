import { CheckCircle2, Download, DownloadCloud, FolderOpen, XCircle } from 'lucide-react';
import type { ArchiveFilterMode, ArchiveHost } from '../../core/backend';
import ArchivePreview from './ArchivePreview';
import type { ArchiveListingState, useArchiveExtract } from './useArchiveListing';

type Extract = ReturnType<typeof useArchiveExtract>;

export function ArchiveToolbar({ archive, list, extracting }: {
  archive: ArchiveHost | undefined; list: ArchiveListingState; extracting: boolean;
}) {
  const unavailable = !archive;
  const busy = list.listBusy || extracting;
  const listOnEnter = (e: React.KeyboardEvent) => { if (e.key === 'Enter' && !extracting) list.load(); };
  const browseArchive = async () => {
    if (!archive) return;
    const p = await archive.BrowseForFile('Select a BA2/BSA archive', 'Bethesda archive (*.ba2;*.bsa)|*.ba2;*.bsa|All files|*.*');
    if (p) { list.editArchivePath(p); list.load(p); }
  };
  return (
    <div className="archive-toolbar">
      <input className="archive-path-input" value={list.archivePath} onChange={e => list.editArchivePath(e.target.value)}
             placeholder="Path to a .ba2/.bsa…" onKeyDown={listOnEnter} />
      <button className="sidebar-action-btn" onClick={browseArchive} disabled={unavailable || extracting}>Browse…</button>
      <input className="archive-filter" value={list.filter} onChange={e => list.setFilter(e.target.value)}
             placeholder={list.filterMode === 'wildcard' ? 'Filter (e.g. *.nif)…' : 'Filter (contains)…'}
             onKeyDown={listOnEnter} />
      <select className="archive-filter-mode" value={list.filterMode} onChange={e => list.setFilterMode(e.target.value as ArchiveFilterMode)} title="Filter mode">
        <option value="simple">Contains</option>
        <option value="wildcard">Wildcard</option>
      </select>
      <button className="papyrus-run" onClick={() => list.load()} disabled={busy || unavailable || !list.archivePath.trim()}>
        {busy ? 'Loading…' : 'List'}
      </button>
    </div>
  );
}

function ArchiveMeta({ list }: { list: ArchiveListingState }) {
  const { meta, listStale } = list;
  if (!meta) return null;
  return (
    <div className="archive-meta">
      {meta.shownCount.toLocaleString()} of {meta.totalCount.toLocaleString()} entr{meta.totalCount === 1 ? 'y' : 'ies'} shown
      {meta.truncated && <span className="archive-truncated"> -- narrow with a filter to see the rest</span>}
      {listStale && <span className="archive-truncated"> -- the filter changed; List again before extracting</span>}
    </div>
  );
}

export function ArchiveEntries({ archive, list, extract }: {
  archive: ArchiveHost | undefined; list: ArchiveListingState; extract: Extract;
}) {
  const { entries, selected, previewPath, loaded } = list;
  const busy = list.listBusy || extract.extracting;
  if (!entries) {
    return <div className="nif-view-empty">{!archive ? 'Archive bridge unavailable.' : list.error || 'Pick a .ba2/.bsa, then List.'}</div>;
  }
  return (
    <>
      <ArchiveMeta list={list} />
      <table className="archive-table">
        <thead>
          <tr>
            <th><input type="checkbox" checked={entries.length > 0 && selected.size === entries.length} onChange={list.toggleAll} /></th>
            <th>Path</th>
            <th>Size</th>
          </tr>
        </thead>
        <tbody>
          {entries.map(e => (
            <tr key={e.path} className={previewPath === e.path ? 'archive-row-previewed' : undefined}>
              <td><input type="checkbox" checked={selected.has(e.path)} onChange={() => list.toggle(e.path)} /></td>
              <td className="archive-path"><button type="button" className="archive-path-link" title="Preview this entry" onClick={() => list.setPreviewPath(e.path)}>{e.path}</button></td>
              <td className="archive-size">{e.size.toLocaleString()} B</td>
            </tr>
          ))}
        </tbody>
      </table>

      {archive && loaded && previewPath && !list.listStale && (
        <ArchivePreview archive={archive} archivePath={loaded.path} innerPath={previewPath} />
      )}

      <div className="archive-actions">
        <button className="sidebar-action-btn" disabled={selected.size === 0 || busy} onClick={extract.extractSelected}>
          <Download size={13} /> Extract Selected ({selected.size})
        </button>
        <button className="sidebar-action-btn" disabled={busy} onClick={extract.extractAll}>
          <DownloadCloud size={13} /> Extract All{list.filter ? ' (matching filter)' : ''}
        </button>
        <label style={{ display: 'flex', alignItems: 'center', gap: 6, marginTop: 6, fontSize: 12 }}>
          <input type="checkbox" checked={extract.overwrite}
            onChange={e => extract.setOverwrite(e.target.checked)} disabled={busy} />
          Overwrite existing files
        </label>
      </div>
    </>
  );
}

export function ArchiveExtractBanner({ list, extract }: { list: ArchiveListingState; extract: Extract }) {
  const { result, lastOutDir } = list;
  if (!result) return null;
  const ok = /^Extracted/.test(result);
  return (
    <div className={`papyrus-banner ${ok ? 'ok' : 'error'}`}>
      {ok ? <CheckCircle2 size={15} /> : <XCircle size={15} />}
      <span className="papyrus-banner-text">{result}</span>
      {lastOutDir && <button className="papyrus-openfolder" onClick={extract.openOut} title={lastOutDir}><FolderOpen size={13} /> Open folder</button>}
    </div>
  );
}
