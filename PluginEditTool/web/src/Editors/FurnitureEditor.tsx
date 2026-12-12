import { useState, type ReactNode } from 'react';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import FurnitureMarkers from './furniture/FurnitureMarkers';
import { ENTRY_POINT_FLAGS, FURNITURE_HINTS, FURNITURE_SECTIONS } from './furniture/furnitureData';
import CountedRows from './record/CountedRows';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';

const ENTRY_TYPE_OPTIONS = [[1, 'Sit'], [2, 'Lay'], [4, 'Lean']].map(([value, name]) => ({ value: String(value), name: String(name) }));

function FurnitureRecord({ rec }: { rec: PickedRecord }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const extra: Record<string, ReactNode> = {};
  if (editor.snap) {
    extra.markers = <FurnitureMarkers editor={editor} />;
    extra.items = <CountedRows editor={editor} list="Items" subrecord="COCT" seeded={false} noun="Item"
      columns={[{ base: 'ItemObject', label: 'Item' }, { base: 'ItemCount', label: 'Count' }]} />;
    extra.entry = (
      <>
        <h4>Disabled entry points</h4>
        <CountedRows editor={editor} list="Markers" subrecord="ENAM" seeded={false} group noun="Entry row"
          columns={[{ base: 'MarkerIndex', label: 'Marker index' }, { base: 'MarkerDisabledPoints', label: 'Turned off', hint: { flags: ENTRY_POINT_FLAGS } }]} />
        <h4>Entry types</h4>
        <CountedRows editor={editor} list="MarkerEntryPointList" subrecord="FNPR" seeded={false} group noun="Entry type"
          columns={[{ base: 'MarkerEntryType', label: 'Pose', hint: { options: ENTRY_TYPE_OPTIONS } },
            { base: 'MarkerEntryPoints', label: 'From', hint: { flags: ENTRY_POINT_FLAGS } }]} />
      </>
    );
  }
  return <RecordForm editor={editor} sections={FURNITURE_SECTIONS} hints={FURNITURE_HINTS} extra={extra} idPrefix="furniture" />;
}

export default function FurnitureEditor({ onBack }: { onBack: () => void }) {
  const [record, setRecord] = useState<PickedRecord | null>(null);
  const toolbar = (
    <div className="rec-newbar">
      <NewRecordBar type="FURN" noun="furniture" onCreated={setRecord} />
    </div>
  );
  return (
    <RecordEditorScreen id="furniture-editor" title="Furniture" noun="furniture" refTypes="FURN"
      purpose="Choose a piece of furniture or a workbench, then place its markers, pick which sides an actor gets on from and set what it is used for."
      helpTopics={SCREEN_TOPICS.furniture} onBack={onBack} record={record} onRecord={setRecord} toolbar={toolbar}>
      {rec => <FurnitureRecord rec={rec} />}
    </RecordEditorScreen>
  );
}
