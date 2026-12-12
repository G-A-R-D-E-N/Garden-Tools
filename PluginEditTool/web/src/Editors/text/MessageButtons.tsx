import { useState } from 'react';
import type { Backend } from '../../core/backend';
import ConditionsEditor from '../../panels/record/ConditionsEditor';
import { useReadOnly } from '../readOnlyContext';
import { useSpellCheck } from '../spellCheck';
import { FieldControl } from '../record/FieldControls';
import { fieldOf, listOf, type Hints } from '../record/recordModel';
import type { RecordEditor } from '../record/useRecordEditor';
import { MESSAGE_BOX_BIT, buttonConditionsPath } from './textData';

async function readConditions(b: Backend, plugin: string, formKey: string, index: number): Promise<string> {
  const raw = await b.GetConditionsAt(plugin, formKey, buttonConditionsPath(index));
  let parsed: unknown;
  try { parsed = JSON.parse(raw); } catch { parsed = null; }
  if (!Array.isArray(parsed)) throw new Error(`Could not read the conditions of button ${index + 1}, so the buttons were not changed.`);
  return raw;
}

async function rewriteButtons(b: Backend, plugin: string, formKey: string, texts: string[], from: number[]) {
  const kept: string[] = [];
  for (const old of from) kept.push(await readConditions(b, plugin, formKey, old));
  await b.SetMessageButtons(plugin, formKey, JSON.stringify(texts));
  const lost: number[] = [];
  for (let at = 0; at < kept.length; at++) {
    if ((JSON.parse(kept[at]) as unknown[]).length === 0) continue;
    try {
      await b.SetConditionsAt(plugin, formKey, buttonConditionsPath(at), kept[at]);
    } catch {
      lost.push(at + 1);
    }
  }
  if (lost.length > 0) {
    throw new Error(`The buttons were changed, but the conditions of button ${lost.join(', ')} could not be put back. Set them again with the Conditions button.`);
  }
}

export default function MessageButtons({ editor, hints }: { editor: RecordEditor; hints: Hints }) {
  const readOnly = useReadOnly();
  const spellCheck = useSpellCheck();
  const [draft, setDraft] = useState('');
  const [conditionsFor, setConditionsFor] = useState<number | null>(null);
  const snap = editor.snap!;
  const buttons = listOf(snap, 'ButtonText');
  const notification = (Number(fieldOf(snap, 'Flags')?.value) & MESSAGE_BOX_BIT) === 0;
  const texts = buttons.map(button => button.value);
  const locked = readOnly || buttons.some(button => !button.editable);
  const onSet = (path: string, value: string, label: string) => void editor.setField(path, value, label);
  const rewrite = (next: string[], from: number[]) =>
    editor.edit(b => rewriteButtons(b, editor.plugin, editor.formKey, next, from), true);
  const add = async () => {
    const text = draft.trim();
    if (text === '') return;
    if (await rewrite([...texts, text], texts.map((_, at) => at))) setDraft('');
  };
  const remove = (index: number) => {
    const from = texts.map((_, at) => at).filter(at => at !== index);
    void rewrite(from.map(at => texts[at]), from);
  };
  return (
    <div className="rec-list" role="group" aria-label="Message buttons">
      {buttons.length === 0 && <span className="rec-muted">No buttons.</span>}
      {notification && <p className="rec-warning">This message shows as a notification. Adding or removing a button also turns on the Message Box flag, because only a message box shows buttons.</p>}
      {buttons.map(button => {
        const at = button.index!;
        const title = `Button ${at + 1} text`;
        return (
          <div key={at} className="rec-list-row">
            <span className="rec-label">Button {at + 1}</span>
            <FieldControl field={button} title={title} hint={hints.ButtonText} readOnly={readOnly} onSet={onSet} />
            <button type="button" className="sidebar-action-btn" disabled={readOnly} aria-label={`Conditions of button ${at + 1}`}
              onClick={() => setConditionsFor(at)}>Conditions</button>
            <button type="button" className="sidebar-action-btn" disabled={locked} aria-label={`Remove button ${at + 1}`}
              onClick={() => remove(at)}>Remove</button>
          </div>
        );
      })}
      <div className="rec-list-row">
        <input className="rec-input" aria-label="New button text" placeholder="Button text" value={draft} disabled={locked} spellCheck={spellCheck}
          onChange={e => setDraft(e.target.value)} onKeyDown={e => { if (e.key === 'Enter') void add(); }} />
        <button type="button" className="sidebar-action-btn" disabled={locked || draft.trim() === ''} onClick={() => void add()}>Add button</button>
      </div>
      {locked && !readOnly && <span className="rec-muted">This plugin keeps button text in its string files, so its buttons cannot be changed here. Their conditions can.</span>}
      {conditionsFor !== null && (
        <ConditionsEditor plugin={editor.plugin} record={editor.formKey} path={buttonConditionsPath(conditionsFor)}
          label={`${snap.editorId || editor.formKey} button ${conditionsFor + 1}`}
          onClose={() => { setConditionsFor(null); void editor.reload(); }} />
      )}
    </div>
  );
}
