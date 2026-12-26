import { useCallback, useEffect, useRef, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import ConditionsEditor from '../../panels/record/ConditionsEditor';
import FragmentCodeForm, { type FragmentFolders, type FragmentSlot, type FragmentWrite } from '../FragmentCodeForm';
import { friendlyError } from '../friendlyErrors';
import { useReadOnly } from '../readOnlyContext';
import { useSpellCheck } from '../spellCheck';
import type { RecordEditor } from '../record/useRecordEditor';
import { TERMINAL_ITEM_TYPES, bodyConditionsPath, itemConditionsPath } from './textData';

export interface TerminalText { text: string; id?: number }
export interface TerminalBody { text: TerminalText; conditions: number }
export interface TerminalItem {
  text: TerminalText; response: TerminalText | null; display: TerminalText | null;
  type: number; id: number; image: string; submenu: string | null; conditions: number;
}
export interface TerminalFragment { id: number; script: string; function: string }
export interface TerminalEntries {
  localized: boolean; header: TerminalText | null; welcome: TerminalText | null; body: TerminalBody[]; items: TerminalItem[];
  fragmentScript?: string | null; fragments?: TerminalFragment[];
}

type Draft = { body: (TerminalBody & { from?: number })[]; items: (TerminalItem & { from?: number })[]; header: TerminalText | null; welcome: TerminalText | null };

const textOut = (value: TerminalText, localized: boolean) =>
  (localized && value.id !== undefined ? { id: value.id } : { text: value.text });

function terminalPayload(entries: TerminalEntries, draft: Draft) {
  const out = (value: TerminalText | null) => (value === null ? null : textOut(value, entries.localized));
  return {
    header: out(draft.header),
    welcome: out(draft.welcome),
    body: draft.body.map(row => ({ text: textOut(row.text, entries.localized), from: row.from })),
    items: draft.items.map(row => ({
      text: textOut(row.text, entries.localized), response: out(row.response), display: out(row.display),
      type: row.type, id: row.id, image: row.image, submenu: row.submenu || null, from: row.from,
    })),
  };
}

const kept = (entries: TerminalEntries): Draft => ({
  header: entries.header, welcome: entries.welcome,
  body: entries.body.map((row, from) => ({ ...row, from })),
  items: entries.items.map((row, from) => ({ ...row, from })),
});

const changed = (value: string): TerminalText => ({ text: value });

function useTerminal(editor: RecordEditor) {
  const [entries, setEntries] = useState<TerminalEntries | null>(null);
  const [problem, setProblem] = useState('');
  const load = useCallback(async () => {
    const b = getBackend();
    if (!b) { setProblem('No backend bridge.'); return; }
    try {
      setEntries(JSON.parse(await b.GetTerminalEntries(editor.plugin, editor.formKey)) as TerminalEntries);
      setProblem('');
    } catch (e) {
      setProblem(friendlyError(errorText(e)).text);
    }
  }, [editor.plugin, editor.formKey]);
  useEffect(() => { void Promise.resolve().then(load); }, [load, editor.snap]);
  const queue = useRef<Promise<unknown>>(Promise.resolve());
  const [pending, setPending] = useState(0);
  const write = useCallback((next: (draft: Draft) => Draft): Promise<boolean> => {
    if (!entries) return Promise.resolve(false);
    setPending(count => count + 1);
    const run = queue.current.then(() => editor.edit(async b => {
      const current = JSON.parse(await b.GetTerminalEntries(editor.plugin, editor.formKey)) as TerminalEntries;
      const payload = terminalPayload(current, next(kept(current)));
      await b.SetTerminalEntries(editor.plugin, editor.formKey, JSON.stringify(payload));
    }, true)).then(async ok => { await load(); return ok; }).finally(() => setPending(count => count - 1));
    queue.current = run.catch(() => false);
    return run;
  }, [entries, editor, load]);
  return { entries, problem, write, busy: pending > 0, reload: load };
}

function moved<T>(list: T[], at: number, delta: number): T[] {
  const to = at + delta;
  if (to < 0 || to >= list.length) return list;
  const next = [...list];
  [next[at], next[to]] = [next[to], next[at]];
  return next;
}

function TerminalPreview({ entries }: { entries: TerminalEntries }) {
  const body = entries.body[0]?.text.text ?? '';
  return (
    <div className="term-preview" role="group" aria-label="Terminal preview">
      {entries.header?.text && <div className="term-line">{entries.header.text}</div>}
      {entries.welcome?.text && <div className="term-line">{entries.welcome.text}</div>}
      {body && <div className="term-body">{body}</div>}
      {entries.items.map((item, at) => <div key={at} className="term-item">&gt; {item.text.text}</div>)}
      {entries.body.length > 1 && <span className="term-note">The game shows the first body text whose conditions pass.</span>}
    </div>
  );
}

interface TextInputProps { label: string; value: string; disabled: boolean; long?: boolean; onCommit: (value: string) => void }

function TextInput(props: TextInputProps) {
  return <EditableText key={props.value} {...props} />;
}

function EditableText({ label, value, disabled, long, onCommit }: TextInputProps) {
  const spellCheck = useSpellCheck();
  const [draft, setDraft] = useState(value);
  const commit = () => { if (draft !== value) onCommit(draft); };
  return long
    ? <textarea className="rec-input" aria-label={label} value={draft} disabled={disabled} spellCheck={spellCheck}
        onChange={e => setDraft(e.target.value)} onBlur={commit} />
    : <input className="rec-input" aria-label={label} value={draft} disabled={disabled} spellCheck={spellCheck}
        onChange={e => setDraft(e.target.value)} onBlur={commit} onKeyDown={e => { if (e.key === 'Enter') commit(); }} />;
}

function RowButtons({ name, at, count, disabled, onMove, onRemove, onConditions, conditions }:
  { name: string; at: number; count: number; disabled: boolean; conditions: number;
    onMove: (delta: number) => void; onRemove: () => void; onConditions: () => void }) {
  return (
    <>
      <button type="button" className="sidebar-action-btn" aria-label={`Conditions of ${name} ${at + 1}`} onClick={onConditions}>
        Conditions ({conditions})
      </button>
      <button type="button" className="sidebar-action-btn" disabled={disabled || at === 0} aria-label={`Move ${name} ${at + 1} up`}
        onClick={() => onMove(-1)}>Up</button>
      <button type="button" className="sidebar-action-btn" disabled={disabled || at === count - 1} aria-label={`Move ${name} ${at + 1} down`}
        onClick={() => onMove(1)}>Down</button>
      <button type="button" className="sidebar-action-btn" disabled={disabled} aria-label={`Remove ${name} ${at + 1}`}
        onClick={onRemove}>Remove</button>
    </>
  );
}

export function TerminalTextPanel({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const spellCheck = useSpellCheck();
  const { entries, problem, write, busy } = useTerminal(editor);
  const locked = readOnly || busy;
  const [adding, setAdding] = useState('');
  const [conditionsFor, setConditionsFor] = useState<number | null>(null);
  if (problem) return <p className="rec-warning">{problem}</p>;
  if (!entries) return <span className="rec-muted">Reading the terminal…</span>;
  const setOptional = (key: 'header' | 'welcome', value: string) =>
    void write(draft => ({ ...draft, [key]: value === '' ? null : changed(value) }));
  const add = async () => {
    const text = adding.trim();
    if (text === '') return;
    if (await write(draft => ({ ...draft, body: [...draft.body, { text: changed(text), conditions: 0 }] }))) setAdding('');
  };
  return (
    <div className="rec-list" role="group" aria-label="Terminal text">
      <div className="rec-list-row">
        <span className="rec-label">Header</span>
        <TextInput label="Header text" value={entries.header?.text ?? ''} disabled={locked}
          onCommit={value => setOptional('header', value)} />
      </div>
      <div className="rec-list-row">
        <span className="rec-label">Welcome</span>
        <TextInput label="Welcome text" value={entries.welcome?.text ?? ''} disabled={locked}
          onCommit={value => setOptional('welcome', value)} />
      </div>
      {entries.body.length === 0 && <span className="rec-muted">No body text.</span>}
      {entries.body.map((row, at) => (
        <div key={at} className="rec-list-row">
          <span className="rec-label">Body {at + 1}</span>
          <TextInput long label={`Body text ${at + 1}`} value={row.text.text} disabled={locked}
            onCommit={value => {
              if (value.trim() === '') return;
              void write(draft => ({ ...draft, body: draft.body.map((b, i) => (i === at ? { ...b, text: changed(value) } : b)) }));
            }} />
          <RowButtons name="body text" at={at} count={entries.body.length} disabled={locked} conditions={row.conditions}
            onConditions={() => setConditionsFor(at)}
            onMove={delta => void write(draft => ({ ...draft, body: moved(draft.body, at, delta) }))}
            onRemove={() => void write(draft => ({ ...draft, body: draft.body.filter((_, i) => i !== at) }))} />
        </div>
      ))}
      <div className="rec-list-row">
        <textarea className="rec-input" aria-label="New body text" placeholder="Body text" value={adding} disabled={locked}
          spellCheck={spellCheck} onChange={e => setAdding(e.target.value)} />
        <button type="button" className="sidebar-action-btn" disabled={locked || adding.trim() === ''} onClick={() => void add()}>
          Add body text
        </button>
      </div>
      <TerminalPreview entries={entries} />
      {conditionsFor !== null && (
        <ConditionsEditor plugin={editor.plugin} record={editor.formKey} path={bodyConditionsPath(conditionsFor)}
          label={`${editor.snap?.editorId || editor.formKey} body text ${conditionsFor + 1}`}
          onClose={() => { setConditionsFor(null); void editor.reload(); }} />
      )}
    </div>
  );
}

function TerminalMenuItem({ item, at, count, locked, onUpdate, onConditions, onMove, onRemove }: {
  item: TerminalItem;
  at: number;
  count: number;
  locked: boolean;
  onUpdate: (change: Partial<TerminalItem>) => void;
  onConditions: () => void;
  onMove: (delta: number) => void;
  onRemove: () => void;
}) {
  const n = at + 1;
  return (
    <fieldset className="rec-list-group" aria-label={`Menu item ${n}`}>
      <div className="rec-list-row">
        <span className="rec-label">Item {n}</span>
        <TextInput label={`Menu item ${n} text`} value={item.text.text} disabled={locked}
          onCommit={value => { if (value.trim() !== '') onUpdate({ text: changed(value) }); }} />
        <RowButtons name="menu item" at={at} count={count} disabled={locked} conditions={item.conditions}
          onConditions={onConditions}
          onMove={onMove}
          onRemove={onRemove} />
      </div>
      <div className="rec-list-row">
        <label>Type{' '}
          <select aria-label={`Menu item ${n} type`} value={item.type} disabled={locked}
            onChange={e => onUpdate({ type: Number(e.target.value) })}>
            {Object.entries(TERMINAL_ITEM_TYPES).map(([value, name]) => <option key={value} value={value}>{name}</option>)}
            {!(item.type in TERMINAL_ITEM_TYPES) && <option value={item.type}>Unknown {item.type}</option>}
          </select>
        </label>
        <label>Item ID{' '}
          <input className="rec-input" type="number" min={0} max={65535} aria-label={`Menu item ${n} ID`} defaultValue={item.id}
            key={item.id} disabled={locked}
            onBlur={e => { const id = Number(e.target.value); if (Number.isInteger(id) && id >= 0 && id <= 65535 && id !== item.id) onUpdate({ id }); }} />
        </label>
      </div>
      <div className="rec-list-row">
        <span className="rec-label">Response</span>
        <TextInput long label={`Menu item ${n} response text`} value={item.response?.text ?? ''} disabled={locked}
          onCommit={value => onUpdate({ response: value === '' ? null : changed(value) })} />
      </div>
      {item.type === 8 && (
        <div className="rec-list-row">
          <span className="rec-label">Display</span>
          <TextInput long label={`Menu item ${n} display text`} value={item.display?.text ?? ''} disabled={locked}
            onCommit={value => onUpdate({ display: value === '' ? null : changed(value) })} />
        </div>
      )}
      {item.type === 16 && (
        <div className="rec-list-row">
          <span className="rec-label">Image</span>
          <TextInput label={`Menu item ${n} image`} value={item.image} disabled={locked}
            onCommit={value => onUpdate({ image: value })} />
        </div>
      )}
      {(item.type === 4 || item.submenu) && (
        <div className="rec-list-row">
          <span className="rec-label">Submenu</span>
          <TextInput label={`Menu item ${n} submenu`} value={item.submenu ?? ''} disabled={locked}
            onCommit={value => onUpdate({ submenu: value.trim() || null })} />
        </div>
      )}
    </fieldset>
  );
}

export function TerminalMenuPanel({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const spellCheck = useSpellCheck();
  const { entries, problem, write, busy } = useTerminal(editor);
  const locked = readOnly || busy;
  const [adding, setAdding] = useState('');
  const [conditionsFor, setConditionsFor] = useState<number | null>(null);
  if (problem) return <p className="rec-warning">{problem}</p>;
  if (!entries) return <span className="rec-muted">Reading the terminal…</span>;
  const update = (at: number, change: Partial<TerminalItem>) =>
    void write(draft => ({ ...draft, items: draft.items.map((item, i) => (i === at ? { ...item, ...change } : item)) }));
  const add = async () => {
    const text = adding.trim();
    if (text === '') return;
    const item: TerminalItem = { text: changed(text), response: null, display: null, type: 8, id: entries.items.reduce((top, row) => Math.max(top, row.id), 0) + 1,
      image: '', submenu: null, conditions: 0 };
    if (await write(draft => ({ ...draft, items: [...draft.items, item] }))) setAdding('');
  };
  return (
    <div className="rec-list" role="group" aria-label="Terminal menu items">
      {entries.items.length === 0 && <span className="rec-muted">No menu items.</span>}
      {entries.items.map((item, at) => (
        <TerminalMenuItem key={at} item={item} at={at} count={entries.items.length} locked={locked}
          onUpdate={change => update(at, change)}
          onConditions={() => setConditionsFor(at)}
          onMove={delta => void write(draft => ({ ...draft, items: moved(draft.items, at, delta) }))}
          onRemove={() => void write(draft => ({ ...draft, items: draft.items.filter((_, i) => i !== at) }))} />
      ))}
      <div className="rec-list-row">
        <input className="rec-input" aria-label="New menu item text" placeholder="Menu item text" value={adding} disabled={locked}
          spellCheck={spellCheck} onChange={e => setAdding(e.target.value)} onKeyDown={e => { if (e.key === 'Enter') void add(); }} />
        <button type="button" className="sidebar-action-btn" disabled={locked || adding.trim() === ''} onClick={() => void add()}>
          Add menu item
        </button>
      </div>
      {conditionsFor !== null && (
        <ConditionsEditor plugin={editor.plugin} record={editor.formKey} path={itemConditionsPath(conditionsFor)}
          label={`${editor.snap?.editorId || editor.formKey} menu item ${conditionsFor + 1}`}
          onClose={() => { setConditionsFor(null); void editor.reload(); }} />
      )}
    </div>
  );
}

const terminalFunction = (id: number) => `Fragment_Terminal_${String(id).padStart(2, '0')}`;

export function TerminalFragmentsPanel({ editor }: { editor: RecordEditor }) {
  const { entries, problem, reload } = useTerminal(editor);
  const [error, setError] = useState('');
  const [folders, setFolders] = useState<FragmentFolders>({ outputDir: '', importsDir: '' });
  if (problem) return <p className="rec-warning">{problem}</p>;
  if (!entries) return <span className="rec-muted">Reading the terminal…</span>;
  const fragments = entries.fragments ?? [];
  const slots: FragmentSlot[] = entries.items.map((item, at) => ({
    id: String(item.id), label: `Item ${at + 1} (ID ${item.id}): ${item.text.text || 'no text'}`,
    functionName: terminalFunction(item.id), bound: fragments.find(f => f.id === item.id),
  }));
  const orphans = fragments.filter(f => !entries.items.some(item => item.id === f.id));
  const backend = getBackend();
  const write = backend
    ? async (fragment: FragmentWrite): Promise<boolean> => {
      setError('');
      try {
        await backend.SetTerminalFragmentCode(editor.plugin, editor.formKey, Number(fragment.slot), fragment.scriptName,
          fragment.outputDir, fragment.importsDir, fragment.code);
        void editor.reload();
        return true;
      } catch (e) {
        setError(friendlyError(errorText(e)).text);
        return false;
      } finally {
        await reload();
      }
    }
    : null;
  const listed = [
    ...slots.filter(slot => slot.bound).map(slot => ({ key: slot.id, text: `${slot.label}: ${slot.bound?.script} · ${slot.bound?.function}` })),
    ...orphans.map(f => ({ key: `gone-${f.id}`, text: `Item ID ${f.id} (no longer on the menu): ${f.script} · ${f.function}` })),
  ];
  return (
    <div className="rec-fragments" role="group" aria-label="Terminal fragments">
      {error && <span className="rec-error" role="alert">{error}</span>}
      {listed.length === 0
        ? <p className="rec-muted">No script fragment is attached to this terminal.</p>
        : <ul className="fragment-list" aria-label="Attached fragments">{listed.map(row => <li key={row.key}>{row.text}</li>)}</ul>}
      {slots.length === 0
        ? <p className="rec-muted">Add a menu item first. A fragment runs when the player picks its item.</p>
        : (
          <FragmentCodeForm key={editor.formKey} slots={slots} initialSlot={slots[0].id}
            defaultScript={entries.fragmentScript || `TERM_${editor.formKey.split(':')[0]}`} owner="terminal" noKmyQuest
            placeholder="akTerminalRef is the terminal the player is using, for example: Game.GetPlayer().AddItem(Game.GetCaps(), 25)"
            helpTopic="text-terminal-fragment" folders={folders} onFolders={setFolders} write={write} />
        )}
    </div>
  );
}
