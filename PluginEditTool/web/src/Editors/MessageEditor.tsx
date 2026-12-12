import { useState, type ReactNode } from 'react';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import NewRecordBar from './record/NewRecordBar';
import CountedRows from './record/CountedRows';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';
import MessageButtons from './text/MessageButtons';
import { TerminalFragmentsPanel, TerminalMenuPanel, TerminalTextPanel } from './text/TerminalPanels';
import { BookTextPanel, HolotapePanel, MessageTextPanel } from './text/TextPanels';
import { TEXT_LAYOUTS, TEXT_NAMES, TEXT_TYPES, type TextType } from './text/textData';

function TextRecord({ rec, type }: { rec: PickedRecord; type: TextType }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const { sections, hints } = TEXT_LAYOUTS[type];
  let extra: Record<string, ReactNode> = {};
  if (editor.snap && type === 'MESG') {
    extra = { text: <MessageTextPanel editor={editor} hints={hints} />, buttons: <MessageButtons editor={editor} hints={hints} /> };
  } else if (editor.snap && type === 'BOOK') {
    extra = { text: <BookTextPanel editor={editor} hints={hints} /> };
  } else if (editor.snap && type === 'NOTE') {
    extra = { holotape: <HolotapePanel editor={editor} hints={hints} /> };
  } else if (editor.snap && type === 'TERM') {
    extra = {
      text: <TerminalTextPanel editor={editor} />, menu: <TerminalMenuPanel editor={editor} />,
      fragments: <TerminalFragmentsPanel editor={editor} />,
      holotapes: <CountedRows editor={editor} list="Holotapes" subrecord="COCT" seeded={false} noun="Holotape"
        columns={[{ base: 'Holotape', label: 'Holotape', hint: { refTypes: 'NOTE' } }, { base: 'HolotapeCount', label: 'Count' }]} />,
    };
  }
  return <RecordForm editor={editor} sections={sections} hints={hints} extra={extra} idPrefix={`text-${type}`} />;
}

export default function MessageEditor({ onBack }: { onBack: () => void }) {
  const [type, setType] = useState<TextType>('MESG');
  const [record, setRecord] = useState<PickedRecord | null>(null);
  const noun = TEXT_NAMES[type].toLowerCase();
  const toolbar = (
    <div className="rec-newbar">
      <label>Kind{' '}
        <select aria-label="Record kind" value={type} onChange={e => { setType(e.target.value as TextType); setRecord(null); }}>
          {TEXT_TYPES.map(t => <option key={t} value={t}>{TEXT_NAMES[t]}</option>)}
        </select>
      </label>
      <NewRecordBar key={type} type={type} noun={noun} onCreated={setRecord} />
    </div>
  );
  return (
    <RecordEditorScreen id="text-editor" title="Messages, books, holotapes and terminals" noun={noun} refTypes={type}
      purpose="Choose a message, book, holotape or terminal, then edit the text the player reads and see a preview of how it shows."
      helpTopics={SCREEN_TOPICS.text} onBack={onBack} record={record} onRecord={setRecord} toolbar={toolbar}>
      {rec => <TextRecord rec={rec} type={type} />}
    </RecordEditorScreen>
  );
}
