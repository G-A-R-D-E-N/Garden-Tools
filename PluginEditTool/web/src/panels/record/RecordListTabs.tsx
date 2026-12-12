import type { ConflictFieldRow, Dependency, HistoryEntry, RefByEntry } from '../../core/backend';
import { groupUseInfo, refCount } from './useInfoGroups';

type Open = ((formKey: string, plugin: string) => void) | undefined;

export function ReferencesTab({ refBy, error, onOpenRecord }: { refBy: RefByEntry[] | null; error?: string; onOpenRecord: Open }) {
  const total = (refBy ?? []).reduce((sum, e) => sum + refCount(e), 0);
  return (
    <div className="rv-references-tab">
      {refBy === null ? (
        <div className="rv-tab-loading">Scanning load order for references…</div>
      ) : error ? (
        <div className="rv-tab-empty" style={{ color: '#f44747' }}>
          The reference scan failed, so this is NOT a list of nothing -- it is no answer at all.
          Do not treat this record as unreferenced. <br />{error}
        </div>
      ) : refBy.length === 0 ? (
        <div className="rv-tab-empty">Nothing in the load order references this record.</div>
      ) : (
        <>
          <div className="rv-ref-header">{total} reference{total !== 1 ? 's' : ''} in {refBy.length} record{refBy.length !== 1 ? 's' : ''}</div>
          <div className="rv-ref-list">
            {groupUseInfo(refBy).map(group => (
              <section key={group.kind} className="rv-ref-group" aria-label={group.label}>
                <div className="rv-ref-group-title">{group.label} ({group.total})</div>
                {group.entries.map((e, i) => (
                  <div
                    key={i}
                    className={`rv-ref-row ${onOpenRecord ? 'rv-ref-clickable' : ''}`}
                    onClick={() => onOpenRecord?.(e.FormKey, e.Plugin)}
                    title={onOpenRecord ? `Open ${e.EditorID || e.FormKey}` : undefined}
                  >
                    <span className="rv-ref-type">{e.Type}</span>
                    <span className="rv-ref-id">{e.EditorID || e.FormKey}</span>
                    {e.Refs !== undefined && <span className="rv-ref-plugin">{e.Refs} ref{e.Refs !== 1 ? 's' : ''}</span>}
                    <span className="rv-ref-plugin">{e.Plugin}</span>
                  </div>
                ))}
              </section>
            ))}
          </div>
        </>
      )}
    </div>
  );
}

export function FieldsTab({ rows, winnerIdx, label }: {
  rows: ConflictFieldRow[]; winnerIdx: number; label: (r: ConflictFieldRow) => string;
}) {
  return (
    <div className="rv-list-tab">
      <div className="rv-tab-note">
        Every field of the winning version as a flat list, without the tree. Useful for reading
        or copying a whole record at once; edit from Diff View.
      </div>
      <table className="rv-flat-table">
        <thead>
          <tr><th>Field</th><th>Value</th><th>Kind</th><th>Group</th></tr>
        </thead>
        <tbody>
          {rows.map(r => (
            <tr key={r.Field} className={r.Differs ? 'rv-row-diff' : ''}>
              <td className="rv-mono" title={r.Field}>{label(r)}</td>
              <td>{r.Values[winnerIdx] ?? <em>not set</em>}</td>
              <td className="rv-dim">{r.Kind ?? 'Value'}</td>
              <td className="rv-dim">{r.GroupLabel || '-'}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

export function HistoryTab({ history, error }: { history: HistoryEntry[] | null; error?: string }) {
  return (
    <div className="rv-list-tab">
      {history === null ? (
        <div className="rv-tab-loading">Reading the override chain…</div>
      ) : error ? (
        <div className="rv-tab-empty" role="alert">History scan failed: {error}</div>
      ) : history.length === 0 ? (
        <div className="rv-tab-empty">No plugin carries this record.</div>
      ) : (
        <>
          <div className="rv-tab-note">
            Override chain in load order. Plugin files carry no edit history, so this is who
            touched the record, not when it was changed.
          </div>
          <table className="rv-flat-table">
            <thead>
              <tr><th>#</th><th>Plugin</th><th>Action</th><th>Changed fields</th><th>File modified</th></tr>
            </thead>
            <tbody>
              {history.map(h => (
                <tr key={`${h.LoadOrder}:${h.Plugin}`}>
                  <td className="rv-num">{h.LoadOrder}</td>
                  <td>{h.Plugin}</td>
                  <td><span className={`rv-tag rv-tag-${h.Action.split(' ')[0]}`}>{h.Action}</span></td>
                  <td className="rv-num">{h.ChangedFields}</td>
                  <td className="rv-dim">{h.LastModified || '-'}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </>
      )}
    </div>
  );
}

export function DepsTab({ deps, error, onOpenRecord }: { deps: Dependency[] | null; error?: string; onOpenRecord: Open }) {
  return (
    <div className="rv-list-tab">
      {deps === null ? (
        <div className="rv-tab-loading">Resolving outgoing references…</div>
      ) : error ? (
        <div className="rv-tab-empty" style={{ color: '#f44747' }}>
          The dependency scan failed, so this is no answer rather than an empty one.<br />{error}
        </div>
      ) : deps.length === 0 ? (
        <div className="rv-tab-empty">This record does not reference anything.</div>
      ) : (
        <>
          <div className="rv-tab-note">
            What the winning version needs in order to load. A row marked missing is a dangling
            FormLink, which is a crash risk rather than a cosmetic problem.
          </div>
          <table className="rv-flat-table">
            <thead>
              <tr><th>FormID</th><th>Editor ID</th><th>Type</th><th>Provided by</th></tr>
            </thead>
            <tbody>
              {deps.map(d => (
                <tr
                  key={d.FormKey}
                  className={d.Kind === 'missing' ? 'rv-row-bad' : 'rv-row-link'}
                  onClick={() => d.Kind === 'link' && onOpenRecord?.(d.FormKey, d.Plugin)}
                >
                  <td className="rv-mono">{d.FormKey}</td>
                  <td>{d.EditorId || <em>unnamed</em>}</td>
                  <td>{d.Type || '-'}</td>
                  <td>
                    {d.Kind === 'missing'
                      ? <span className="rv-tag rv-tag-missing">unresolved</span>
                      : d.Plugin}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </>
      )}
    </div>
  );
}
