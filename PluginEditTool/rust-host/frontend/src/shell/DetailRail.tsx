import { useEffect, useMemo, useState } from 'react';
import { AlertTriangle, Copy, CornerUpRight, Crosshair, Eye, EyeOff, Filter, Info, Layers, ListTree, Star } from 'lucide-react';
import type { BreadcrumbNode, ConflictMatrix, PluginMatrixRow, RecordDetails } from '../core/backend';
import { pluginColorVar } from '../util/pluginColor';
import { errorText } from '../core/errors';
import { blankOverride, buildSections, isGenuineConflict, prettyLabel, winnerIndex } from '../panels/record/recordFieldGroups';
import { jumpToRecordTarget, toggleHiddenPlugin, useHiddenPlugins } from '../panels/record/inspectorBus';
import './DetailRail.css';

interface DetailRailProps {
  matrix: ConflictMatrix | null;
  onOpenConflictsTab?: () => void;
  onOpenRecord?: (formKey: string, plugin: string) => void;
  onJump?: (target: string) => void;

  onAddToFilter?: (needle: string) => void;
}

import { readFavourites, toggleFavourite as toggleFav, FAVOURITES_CHANGED } from './favourites';

const plural = (n: number, word: string) => `${n} ${word}${n === 1 ? '' : 's'}`;

function useRailData(formKey: string) {
  const [details, setDetails] = useState<RecordDetails | null>(null);
  const [pluginRows, setPluginRows] = useState<PluginMatrixRow[]>([]);
  const [path, setPath] = useState<BreadcrumbNode[]>([]);
  const [toast, setToast] = useState('');

  useEffect(() => {
    let cancelled = false;
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!formKey || !b) return;
    const read = async (call: () => Promise<string>) => JSON.parse(await call());
    (async () => {
      const [d, m, p] = await Promise.allSettled([
        read(() => b.GetRecordDetails(formKey)),
        read(() => b.GetRecordPluginMatrix(formKey)),
        read(() => b.GetContainmentPath(formKey)),
      ]);
      if (cancelled) return;
      const failed = [d, m, p].find((r): r is PromiseRejectedResult => r.status === 'rejected');
      setToast(failed ? 'Could not load record details: ' + errorText(failed.reason) : '');
      setDetails(d.status === 'fulfilled' ? d.value : null);
      setPluginRows(m.status === 'fulfilled' ? m.value : []);
      setPath(p.status === 'fulfilled' ? p.value : []);
    })();
    return () => { cancelled = true; };
  }, [formKey]);

  const flash = (msg: string) => { setToast(msg); setTimeout(() => setToast(''), 1600); };
  return { details, pluginRows, path, toast, flash };
}

function useFavourite(matrix: ConflictMatrix | null, details: RecordDetails | null, flash: (msg: string) => void) {
  const [favourites, setFavourites] = useState(readFavourites);
  const formKey = matrix?.FormKey ?? '';
  const isFavourite = favourites.some(f => f.formKey === formKey);

  useEffect(() => {
    const sync = () => setFavourites(readFavourites());
    window.addEventListener(FAVOURITES_CHANGED, sync);
    return () => window.removeEventListener(FAVOURITES_CHANGED, sync);
  }, []);

  const toggleFavourite = () => {
    if (!formKey) return;

    const nowFavourite = toggleFav({
      formKey,
      label: matrix?.EditorID || details?.EditorId || formKey,
      plugin: matrix?.Winner || '',
    });
    setFavourites(readFavourites());
    flash(nowFavourite ? 'Added to favourites' : 'Removed from favourites');
  };

  return { isFavourite, toggleFavourite };
}

function summarize(matrix: ConflictMatrix | null) {
  const rows = (matrix?.Rows ?? []).filter(r => r.Group !== 'Raw');
  const counts = { Value: 0, Flag: 0, FormID: 0 };
  for (const r of rows) if (isGenuineConflict(r)) counts[(r.Kind ?? 'Value') as keyof typeof counts]++;
  const winner = matrix ? winnerIndex(matrix.Plugins, matrix.Winner) : 0;
  const blanks = rows.filter(r => blankOverride(r, winner));
  return { counts, total: counts.Value + counts.Flag + counts.FormID, blanks, sections: buildSections(rows), winner };
}

