import { ArrowUp, ArrowDown, Save, CheckCircle2, AlertTriangle, XCircle } from 'lucide-react';
import type { MasterRow } from '../../core/backend';
import type { useMasterFlags } from './useMasterFlags';
import type { useCleanMasters, useMasterOrder, useMasterSave } from './useMasterActions';
import type { MasterHeader } from './useMasterHeader';

const OK_RESULT = /^(Wrote|Reordered|Saved|Removed|No unused|Set Visible|\d+ reference)/;

export interface MasterActions {
  order: ReturnType<typeof useMasterOrder>;
  flags: ReturnType<typeof useMasterFlags>;
  writes: { cleanMasters: ReturnType<typeof useCleanMasters> } & ReturnType<typeof useMasterSave>;
}

interface Props {
  header: MasterHeader;
  actions: MasterActions;
  busy: boolean;
  unavailable: boolean;
}

function MasterTable({ rows, order, move }: { rows: MasterRow[]; order: string[]; move: (i: number, dir: -1 | 1) => void }) {
  return (
    <table className="masters-table">
      <thead>
        <tr><th></th><th>#</th><th>Master</th><th>Size</th><th>Used</th></tr>
      </thead>
      <tbody>
        {order.map((name, i) => {
          const row = rows.find(r => r.name === name);
          return (
            <tr key={name} className={row && !row.used ? 'unused' : ''}>
              <td className="masters-reorder-cell">
                <button className="masters-mini-btn" disabled={i === 0} onClick={() => move(i, -1)} title="Move up"><ArrowUp size={12} /></button>
                <button className="masters-mini-btn" disabled={i === order.length - 1} onClick={() => move(i, 1)} title="Move down"><ArrowDown size={12} /></button>
              </td>
              <td>{i}</td>
              <td className="masters-name">{name}</td>
              <td>{row?.size != null ? `${row.size.toLocaleString()} B` : '--'}</td>
              <td>{row?.used ? 'used' : <span className="masters-unused-flag">UNUSED</span>}</td>
            </tr>
          );
        })}
      </tbody>
    </table>
  );
}

function FlagRows({ header, actions, busy, unavailable }: Props) {
  const { light, esm, localized, headerDirty, staged, vwdPreview } = header;
  const { toggleLight, toggleEsm, toggleLocalized } = actions.flags;
  const { runVwd } = actions.writes;
  return (
    <>
      <div className="masters-flag-row">
        <label className="masters-flag-label">
          <input type="checkbox" checked={light} disabled={busy || unavailable}
                 onChange={e => toggleLight(e.target.checked)} />
          Light plugin (ESL)
        </label>
        <label className="masters-flag-label">
          <input type="checkbox" checked={esm} disabled={busy || unavailable}
                 onChange={e => toggleEsm(e.target.checked)} />
          Master (ESM)
        </label>
        <label className="masters-flag-label">
          <input type="checkbox" checked={localized} disabled={busy || unavailable}
                 onChange={e => toggleLocalized(e.target.checked)} />
          Localized
        </label>
        {(headerDirty || staged) && <span className="masters-dirty-badge">unsaved -- click Save Plugin</span>}
      </div>

      <div className="masters-flag-row">
        <button className="sidebar-action-btn" disabled={busy || unavailable} onClick={() => runVwd(false)}
                title="Find exterior references whose base object has a distant LOD mesh and is not yet Visible when distant">
          Find VWD references
        </button>
        {vwdPreview && vwdPreview.candidates > 0 && (
          <button className="sidebar-action-btn" disabled={busy || unavailable} onClick={() => runVwd(true)}>
            Set VWD on {vwdPreview.candidates}
          </button>
        )}
      </div>
    </>
  );
}

function ActionRow({ header, actions, busy }: Omit<Props, 'unavailable'>) {
  const { order, orderDirty, cleanPreview, headerDirty, staged } = header;
  const { sortByLoadOrder, applyOrder } = actions.order;
  const { cleanMasters, savePlugin } = actions.writes;
  return (
    <div className="masters-actions">
      <button className="sidebar-action-btn" disabled={busy || order.length < 2} onClick={sortByLoadOrder}
              title="Order the masters by the current load order, then Apply New Order">
        Sort masters
      </button>
      <button className="sidebar-action-btn" disabled={!orderDirty || busy} onClick={applyOrder}>
        Apply New Order
      </button>
      <button className="sidebar-action-btn" disabled={busy || orderDirty} onClick={() => cleanMasters(false)}
              title="Preview which unreferenced masters would be removed">
        Clean Masters
      </button>
      {cleanPreview && (
        <button className="sidebar-action-btn" disabled={busy} onClick={() => cleanMasters(true)}>
          Remove them
        </button>
      )}
      <button className="papyrus-run" disabled={!(headerDirty || staged) || busy} onClick={savePlugin}>
        <Save size={14} /> Save Plugin
      </button>
    </div>
  );
}

export function MasterSections({ rows, ...props }: Props & { rows: MasterRow[] }) {
  return (
    <>
      <MasterTable rows={rows} order={props.header.order} move={props.actions.order.move} />

      <FlagRows {...props} />

      <ActionRow header={props.header} actions={props.actions} busy={props.busy} />
    </>
  );
}

export function ResultBanner({ result }: { result: string }) {
  if (!result) return null;
  return (
    <div className={`papyrus-banner ${OK_RESULT.test(result) ? 'ok' : /WARNING|DRY RUN/.test(result) ? 'warn' : 'error'}`}>
      {OK_RESULT.test(result) ? <CheckCircle2 size={15} /> : /WARNING|DRY RUN/.test(result) ? <AlertTriangle size={15} /> : <XCircle size={15} />}
      <span className="papyrus-banner-text">{result}</span>
    </div>
  );
}

export function MasterLog({ log, onClear }: { log: string[]; onClear: () => void }) {
  return (
    <>
      <div className="papyrus-log-head">
        <span>LOG ({log.length})</span>
        {log.length > 0 && <button className="papyrus-copy" onClick={onClear}>Clear</button>}
      </div>
      <div className="papyrus-log-body">
        {log.length === 0 ? <div className="papyrus-log-empty">No actions yet.</div>
          : log.map((l, i) => <div key={i} className={`papyrus-log-row ${l.includes('✗') ? 'err' : 'ok'}`}>{l}</div>)}
      </div>
    </>
  );
}
