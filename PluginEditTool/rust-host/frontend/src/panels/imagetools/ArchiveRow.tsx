import type { ArchiveHost, ImageArchiveList, ImageToolsHost } from '../../core/backend';
import { useImageTask } from './imageToolsHooks';
import { ErrorBanner, PathRow } from './ImageFields';
import { ARCHIVE_DIALOG_FILTER } from './imageToolsModel';

export default function ArchiveRow({ host, files, archive, onArchive, entriesId }: {
  host?: ImageToolsHost;
  files?: ArchiveHost;
  archive: string;
  onArchive: (archive: string) => void;
  entriesId: string;
}) {
  const listing = useImageTask<ImageArchiveList>();

  const change = (path: string) => {
    listing.reset();
    onArchive(path);
  };
  const list = (path: string) => {
    if (!host?.ListArchiveImages || path.trim() === '') return;
    void listing.run(() => host.ListArchiveImages({ archive: path.trim() }));
  };
  const browse = async () => {
    const path = await files?.BrowseForFile('Select a BA2 archive', ARCHIVE_DIALOG_FILTER);
    if (!path) return;
    change(path);
    list(path);
  };

  return (
    <>
      <PathRow label="Source archive" value={archive} onChange={change} placeholder="Optional: a .ba2 to read the source from…">
        <button className="sidebar-action-btn" onClick={browse}>Archive…</button>
        <button className="sidebar-action-btn" onClick={() => list(archive)} disabled={archive.trim() === '' || listing.busy}>
          List entries
        </button>
      </PathRow>
      <datalist id={entriesId}>
        {listing.result?.entries.map(entry => <option key={entry} value={entry} />)}
      </datalist>
      <ErrorBanner error={listing.error} />
      {listing.result && (
        <div className="archive-meta">
          {listing.result.entries.length.toLocaleString()} image entries{listing.result.truncated ? ' (first ones only)' : ''}
        </div>
      )}
    </>
  );
}
