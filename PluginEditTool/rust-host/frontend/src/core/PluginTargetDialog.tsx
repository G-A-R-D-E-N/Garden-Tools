









import { useEffect, useMemo, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import { X, Check } from 'lucide-react';
import type { ActivePlugin } from './backend';
import { pluginNameOf } from './pluginNames';
import { getActiveFile, isNewPlugin, useActiveFile } from './activeFile';
import type { TargetRequest, TargetResult } from './targetRequest';
import './PluginTargetDialog.css';

export type { TargetRequest, TargetResult } from './targetRequest';


type NewKind = 'esp' | 'esl';
const NEW_ROWS: { kind: NewKind; label: string; hint: string }[] = [
  { kind: 'esp', label: '<new file.esp>', hint: 'a full plugin' },
  { kind: 'esl', label: '<new file.esl>', hint: 'light: FormIDs limited to 0x800-0xFFF' },
];

const HOST_LIST_TIMEOUT_MS = 1500;
const DEFAULT_NEW_NAME = 'NewPlugin';

const withinTimeout = async <T,>(work: Promise<T>, fallback: T): Promise<T> => {
  let timer: ReturnType<typeof setTimeout> | undefined;
  try {
    return await Promise.race([work, new Promise<T>(resolve => { timer = setTimeout(() => resolve(fallback), HOST_LIST_TIMEOUT_MS); })]);
  } finally {
    clearTimeout(timer);
  }
};

const parsePlugins = (raw: string | undefined): unknown[] => {
  try {
    const parsed = JSON.parse(raw ?? '[]') as unknown;
    return Array.isArray(parsed) ? parsed : [];
  } catch {
    return [];
  }
};

const readActivePlugins = async (): Promise<ActivePlugin[]> => {
  const hosts = window.chrome?.webview?.hostObjects;
  const listed = await withinTimeout(
    Promise.resolve(hosts?.backend?.GetActivePlugins() ?? '[]'), '[]');
  const direct = parsePlugins(listed) as ActivePlugin[];
  if (direct.length > 0) return direct;
  const nodes = await withinTimeout(
    Promise.resolve(hosts?.cell?.GetPlugins() ?? '[]'), '[]');
  return parsePlugins(nodes)
    .map((n, i) => ({
      ...(typeof n === 'object' && n !== null ? n : {}),
      Name: pluginNameOf(n), Kind: 'plugin', LoadOrder: i,
    }) as ActivePlugin)
    .filter(p => p.Name.length > 0);
};

function tagFor(p: ActivePlugin): string {
  if (p.Kind === 'light') return 'ESL';
  if (p.Kind === 'master') return 'ESM';
  return 'ESP';
}

function useLoadOrder(setSelected: Dispatch<SetStateAction<string>>) {
  const [plugins, setPlugins] = useState<ActivePlugin[]>([]);
  const [loading, setLoading] = useState(true);
  const [note, setNote] = useState('');

  useEffect(() => {
    let cancelled = false;
    void (async () => {
      try {
        const list = await readActivePlugins();
        if (cancelled) return;

        setPlugins([...list].sort((a, b2) => a.LoadOrder - b2.LoadOrder));
        const active = list.find(p => p.Editable && p.Name.toLowerCase() === (getActiveFile() ?? '').toLowerCase());
        if (active) setSelected(current => (current.trim() === '' || !isNewPlugin(list, current) ? active.Name : current));
        if (list.length === 0) setNote('No plugins are loaded. Click Load Game / Mods, or create a new file below.');
      } catch (e) {
        if (!cancelled) setNote('Could not read the load order: ' + (e instanceof Error ? e.message : String(e)));
      } finally {
        if (!cancelled) setLoading(false);
      }
    })();
    return () => { cancelled = true; };
  }, [setSelected]);

  return { plugins, loading, note };
}

function targetState(
  newKind: NewKind | null, newName: string, selected: string, needsExtra: boolean, extra: string,
) {
  const chosen = newKind ? `${newName.trim()}.${newKind}` : selected.trim();
  const nameValid = /^[^\\/:*?"<>|]+\.(esp|esm|esl)$/i.test(chosen);
  const extraOk = !needsExtra || extra.trim().length > 0;
  return { chosen, nameValid, extraOk, canConfirm: chosen.length > 0 && nameValid && extraOk };
}

// Constraint: every write target picked here passes this before the caller gets it.
function mayWriteInto(plugins: ActivePlugin[], name: string, isNewFile: boolean): boolean {
  const row = plugins.find(p => p.Name.toLowerCase() === name.toLowerCase());
  // A light-flagged master reports Kind 'light', so the header's own flag is checked too.
  const master = row?.Master === true || row?.Kind === 'master' || (/\.(esm|esl)$/i.test(name) && (row !== undefined || !isNewFile));
  return !master || window.confirm(`${name} is a master plugin that other plugins may depend on. Write into it anyway?`);
}

export default function PluginTargetDialog(
  { request, onResolve }: { request: TargetRequest; onResolve: (r: TargetResult | null) => void }
) {
  const fallbackName = request.defaultNewName ?? DEFAULT_NEW_NAME;
  const [filter, setFilter] = useState('');
  const [selected, setSelected] = useState<string>(request.defaultTarget ?? '');
  const [newKind, setNewKind] = useState<NewKind | null>(null);
  const [newName, setNewName] = useState(fallbackName);
  const [extra, setExtra] = useState(request.extraField?.defaultValue ?? '');
  const activeFile = useActiveFile();
  const filterRef = useRef<HTMLInputElement>(null);
  const newRef = useRef<HTMLInputElement>(null);

  useEffect(() => { filterRef.current?.focus(); }, []);
  useEffect(() => { if (newKind) newRef.current?.focus(); }, [newKind]);

  const { plugins, loading, note } = useLoadOrder(setSelected);

  const shown = useMemo(() => {
    const q = filter.trim().toLowerCase();
    return q ? plugins.filter(p => p.Name.toLowerCase().includes(q)) : plugins;
  }, [plugins, filter]);

  const { chosen, nameValid, extraOk, canConfirm } =
    targetState(newKind, newName, selected, Boolean(request.extraField), extra);

  const submit = (target: string) => {
    if (mayWriteInto(plugins, target, newKind !== null)) onResolve({ target, extra: extra.trim() });
  };
  // An existing plugin's flags are unknown until the load order is read.
  const ready = canConfirm && (newKind !== null || !loading);
  const confirm = () => { if (ready) submit(chosen); };
  const pickExisting = (name: string) => { setNewKind(null); setSelected(name); };

  return (
    <div className="ptd-overlay" onClick={() => onResolve(null)}>
      <div
        className="ptd-modal glass-panel" role="dialog" aria-modal="true" aria-label={request.title}
        onClick={e => e.stopPropagation()}
        onKeyDown={e => {
          if (e.key === 'Escape') { e.stopPropagation(); onResolve(null); }
          if (e.key === 'Enter' && canConfirm) { e.preventDefault(); confirm(); }
        }}
      >
        <div className="ptd-header">
          <span className="ptd-title">{request.title}</span>
          <button className="ptd-close" onClick={() => onResolve(null)} title="Cancel (Esc)"><X size={15} /></button>
        </div>

        {request.description && <div className="ptd-desc">{request.description}</div>}

        <input
          ref={filterRef}
          className="ptd-filter"
          value={filter}
          onChange={e => setFilter(e.target.value)}
          placeholder="Filter the load order…"
        />

        <div className="ptd-list">
          <NewFileRows newKind={newKind} onPick={kind => { setNewKind(kind); setSelected(''); }} />
          <PluginRows
            shown={shown}
            emptyText={filter.trim() ? `No plugin matches "${filter}".` : note}
            loading={loading}
            selected={newKind ? null : selected}
            activeFile={activeFile}
            onPick={pickExisting}
            onChoose={name => {
              pickExisting(name);
              if (extraOk) submit(name);
            }}
          />
        </div>

        {newKind && (
          <label className="ptd-extra">
            <span>New plugin name</span>
            <div className="ptd-new-row">
              <input
                ref={newRef}
                value={newName}
                onChange={e => setNewName(e.target.value)}
                placeholder={fallbackName}
              />
              <span className="ptd-ext">.{newKind}</span>
            </div>
          </label>
        )}

        {request.extraField && (
          <label className="ptd-extra">
            <span>{request.extraField.label}</span>
            <input value={extra} onChange={e => setExtra(e.target.value)} placeholder={request.extraField.placeholder} />
          </label>
        )}

        <TargetWarnings
          chosen={chosen}
          nameValid={nameValid}
          collides={newKind !== null && plugins.some(p => p.Name.toLowerCase() === chosen.toLowerCase())}
          createsNew={nameValid && !loading && isNewPlugin(plugins, chosen)}
          activeFile={activeFile}
        />

        <div className="ptd-actions">
          <span className="ptd-keys">Enter to confirm, Esc to cancel</span>
          <button className="ptd-btn" onClick={() => onResolve(null)}>Cancel</button>
          <button className="ptd-btn ptd-btn-primary" onClick={confirm} disabled={!ready}>
            {request.confirmLabel ?? 'OK'}
          </button>
        </div>
      </div>
    </div>
  );
}

function NewFileRows({ newKind, onPick }: { newKind: NewKind | null; onPick: (kind: NewKind) => void }) {
  return (
    <>
      {NEW_ROWS.map(r => (
        <button
          key={r.kind}
          className={`ptd-row ptd-row-new ${newKind === r.kind ? 'selected' : ''}`}
          onClick={() => onPick(r.kind)}
        >
          <span className="ptd-idx">--</span>
          <span className="ptd-row-name">{r.label}</span>
          <span className="ptd-hint">{r.hint}</span>
          {newKind === r.kind && <Check size={13} className="ptd-row-check" />}
        </button>
      ))}
    </>
  );
}

function PluginRows({ shown, emptyText, loading, selected, activeFile, onPick, onChoose }: {
  shown: ActivePlugin[];
  emptyText: string;
  loading: boolean;
  selected: string | null;
  activeFile: string | null;
  onPick: (name: string) => void;
  onChoose: (name: string) => void;
}) {
  if (loading) return <div className="ptd-note">Reading the load order…</div>;
  if (shown.length === 0) return <div className="ptd-note">{emptyText}</div>;
  return (
    <>
      {shown.map(p => (
        <button
          key={p.Name}
          className={`ptd-row ${selected === p.Name ? 'selected' : ''}`}
          onClick={() => onPick(p.Name)}
          onDoubleClick={() => onChoose(p.Name)}
          title={`${p.Name}  (load order ${p.LoadOrder})`}
        >
          <span className="ptd-idx">{p.LoadOrder.toString(16).toUpperCase().padStart(2, '0')}</span>
          <span className="ptd-row-name">{p.Name}</span>
          <span className={`ptd-tag ptd-tag-${tagFor(p).toLowerCase()}`}>{tagFor(p)}</span>
          {p.Editable && <span className="ptd-badge" title="Already open for editing">open</span>}
          {activeFile !== null && p.Name.toLowerCase() === activeFile.toLowerCase() && <span className="ptd-badge" title="Active file">active</span>}
          {selected === p.Name && <Check size={13} className="ptd-row-check" />}
        </button>
      ))}
    </>
  );
}

function TargetWarnings({ chosen, nameValid, collides, createsNew, activeFile }: {
  chosen: string; nameValid: boolean; collides: boolean; createsNew: boolean; activeFile: string | null;
}) {
  return (
    <>
      {chosen.length > 0 && !nameValid && (
        <div className="ptd-note ptd-note-warn">"{chosen}" is not a usable plugin filename.</div>
      )}
      {collides && (
        <div className="ptd-note ptd-note-warn">
          {chosen} already exists in the load order. It will be written into rather than created.
        </div>
      )}

      {createsNew && (
        <div className="ptd-note ptd-note-warn" role="alert">
          {chosen} is not in the load order, so this creates a new plugin
          {activeFile ? `, and your edits will not go to the active file ${activeFile}` : ''}.
        </div>
      )}
    </>
  );
}
