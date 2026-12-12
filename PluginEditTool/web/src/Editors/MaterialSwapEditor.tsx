import { useState } from 'react';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import MaterialSwapPanel from './material/MaterialSwapPanel';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import { useRecordEditor } from './record/useRecordEditor';

function MaterialSwapRecord({ rec }: { rec: PickedRecord }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  return (
    <div className="rec-form">
      <p className="rec-muted">Editing {editor.snap?.editorId || rec.formKey} in {rec.plugin}</p>
      {editor.error && <p className="rec-error" role="alert">{editor.error}</p>}
      <MaterialSwapPanel editor={editor} />
    </div>
  );
}

export default function MaterialSwapEditor({ onBack }: { onBack: () => void }) {
  const [record, setRecord] = useState<PickedRecord | null>(null);
  return (
    <RecordEditorScreen id="material-swap-editor" title="Material swaps" noun="material swap" refTypes="MSWP"
      purpose="Choose a material swap, then list which materials it replaces and what shows in their place."
      helpTopics={SCREEN_TOPICS.material} onBack={onBack} record={record} onRecord={setRecord}
      toolbar={<NewRecordBar type="MSWP" noun="material swap" onCreated={setRecord} />}>
      {rec => <MaterialSwapRecord rec={rec} />}
    </RecordEditorScreen>
  );
}
