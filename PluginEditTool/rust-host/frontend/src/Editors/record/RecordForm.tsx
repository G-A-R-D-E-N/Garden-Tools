import { useMemo, useState, type KeyboardEvent, type ReactNode } from 'react';
import { EditorTabPanel, EditorTabs } from '../EditorTabs';
import { useReadOnly } from '../readOnlyContext';
import { ColourControl, FieldControl, LinkList } from './FieldControls';
import { LINK_TARGETS } from './linkTargets';
import {
  OTHER_SECTION, colourGroups, colourScale, labelFor, placeFields, visibleBases, type Field, type Hints, type Section,
} from './recordModel';
import type { RecordEditor } from './useRecordEditor';
import './record.css';

export function RecordToolbar({ editor }: { editor: RecordEditor }) {
  const { undo } = editor;
  const readOnly = useReadOnly();
  return (
    <div className="rec-toolbar">
      <span className="rec-current">Editing {editor.snap?.editorId || editor.formKey} ({editor.plugin})</span>
      <button type="button" className="sidebar-action-btn" disabled={readOnly || !undo.canUndo} onClick={undo.undo}>Undo</button>
      <button type="button" className="sidebar-action-btn" disabled={readOnly || !undo.canRedo} onClick={undo.redo}>Redo</button>
      {undo.message && <span className="rec-muted" role="status">{undo.message.text}</span>}
      {editor.error && <span className="rec-error" role="alert">{editor.error}</span>}
    </div>
  );
}

export function FieldRows({ editor, bases, hints = {} }: { editor: RecordEditor; bases: string[]; hints?: Hints }) {
  const readOnly = useReadOnly();
  const snap = editor.snap!;
  const colours = useMemo(() => colourGroups(bases), [bases]);
  const hidden = new Set([...colours.values()].flatMap(c => [c.g, c.b]));
  const onSet = (path: string, value: string, label: string) => void editor.setField(path, value, label);
  const onSetMany = (changes: [string, string][], label: string) => void (async () => {
    for (const [path, value] of changes) if (!(await editor.setField(path, value, label))) break;
  })();
  const rows: ReactNode[] = [];
  for (const base of bases) {
    if (hidden.has(base)) continue;
    const target = LINK_TARGETS[snap.type]?.[base];
    const hint = target && !hints[base]?.refTypes ? { ...hints[base], refTypes: target } : hints[base];
    const colour = colours.get(base);
    if (colour) {
      const title = labelFor(colour.prefix, hint);
      rows.push(
        <label key={base} className="rec-row"><span className="rec-label">{title}</span>
          <ColourControl snap={snap} colour={colour} title={title} scale={colourScale(snap.type)} readOnly={readOnly} onSetMany={onSetMany} />
        </label>);
      continue;
    }
    const title = labelFor(base, hint);
    if (hint?.list) {
      rows.push(<div key={base} className="rec-row"><span className="rec-label">{title}</span>
        <LinkList editor={editor} base={base} hint={hint} title={title} /></div>);
      continue;
    }
    const fields: Field[] = snap.fields.filter(f => f.base === base).sort((a, b) => (a.index ?? 0) - (b.index ?? 0));
    for (const field of fields) {
      const name = field.index === null ? title : `${title} ${field.index + 1}`;
      rows.push(
        <div key={field.path} className="rec-row"><span className="rec-label">{name}</span>
          <FieldControl field={field} title={name} hint={hint} readOnly={readOnly} onSet={onSet} />
          {hint?.note && <span className="rec-muted">{hint.note}</span>}
        </div>);
    }
  }
  if (rows.length === 0) return <div className="rec-muted">Nothing to edit in this part.</div>;
  return <div className="rec-rows">{rows}</div>;
}

function undoShortcut(e: KeyboardEvent<HTMLElement>, undo: RecordEditor['undo']) {
  const target = e.target as HTMLElement;
  if (!(e.ctrlKey || e.metaKey) || e.altKey || /^(INPUT|SELECT|TEXTAREA)$/.test(target.tagName)) return;
  const key = e.key.toLowerCase();
  if (key === 'z' && !e.shiftKey) { e.preventDefault(); undo.undo(); }
  else if (key === 'y' || key === 'z') { e.preventDefault(); undo.redo(); }
}

export default function RecordForm({ editor, sections, hints, extra = {}, idPrefix }: {
  editor: RecordEditor; sections: Section[]; hints?: Hints; extra?: Record<string, ReactNode>; idPrefix: string;
}) {
  const [active, setActive] = useState(sections[0]?.id ?? OTHER_SECTION);
  const { snap, undo } = editor;
  const placement = useMemo(() => {
    if (!snap) return new Map<string, string[]>();
    const present = visibleBases(snap);
    const always = Object.keys(hints ?? {}).filter(base => hints![base].always && !present.includes(base));
    return placeFields([...present, ...always], sections);
  }, [snap, sections, hints]);
  if (!snap) return <div className="rec-section" role="status">{editor.error || 'Loading...'}</div>;
  const all = [...sections, { id: OTHER_SECTION, title: 'Other', match: () => false } as Section];
  const shown = all.filter(s => (placement.get(s.id)?.length ?? 0) > 0 || extra[s.id] !== undefined);
  return (
    <section className="rec-form" tabIndex={-1} onKeyDown={e => undoShortcut(e, undo)}>
      <RecordToolbar editor={editor} />
      <EditorTabs tabs={shown.map(s => ({ id: s.id, label: s.title }))} active={active} onChange={setActive}
        ariaLabel="Sections" idPrefix={idPrefix} />
      {shown.map(s => (
        <EditorTabPanel key={s.id} id={s.id} idPrefix={idPrefix} active={s.id === (shown.some(x => x.id === active) ? active : shown[0]?.id)}>
          {s.hint && <p className="editor-purpose">{s.hint}</p>}
          {extra[s.id]}
          {!s.custom && <FieldRows editor={editor} bases={placement.get(s.id) ?? []} hints={hints} />}
        </EditorTabPanel>
      ))}
    </section>
  );
}