export default function DetailRail({
  matrix, onOpenConflictsTab, onOpenRecord, onAddToFilter, onJump = jumpToRecordTarget,
}: DetailRailProps) {
  const formKey = matrix?.FormKey ?? '';
  const hidden = useHiddenPlugins(formKey);
  const { details, pluginRows, path, toast, flash } = useRailData(formKey);
  const summary = useMemo(() => summarize(matrix), [matrix]);
  const favourite = useFavourite(matrix, details, flash);

  if (!matrix) {
    return (
      <aside className="detail-rail">
        <section className="rail-section">
          <div className="rail-head">RECORD INSPECTOR</div>
          <div className="rail-empty">
            <Info size={20} />
            <span>Open a record to see its details.</span>
          </div>
        </section>
      </aside>
    );
  }

  return (
    <aside className="detail-rail">
      <InspectorSection matrix={matrix} details={details} onOpenRecord={onOpenRecord} />
      <ConflictSection summary={summary} onOpenConflictsTab={onOpenConflictsTab} onJump={onJump} />
      <QuickActions matrix={matrix} details={details} toast={toast} flash={flash} favourite={favourite}
        onOpenRecord={onOpenRecord} onAddToFilter={onAddToFilter} />
      <LoadOrderStack matrix={matrix} hidden={hidden} pluginRows={pluginRows} winner={summary.winner} />
      {summary.sections.length > 0 && <SectionOutline sections={summary.sections} onJump={onJump} />}
      {path.length > 1 && <ContainedIn path={path} winner={matrix.Winner} onOpenRecord={onOpenRecord} />}
    </aside>
  );
}

interface RecordProps {
  matrix: ConflictMatrix;
  details: RecordDetails | null;
  onOpenRecord: DetailRailProps['onOpenRecord'];
}

function InspectorSection({ matrix, details, onOpenRecord }: RecordProps) {
  return (
    <section className="rail-section">
      <div className="rail-head">RECORD INSPECTOR</div>
      <div className="rail-badges">
        <span className="rail-sig">{details?.Signature || matrix.Type}</span>
        <span className="rail-class">{details?.ClassName || matrix.Type}</span>
      </div>
      <div className="rail-fields">
        <Field label="FormID" value={details?.FormId || matrix.FormKey} mono />
        <Field label="Editor ID" value={details?.EditorId || matrix.EditorID || '-'} />
        <Field label="Form Key" value={matrix.FormKey} mono />
        <Field label="File" value={details?.File || matrix.Winner || '-'} />
        {details?.BaseForm && (
          <div className="rail-field">
            <span className="rf-label">Base Form</span>
            <button
              className="rf-value rf-link mono"
              title={details.BaseFormKey}
              onClick={() => onOpenRecord?.(details.BaseFormKey, details.File)}
            >
              {details.BaseForm}
            </button>
          </div>
        )}
      </div>
    </section>
  );
}

function ConflictSection({ summary, onOpenConflictsTab, onJump }: {
  summary: ReturnType<typeof summarize>;
  onOpenConflictsTab: DetailRailProps['onOpenConflictsTab'];
  onJump: (target: string) => void;
}) {
  const { counts, total, blanks } = summary;
  const segments = [
    { key: 'values', label: 'Values', n: counts.Value },
    { key: 'flags', label: 'Flags', n: counts.Flag },
    { key: 'formids', label: 'FormIDs', n: counts.FormID },
  ];
  return (
    <section className="rail-section">
      <button className="rail-cbar-head" onClick={onOpenConflictsTab} title="Open the Conflicts tab">
        <strong>{plural(total, 'Conflict')}</strong>
        {total > 0 && <span>: {segments.filter(s => s.n > 0 || s.key !== 'flags').map(s => `${s.n} ${s.label}`).join(' · ')}</span>}
      </button>
      <div className="rail-cbar" aria-hidden>
        {segments.map(s => s.n > 0 && <span key={s.key} className={`rail-cbar-${s.key}`} style={{ flexGrow: s.n }} />)}
      </div>
      {blanks.length > 0 && (
        <div className="rail-blank" role="alert">
          <AlertTriangle size={12} />
          <span>{plural(blanks.length, 'Blank Override')}:</span>
          {blanks.map((r, i) => (
            <button key={r.Field} className="rail-blank-link" onClick={() => onJump(`field:${r.Field}`)}
              title={`Jump to ${r.Field}`}>
              {prettyLabel(r.DisplayLabel || r.Field)}{i < blanks.length - 1 ? ',' : ''}
            </button>
          ))}
        </div>
      )}
    </section>
  );
}

function QuickActions({ matrix, details, toast, flash, favourite, onOpenRecord, onAddToFilter }: RecordProps & {
  toast: string;
  flash: (msg: string) => void;
  favourite: ReturnType<typeof useFavourite>;
  onAddToFilter: DetailRailProps['onAddToFilter'];
}) {
  const { isFavourite, toggleFavourite } = favourite;
  return (
    <section className="rail-section">
      <div className="rail-head">QUICK ACTIONS</div>
      <div className="rail-actions">
        <RailAction
          icon={<Copy size={13} />} label="Copy FormID"
          onClick={() => {
            void navigator.clipboard.writeText(details?.FormId || matrix.FormKey);
            flash('FormID copied');
          }}
        />
        <RailAction
          icon={<CornerUpRight size={13} />} label="Jump to Base Form"
          disabled={!details?.BaseFormKey}
          onClick={() => details && onOpenRecord?.(details.BaseFormKey, details.File)}
        />
        <RailAction
          icon={<Filter size={13} />} label="Add to Filter"
          onClick={() => {
            onAddToFilter?.(details?.EditorId || details?.FormId || matrix.FormKey);
            flash('Added to the navigator filter');
          }}
        />
        <RailAction
          icon={<Star size={13} className={isFavourite ? 'rail-star-on' : ''} />}
          label={isFavourite ? 'Remove Favourite' : 'Add to Favourites'}
          onClick={toggleFavourite}
        />
      </div>
      {toast && <div className="rail-toast">{toast}</div>}
    </section>
  );
}

