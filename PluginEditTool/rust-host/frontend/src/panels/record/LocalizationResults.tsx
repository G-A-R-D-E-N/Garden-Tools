import { AlertTriangle, ChevronLeft, ChevronRight } from 'lucide-react';
import type { SkippedStringArchive, StringLookupRow, StringRow, StringsPage } from '../../core/backend';
import type { StringActions } from './useStringActions';
import { PAGE_SIZE, type Editing } from './useStringRows';

interface BannerProps { skipped: SkippedStringArchive[]; warnings: string[]; notice: string; error: string }

export function LocalizationBanners({ skipped, warnings, notice, error }: BannerProps) {
  return (
    <>
      {skipped.length > 0 && (
        <div className="papyrus-banner warn">
          <AlertTriangle size={15} />
          <span className="papyrus-banner-text">
            {`Skipped unreadable archives: ${skipped.map(a => `${a.path} (${a.reason})`).join('; ')}`}
          </span>
        </div>
      )}
      {warnings.map(warning => (
        <div key={warning} className="papyrus-banner warn">
          <AlertTriangle size={15} />
          <span className="papyrus-banner-text">{warning}</span>
        </div>
      ))}
      {notice && (
        <div className="papyrus-banner info">
          <span className="papyrus-banner-text">{notice}</span>
        </div>
      )}
      {error && (
        <div className="papyrus-banner error">
          <AlertTriangle size={15} />
          <span className="papyrus-banner-text">{error}</span>
        </div>
      )}
    </>
  );
}

function LookupTable({ lookup, applied }: { lookup: StringLookupRow[]; applied: string }) {
  if (lookup.length === 0) return <div className="nif-view-empty">{`No string table has ID ${applied}.`}</div>;
  return (
    <table className="localization-table">
      <thead>
        <tr><th>Table</th><th>ID</th><th>Text</th></tr>
      </thead>
      <tbody>
        {lookup.map((row, i) => (
          <tr key={`${row.kind}:${row.id}:${i}`}>
            <td>{row.kind}{row.pending ? ' (unsaved)' : ''}</td>
            <td>{row.id}</td>
            <td className="localization-text">{row.text}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

interface PageProps {
  page: StringsPage;
  edit: { editing: Editing | null; setEditing: (editing: Editing | null) => void; startEdit: (index: number, row: StringRow) => void };
  actions: StringActions;
  status: { unavailable: boolean; locked: boolean; busy: boolean };
  goTo: (start: number) => void;
}

function PageTable({ page, edit, actions, status, goTo }: PageProps) {
  const { editing, setEditing, startEdit } = edit;
  const { draft, setDraft, saveEdit, removeRow } = actions;
  const { unavailable, locked, busy } = status;
  const rangeText = page.total > 0
    ? `${page.offset + 1}-${page.offset + page.rows.length} of ${page.total.toLocaleString()}`
    : '0 of 0';
  return (
    <>
      <div className="localization-pager">
        <button onClick={() => goTo(Math.max(0, page.offset - PAGE_SIZE))} disabled={busy || locked || page.offset === 0}>
          <ChevronLeft size={13} /> Prev
        </button>
        <span>{rangeText}</span>
        <button onClick={() => goTo(page.offset + PAGE_SIZE)} disabled={busy || locked || page.offset + PAGE_SIZE >= page.total}>
          Next <ChevronRight size={13} />
        </button>
      </div>
      <table className="localization-table">
        <thead>
          <tr><th>ID</th><th>Text</th><th></th></tr>
        </thead>
        <tbody>
          {page.rows.map((row, i) => editing && editing.index === i ? (
            <tr key={`${row.id}:${i}`}>
              <td>{row.id}</td>
              <td>
                <textarea aria-label={`Text for string ${row.id}`} value={draft} rows={3}
                          onChange={e => setDraft(e.target.value)} />
              </td>
              <td className="localization-actions-cell">
                <button onClick={saveEdit} disabled={busy}>Save edit</button>
                <button onClick={() => setEditing(null)} disabled={busy}>Cancel</button>
              </td>
            </tr>
          ) : (
            <tr key={`${row.id}:${i}`}>
              <td>{row.id}</td>
              <td className="localization-text">{row.text}</td>
              <td className="localization-actions-cell">
                <button aria-label={`Edit string ${row.id}`} onClick={() => startEdit(i, row)} disabled={busy || unavailable}>Edit</button>
                <button aria-label={`Remove string ${row.id}`} onClick={() => removeRow(row.id)} disabled={busy || unavailable || locked}>Remove</button>
              </td>
            </tr>
          ))}
        </tbody>
      </table>
    </>
  );
}

function emptyText(unavailable: boolean, plugin: string, busy: boolean, tableCount: number) {
  if (unavailable) return 'Strings bridge unavailable.';
  if (!plugin) return 'Pick a plugin to browse its string tables.';
  if (busy) return 'Loading…';
  return tableCount === 0 ? 'No string tables for this plugin and language.' : '';
}

interface ResultsProps extends Omit<PageProps, 'page'> {
  page: StringsPage | null;
  lookup: StringLookupRow[] | null;
  applied: string;
  source: { plugin: string; tableCount: number };
}

export function LocalizationResults({ page, lookup, applied, source, ...rest }: ResultsProps) {
  if (lookup) return <LookupTable lookup={lookup} applied={applied} />;
  if (!page) {
    const { unavailable, busy } = rest.status;
    return <div className="nif-view-empty">{emptyText(unavailable, source.plugin, busy, source.tableCount)}</div>;
  }
  return <PageTable page={page} {...rest} />;
}
