import { useState, type ReactNode } from 'react';
import { ChevronLeft } from 'lucide-react';
import RecordPicker, { type PickedRecord } from '../../panels/record/RecordPicker';
import HelpDrawer from '../help/HelpDrawer';
import WritableScope from '../WritableScope';

export default function RecordEditorScreen({ id, title, noun, purpose, refTypes, helpTopics, onBack, picker = true, record, onRecord, side, toolbar, children }: {
  id: string;
  title: string;
  noun: string;
  purpose: string;
  refTypes: string;
  helpTopics: readonly string[];
  onBack: () => void;
  picker?: boolean;
  record: PickedRecord | null;
  onRecord: (record: PickedRecord | null) => void;
  side?: ReactNode;
  toolbar?: ReactNode;
  children: (record: PickedRecord) => ReactNode;
}) {
  const [helpOpen, setHelpOpen] = useState(false);
  const [picking, setPicking] = useState(false);
  return (
    <section className="editor-screen" aria-labelledby={`${id}-title`}>
      <div className="editor-screen-body">
        <header className="editor-screen-header">
          <button type="button" className="sidebar-action-btn" onClick={onBack}><ChevronLeft size={14} /> Back</button>
          <h3 id={`${id}-title`}>{title}</h3>
          {picker && <button type="button" className="sidebar-action-btn" onClick={() => setPicking(true)}>Choose {noun}</button>}
          <button type="button" className="sidebar-action-btn" aria-expanded={helpOpen}
            onClick={() => setHelpOpen(open => !open)}>Help</button>
        </header>
        <p className="editor-purpose">{purpose}</p>
        {toolbar}
        <div className={side ? 'rec-split' : undefined}>
        {side}
        <WritableScope plugin={record?.plugin ?? ''} formKey={record?.formKey ?? ''}
          onCopied={target => { if (record) onRecord({ formKey: record.formKey, plugin: target }); }}>
          {record === null
            ? <div className="editor-empty">Choose a {noun} to start editing it. Nothing changes until you edit a field.</div>
            : <div key={`${record.plugin}|${record.formKey}`}>{children(record)}</div>}
        </WritableScope>
        </div>
        {picking && (
          <RecordPicker title={title} refType={title} refTypes={refTypes}
            onPick={(formKey, plugin) => { onRecord({ formKey, plugin }); setPicking(false); }}
            onClose={() => setPicking(false)} />
        )}
      </div>
      {helpOpen && <HelpDrawer topicIds={helpTopics} onClose={() => setHelpOpen(false)} />}
    </section>
  );
}
