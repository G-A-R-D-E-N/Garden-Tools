import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import { RACE_HINTS, RACE_SECTIONS } from './race/raceData';
import CountedRows from './record/CountedRows';
import RecordEditorScreen from './record/RecordEditorScreen';
import NewRecordBar from './record/NewRecordBar';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';
import TintLayers from './race/TintLayers';
import { useState } from 'react';

function RaceRecord({ rec }: { rec: PickedRecord }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const extra = {
    effects: <CountedRows editor={editor} list="Spells" subrecord="SPCT" seeded={false} group noun="Actor effect"
      columns={[{ base: 'ActorEffects', label: 'Spell' }]} />,
    tints: <TintLayers editor={editor} />,
  };
  return <RecordForm editor={editor} sections={RACE_SECTIONS} hints={RACE_HINTS} extra={extra} idPrefix="race" />;
}

export default function RaceEditor({ onBack }: { onBack: () => void }) {
  const [record, setRecord] = useState<PickedRecord | null>(null);
  return (
    <RecordEditorScreen id="race-editor" title="Races" noun="race" refTypes="RACE"
      purpose="Choose a race, then edit its skeleton, body, head parts, skin tints, movement and attacks. A race is shared by many characters, so keep changes in your own plugin."
      helpTopics={SCREEN_TOPICS.race} onBack={onBack} record={record} onRecord={setRecord}
      toolbar={<NewRecordBar type="RACE" noun="race" onCreated={setRecord} />}>
      {rec => <RaceRecord rec={rec} />}
    </RecordEditorScreen>
  );
}
