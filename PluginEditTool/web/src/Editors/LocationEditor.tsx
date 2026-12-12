import { useState, type ReactNode } from 'react';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import { RebuildBar, RefTables } from './location/LocationTables';
import { LOCATION_HINTS, LOCATION_SECTIONS, LOCATION_TABLES } from './location/locationData';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';

function LocationRecord({ rec }: { rec: PickedRecord }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const extra: Record<string, ReactNode> = {};
  if (editor.snap) {
    for (const [id, tables] of Object.entries(LOCATION_TABLES)) extra[id] = <RefTables editor={editor} tables={tables} />;
  }
  return (
    <>
      {editor.snap && <RebuildBar editor={editor} />}
      <RecordForm editor={editor} sections={LOCATION_SECTIONS} hints={LOCATION_HINTS} extra={extra} idPrefix="location" />
    </>
  );
}

export default function LocationEditor({ onBack }: { onBack: () => void }) {
  const [record, setRecord] = useState<PickedRecord | null>(null);
  const toolbar = (
    <div className="rec-newbar">
      <NewRecordBar type="LCTN" noun="location" onCreated={setRecord} />
    </div>
  );
  return (
    <RecordEditorScreen id="location-editor" title="Locations" noun="location" refTypes="LCTN"
      purpose="Choose a location, then set its name, parent and map marker, and rebuild the lists of references, unique actors and enable parents that belong to it."
      helpTopics={SCREEN_TOPICS.location} onBack={onBack} record={record} onRecord={setRecord} toolbar={toolbar}>
      {rec => <LocationRecord rec={rec} />}
    </RecordEditorScreen>
  );
}