function LoadOrderStack({ matrix, hidden, pluginRows, winner }: {
  matrix: ConflictMatrix;
  hidden: string[];
  pluginRows: PluginMatrixRow[];
  winner: number;
}) {
  const formKey = matrix.FormKey;
  const visibleCount = matrix.Plugins.filter(p => !hidden.includes(p)).length;
  return (
    <section className="rail-section">
      <div className="rail-head"><Layers size={12} /> LOAD ORDER STACK</div>
      <ol className="rail-stack">
        {matrix.Plugins.map((p, i) => {
          const shown = !hidden.includes(p);
          const stats = pluginRows.find(r => r.Plugin === p);
          return (
            <li key={p + i} className={`${i === winner ? 'winner' : ''} ${shown ? '' : 'hidden'}`}>
              <span className="rail-stack-idx">{String(i + 1).padStart(2, '0')}</span>
              <span className="rail-dot" style={{ background: pluginColorVar(p) }} />
              <span className="rail-stack-name" title={p}>{p}</span>
              {i === winner && matrix.Plugins.length > 1 && <span className="rail-winner">WINNER</span>}
              {stats?.Changes !== undefined && <span className={`rail-num ${(stats.Conflicts ?? 0) > 0 ? 'rail-num-bad' : ''}`}
                title={`Sets ${stats.Changes} fields, loses ${stats.Conflicts}`}>{stats.Changes}/{stats.Conflicts}</span>}
              <button
                className="rail-eye"
                aria-label={`${shown ? 'Hide' : 'Show'} ${p} column`}
                title={`${shown ? 'Hide' : 'Show'} this plugin's column in the grid`}
                disabled={shown && visibleCount <= 1}
                onClick={() => toggleHiddenPlugin(formKey, p)}
              >
                {shown ? <Eye size={12} /> : <EyeOff size={12} />}
              </button>
            </li>
          );
        })}
      </ol>
    </section>
  );
}

function SectionOutline({ sections, onJump }: {
  sections: ReturnType<typeof summarize>['sections'];
  onJump: (target: string) => void;
}) {
  return (
    <section className="rail-section">
      <div className="rail-head"><ListTree size={12} /> SECTIONS</div>
      <ul className="rail-outline">
        {sections.map(s => (
          <li key={s.id}>
            <button className="rail-outline-btn" onClick={() => onJump(`section:${s.id}`)}>
              <span className="rail-outline-name">{s.label}</span>
              <span className="rail-outline-hint">
                {s.allEmpty ? `${s.rows.length} · all 0` : s.conflicts > 0 ? plural(s.conflicts, 'conflict') : s.rows.length}
              </span>
            </button>
          </li>
        ))}
      </ul>
    </section>
  );
}

function ContainedIn({ path, winner, onOpenRecord }: {
  path: BreadcrumbNode[];
  winner: string;
  onOpenRecord: DetailRailProps['onOpenRecord'];
}) {
  return (
    <section className="rail-section">
      <div className="rail-head">CONTAINED IN</div>
      <ol className="rail-contained">
        {path.slice(0, -1).map((n, i) => (
          <li key={`${n.FormKey}:${i}`}>
            <Crosshair size={11} />
            <button
              className="rail-contained-btn"
              title={`${n.Kind} ${n.FormKey}`}
              disabled={!n.FormKey}
              onClick={() => onOpenRecord?.(n.FormKey, winner)}
            >
              {n.Label}
            </button>
          </li>
        ))}
      </ol>
    </section>
  );
}

function Field({ label, value, mono }: { label: string; value: string; mono?: boolean }) {
  return (
    <div className="rail-field">
      <span className="rf-label">{label}</span>
      <span className={`rf-value ${mono ? 'mono' : ''}`} title={value}>{value}</span>
    </div>
  );
}

function RailAction({ icon, label, onClick, disabled }: {
  icon: React.ReactNode; label: string; onClick: () => void; disabled?: boolean;
}) {
  return (
    <button className="rail-action" onClick={onClick} disabled={disabled}>
      {icon}<span>{label}</span>
    </button>
  );
}
