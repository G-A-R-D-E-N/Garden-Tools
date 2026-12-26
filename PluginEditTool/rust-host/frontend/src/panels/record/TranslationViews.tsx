import type { RefObject } from 'react';
import { AlertTriangle, ChevronLeft, ChevronRight } from 'lucide-react';
import type { TranslationPage } from '../../core/backend';
import { effectiveTarget, filterRows, rowStatus, setEdit, type TranslationFilter } from './translationModel';
import type { Translation } from './useTranslation';

const PAGE_SIZE = 500;

const stateText = (status: string) => status === 'changed' ? 'Changed' : status === 'translated' ? 'Translated' : 'Untranslated';

export function TranslationActions({ t, plugin, importRef }: { t: Translation; plugin: string; importRef: RefObject<HTMLInputElement | null> }) {
  const { page, busy, needsSave, editCount, message, suggest, exportAs, importChosen, submit, save } = t;
  const locked = editCount > 0;
  const localized = page?.localized ?? false;
  return (
    <div className="localization-actions">
      <button onClick={suggest} disabled={busy || !page || (!localized && !page.hasDictionary)}
        title={localized ? undefined : 'A plain plugin needs a dictionary built from a localized plugin first'}>Suggest from dictionary</button>
      <button onClick={() => exportAs('csv')} disabled={busy || !plugin}>Export CSV</button>
      <button onClick={() => exportAs('json')} disabled={busy || !plugin}>Export JSON</button>
      <button onClick={() => importRef.current?.click()} disabled={busy || !plugin}>Import</button>
      <input ref={importRef} type="file" accept=".json,.csv,application/json,text/csv" aria-label="Import translations" hidden onChange={importChosen} />
      <button onClick={() => submit(true)} disabled={busy || !locked}>Preview</button>
      <button onClick={() => submit(false)} disabled={busy || !locked}>Apply</button>
      <button onClick={save} disabled={busy || !needsSave}>Save</button>
      {locked && <span className="localization-pending">{`${editCount} unapplied edits`}</span>}
      {!locked && needsSave && <span className="localization-pending">{localized ? 'Unsaved string tables' : 'Unsaved plugin'}</span>}
      {message && <span>{message}</span>}
    </div>
  );
}

function TranslationRows({ t, page, view }: { t: Translation; page: TranslationPage; view: { filter: TranslationFilter; search: string } }) {
  const { source, target, edits, setEdits } = t;
  const rows = filterRows(page.rows, edits, view.filter, view.search);
  return (
    <table className="localization-table localization-grid">
      <thead>
        <tr><th>Record</th><th>Source ({source})</th><th>Target ({target})</th><th>Status</th></tr>
      </thead>
      <tbody>
        {rows.map(row => (
          <tr key={row.key}>
            <td>{`${row.editorId || row.formKey} ${row.record}:${row.subrecord}`}</td>
            <td className="localization-text">{row.source}</td>
            <td>
              <textarea aria-label={`Target for ${row.key}`} rows={2} value={effectiveTarget(row, edits)}
                        onChange={e => setEdits(current => setEdit(current, row, e.target.value))} />
            </td>
            <td className="localization-status">{stateText(rowStatus(row, edits))}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

export function TranslationBody({ t, plugin, view }: { t: Translation; plugin: string; view: { filter: TranslationFilter; search: string } }) {
  const { page, busy, error, load } = t;
  return (
    <div className="localization-body">
      {error && (
        <div className="papyrus-banner error">
          <AlertTriangle size={15} />
          <span className="papyrus-banner-text">{error}</span>
        </div>
      )}
      {!page ? (
        <div className="nif-view-empty">{!plugin ? 'Pick a plugin to translate.' : busy ? 'Loading…' : ''}</div>
      ) : (
        <>
          <div className="localization-pager">
            <button onClick={() => load(Math.max(0, page.offset - PAGE_SIZE))} disabled={busy || page.offset === 0}>
              <ChevronLeft size={13} /> Prev
            </button>
            <span>
              {`${page.total === 0 ? 0 : page.offset + 1}-${page.offset + page.rows.length} of ${page.total.toLocaleString()}`}
              {` (${page.counts.translated} translated, ${page.counts.untranslated} untranslated)`}
            </span>
            <button onClick={() => load(page.offset + PAGE_SIZE)} disabled={busy || page.offset + PAGE_SIZE >= page.total}>
              Next <ChevronRight size={13} />
            </button>
          </div>
          {page.total === 0 ? (
            <div className="nif-view-empty">This plugin has no translatable text.</div>
          ) : (
            <TranslationRows t={t} page={page} view={view} />
          )}
        </>
      )}
    </div>
  );
}
