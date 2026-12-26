import { useEffect, useState } from 'react';
import RecordPicker from '../../panels/record/RecordPicker';
import { ScalarCell } from '../../panels/record/ScalarEditor';
import { useReadOnly } from '../readOnlyContext';
import { useSpellCheck } from '../spellCheck';
import { isRequiredLink } from './linkTargets';
import { fieldOf, fromHex, isEmptyLinkValue, isProse, listOf, toHex, type Colour, type Field, type FieldHint, type Snapshot } from './recordModel';
import { useLabel } from './useLabel';
import type { RecordEditor } from './useRecordEditor';

export function RefControl({ value, title, refTypes, required, disabled, onChange }: {
  value: string; title: string; refTypes?: string; required?: boolean; disabled: boolean; onChange: (formKey: string) => void;
}) {
  const [picking, setPicking] = useState(false);
  const label = useLabel(value);
  return (
    <span className="rec-ref">
      <span className="rec-ref-label" title={value}>{label}</span>
      <button type="button" className="sidebar-action-btn" disabled={disabled} aria-label={`Choose ${title}`}
        onClick={() => setPicking(true)}>Choose</button>
      {!required && (
        <button type="button" className="sidebar-action-btn" disabled={disabled || isEmptyLinkValue(value)} aria-label={`Clear ${title}`}
          onClick={() => onChange('')}>Clear</button>
      )}
      {picking && (
        <RecordPicker title={title} refType={refTypes ?? null} refTypes={refTypes ?? null}
          onPick={formKey => { setPicking(false); onChange(formKey); }} onClose={() => setPicking(false)} />
      )}
    </span>
  );
}

function TextControl({ value, title, disabled, long, spellCheck, onCommit }: {
  value: string; title: string; disabled: boolean; long?: boolean; spellCheck: boolean; onCommit: (value: string) => void;
}) {
  const [draft, setDraft] = useState(value);
  useEffect(() => { void Promise.resolve().then(() => setDraft(value)); }, [value]);
  const commit = () => { if (draft !== value) onCommit(draft); };
  if (long) {
    return (
      <textarea className="rec-input rec-long" aria-label={title} value={draft} disabled={disabled} rows={6} spellCheck={spellCheck}
        onChange={e => setDraft(e.target.value)} onBlur={commit}
        onKeyDown={e => { if (e.key === 'Escape') setDraft(value); }} />
    );
  }
  return (
    <input className="rec-input" aria-label={title} value={draft} disabled={disabled} spellCheck={spellCheck}
      onChange={e => setDraft(e.target.value)} onBlur={commit}
      onKeyDown={e => { if (e.key === 'Enter') { e.preventDefault(); commit(); } if (e.key === 'Escape') setDraft(value); }} />
  );
}

export function FieldControl({ field, title, hint, readOnly, onSet }: {
  field: Field; title: string; hint?: FieldHint; readOnly: boolean; onSet: (path: string, value: string, label: string) => void;
}) {
  const spell = useSpellCheck();
  const disabled = readOnly || !field.editable || hint?.readonly === true;
  const presentation = field.presentation ?? (hint?.flags ? { kind: 'flags' as const, names: hint.flags } : undefined);
  const set = (value: string) => onSet(field.path, value, title);
  if (field.isRef) {
    const required = isRequiredLink(field.path.slice(0, field.path.indexOf('\\')), field.base);
    return <RefControl value={field.value} title={title} refTypes={hint?.refTypes} required={required} disabled={disabled} onChange={set} />;
  }
  if (presentation) {
    return <ScalarCell presentation={presentation} value={field.value} disabled={disabled} onValue={set} />;
  }
  if (hint?.options) {
    const known = hint.options.some(o => o.value === field.value);
    return (
      <select className="rec-input" aria-label={title} value={field.value} disabled={disabled} onChange={e => set(e.target.value)}>
        {!known && <option value={field.value}>{field.value === '' ? '(not set)' : `Unknown (${field.value})`}</option>}
        {hint.options.map(o => <option key={o.value} value={o.value}>{o.name}</option>)}
      </select>
    );
  }
  return <TextControl value={field.value} title={title} disabled={disabled} long={hint?.long}
    spellCheck={spell && isProse(field.base, hint)} onCommit={set} />;
}

export function ColourControl({ snap, colour, title, scale, readOnly, onSetMany }: {
  snap: Snapshot; colour: Colour; title: string; scale: number; readOnly: boolean;
  onSetMany: (changes: [string, string][], label: string) => void;
}) {
  const [r, g, b] = [colour.r, colour.g, colour.b].map(base => fieldOf(snap, base));
  if (!r || !g || !b) return null;
  const disabled = readOnly || !r.editable || !g.editable || !b.editable;
  return (
    <input type="color" className="rec-colour" aria-label={title} disabled={disabled}
      value={toHex(r.value, g.value, b.value, scale)}
      onChange={e => {
        const [nr, ng, nb] = fromHex(e.target.value, scale);
        onSetMany([[r.path, nr], [g.path, ng], [b.path, nb]], title);
      }} />
  );
}

export function LinkList({ editor, base, hint, title }: {
  editor: RecordEditor; base: string; hint?: FieldHint; title: string;
}) {
  const readOnly = useReadOnly();
  const [picking, setPicking] = useState(false);
  const snap = editor.snap!;
  const items = listOf(snap, base);
  const listPath = `${snap.type}\\${base}`;
  return (
    <div className="rec-list" role="group" aria-label={title}>
      {items.length === 0 && <span className="rec-muted">Empty</span>}
      {items.map(item => (
        <div key={item.index} className="rec-list-row">
          <ListLabel formKey={item.value} />
          <button type="button" className="sidebar-action-btn" disabled={readOnly || !item.editable}
            aria-label={`Remove ${title} ${item.index! + 1}`}
            onClick={() => void editor.removeLink(listPath, item.index!)}>Remove</button>
        </div>
      ))}
      <button type="button" className="sidebar-action-btn" disabled={readOnly} aria-label={`Add to ${title}`}
        onClick={() => setPicking(true)}>Add</button>
      {picking && (
        <RecordPicker title={title} refType={hint?.refTypes ?? null} refTypes={hint?.refTypes ?? null}
          onPick={formKey => { setPicking(false); void editor.insertLink(listPath, items.length, formKey); }}
          onClose={() => setPicking(false)} />
      )}
    </div>
  );
}

function ListLabel({ formKey }: { formKey: string }) {
  const label = useLabel(formKey);
  return <span className="rec-ref-label" title={formKey}>{label}</span>;
}
