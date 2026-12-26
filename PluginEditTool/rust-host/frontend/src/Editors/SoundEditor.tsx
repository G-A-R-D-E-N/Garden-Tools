import { useState, type ReactNode } from 'react';
import ConditionsEditor from '../panels/record/ConditionsEditor';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import CountedRows from './record/CountedRows';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';
import { useReadOnly } from './readOnlyContext';
import AudioCheck from './sound/AudioCheck';
import { FILE_BASES, SOUND_LAYOUTS, SOUND_NAMES, SOUND_TYPES, type SoundType } from './sound/soundData';
import { inspectSound, type SoundInspector } from './sound/soundFormat';

function SoundRecord({ rec, type, inspect }: { rec: PickedRecord; type: SoundType; inspect: SoundInspector }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const readOnly = useReadOnly();
  const [conditions, setConditions] = useState(false);
  const layout = SOUND_LAYOUTS[type];
  const fileBases = FILE_BASES[type] ?? [];
  const names = (editor.snap?.fields ?? [])
    .filter(f => fileBases.includes(f.base) && f.value.trim() !== '')
    .map(f => f.value.trim());
  const extra: Record<string, ReactNode> = {};
  if (fileBases.length > 0) extra.files = <AudioCheck names={[...new Set(names)]} inspect={inspect} />;
  if (type === 'MUST' && editor.snap) {
    extra.general = (
      <p><button type="button" className="sidebar-action-btn" disabled={readOnly} onClick={() => setConditions(true)}>Conditions</button></p>
    );
    extra.cues = <CountedRows editor={editor} list="CuePoints" subrecord="FNAM" seeded={false} noun="Cue point"
      columns={[{ base: 'CuePoint', label: 'Seconds' }]} />;
  }
  return (
    <>
      <RecordForm editor={editor} sections={layout.sections} hints={layout.hints} extra={extra} idPrefix={`sound-${type}`} />
      {conditions && (
        <ConditionsEditor plugin={rec.plugin} record={rec.formKey} path="Conditions" label={editor.snap?.editorId || rec.formKey}
          onClose={() => { setConditions(false); void editor.reload(); }} />
      )}
    </>
  );
}

export default function SoundEditor({ onBack, inspect = inspectSound }: { onBack: () => void; inspect?: SoundInspector }) {
  const [type, setType] = useState<SoundType>('SNDR');
  const [record, setRecord] = useState<PickedRecord | null>(null);
  const noun = SOUND_NAMES[type].toLowerCase();
  const toolbar = (
    <div className="rec-newbar">
      <label>Kind{' '}
        <select aria-label="Record kind" value={type} onChange={e => { setType(e.target.value as SoundType); setRecord(null); }}>
          {SOUND_TYPES.map(t => <option key={t} value={t}>{SOUND_NAMES[t]}</option>)}
        </select>
      </label>
      <NewRecordBar key={type} type={type} noun={noun} onCreated={setRecord} />
    </div>
  );
  return (
    <RecordEditorScreen id="sound-editor" title="Sounds and music" noun={noun} refTypes={type}
      purpose="Choose a sound descriptor, sound marker, music type or music track, then edit how it plays and check the audio files it uses."
      helpTopics={SCREEN_TOPICS.sound} onBack={onBack} record={record} onRecord={setRecord} toolbar={toolbar}>
      {rec => <SoundRecord rec={rec} type={type} inspect={inspect} />}
    </RecordEditorScreen>
  );
}
