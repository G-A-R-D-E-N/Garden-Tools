import { useState, type ReactNode } from 'react';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import { ENV_LAYOUTS, ENV_NAMES, ENV_TYPES, type EnvType } from './environment/environmentData';
import CurveEditor from './environment/CurveEditor';
import { SunAndMoons, WeatherList } from './environment/ClimatePanels';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { useRecordEditor } from './record/useRecordEditor';

function EnvironmentRecord({ rec, type }: { rec: PickedRecord; type: EnvType }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const layout = ENV_LAYOUTS[type];
  let extra: Record<string, ReactNode> = {};
  if (editor.snap && type === 'IMAD') extra = { curves: <CurveEditor editor={editor} /> };
  if (editor.snap && type === 'CLMT') {
    extra = { weathers: <WeatherList editor={editor} />, sun: <SunAndMoons editor={editor} hints={layout.hints} /> };
  }
  return <RecordForm editor={editor} sections={layout.sections} hints={layout.hints} idPrefix={`env-${type}`} extra={extra} />;
}

export default function EnvironmentEditor({ onBack }: { onBack: () => void }) {
  const [type, setType] = useState<EnvType>('WATR');
  const [record, setRecord] = useState<PickedRecord | null>(null);
  const noun = ENV_NAMES[type].toLowerCase();
  const toolbar = (
    <div className="rec-newbar">
      <label>Kind{' '}
        <select aria-label="Record kind" value={type} onChange={e => { setType(e.target.value as EnvType); setRecord(null); }}>
          {ENV_TYPES.map(t => <option key={t} value={t}>{ENV_NAMES[t]}</option>)}
        </select>
      </label>
      <NewRecordBar key={type} type={type} noun={noun} onCreated={setRecord} />
    </div>
  );
  return (
    <RecordEditorScreen id="env-editor" title="Water, image spaces and climate" noun={noun} refTypes={type}
      purpose="Choose a water, image space, image space modifier, lighting template or climate, then edit its colours, weathers and values."
      helpTopics={SCREEN_TOPICS.environment} onBack={onBack} record={record} onRecord={setRecord} toolbar={toolbar}>
      {rec => <EnvironmentRecord rec={rec} type={type} />}
    </RecordEditorScreen>
  );
}
