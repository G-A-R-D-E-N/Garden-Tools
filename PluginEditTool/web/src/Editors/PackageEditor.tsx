import { useState } from 'react';
import ConditionsEditor from '../panels/record/ConditionsEditor';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import { PACKAGE_HINTS, PACKAGE_SECTIONS } from './package/packageData';
import PackageFragments from './package/PackageFragments';
import ProcedureTree from './package/ProcedureTree';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';
import { useReadOnly } from './readOnlyContext';

function PackageRecord({ rec }: { rec: PickedRecord }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const readOnly = useReadOnly();
  const [conditions, setConditions] = useState(false);
  const extra = {
    general: (
      <p><button type="button" className="sidebar-action-btn" disabled={readOnly} onClick={() => setConditions(true)}>Conditions</button></p>
    ),
    procedure: <ProcedureTree plugin={rec.plugin} formKey={rec.formKey} onChanged={() => void editor.reload()} />,
    fragments: <PackageFragments plugin={rec.plugin} formKey={rec.formKey} onChanged={() => void editor.reload()} />,
  };
  return (
    <>
      <RecordForm editor={editor} sections={PACKAGE_SECTIONS} hints={PACKAGE_HINTS} extra={extra} idPrefix="package" />
      {conditions && (
        <ConditionsEditor plugin={rec.plugin} record={rec.formKey} path="Conditions" label={editor.snap?.editorId || rec.formKey}
          onClose={() => { setConditions(false); void editor.reload(); }} />
      )}
    </>
  );
}

export default function PackageEditor({ onBack }: { onBack: () => void }) {
  const [record, setRecord] = useState<PickedRecord | null>(null);
  return (
    <RecordEditorScreen id="package-editor" title="AI packages" noun="package" refTypes="PACK"
      purpose="Choose an AI package, then edit its type, schedule, location, conditions and the tree of steps it runs."
      helpTopics={SCREEN_TOPICS.package} onBack={onBack} record={record} onRecord={setRecord}
      toolbar={<NewRecordBar type="PACK" noun="package" onCreated={setRecord} />}>
      {rec => <PackageRecord rec={rec} />}
    </RecordEditorScreen>
  );
}
