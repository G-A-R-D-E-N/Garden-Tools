import { useState, type CSSProperties, type ReactNode } from 'react';
import type { PickedRecord } from '../panels/record/RecordPicker';
import { SCREEN_TOPICS } from './help/helpContent';
import CountedRows from './record/CountedRows';
import NewRecordBar from './record/NewRecordBar';
import RecordEditorScreen from './record/RecordEditorScreen';
import RecordForm from './record/RecordForm';
import { fieldOf, type Snapshot } from './record/recordModel';
import { useRecordEditor } from './record/useRecordEditor';
import { ITEM_REFS, OBJECT_LAYOUTS, OBJECT_NAMES, OBJECT_TYPES, lightLook, type ObjectType } from './objects/objectData';
import PerkFragmentsPanel from './objects/PerkFragments';

function LightPreview({ snap }: { snap: Snapshot }) {
  const value = (base: string) => fieldOf(snap, base)?.value ?? '';
  const look = lightLook(value('ColorRed'), value('ColorGreen'), value('ColorBlue'), value('Radius'), value('Flags'), value('FlickerPeriod'));
  const style = {
    '--light-colour': look.colour,
    animationDuration: look.motion === 'steady' ? undefined : `${look.period}s`,
  } as CSSProperties;
  const motion = look.motion === 'pulse' ? 'Pulses' : look.motion === 'flicker' ? 'Flickers' : 'Steady';
  return (
    <div className="obj-light" role="group" aria-label="Light preview">
      <div className={`obj-light-glow obj-light-${look.motion}`} style={style} />
      <span className="rec-muted">{motion}, {look.colour}, reaches {look.radius} units.</span>
    </div>
  );
}

function ObjectRecord({ rec, type }: { rec: PickedRecord; type: ObjectType }) {
  const editor = useRecordEditor(rec.plugin, rec.formKey);
  const layout = OBJECT_LAYOUTS[type];
  const extra: Record<string, ReactNode> = {};
  if (editor.snap && type === 'CONT') {
    extra.items = <CountedRows editor={editor} list="Items" subrecord="COCT" seeded={false} noun="Item"
      columns={[{ base: 'ItemObject', label: 'Item', hint: { refTypes: ITEM_REFS } }, { base: 'ItemCount', label: 'Count' }]} />;
  } else if (editor.snap && type === 'MISC') {
    extra.components = <CountedRows editor={editor} list="Components" subrecord="CVPA" seeded={false} noun="Component"
      columns={[{ base: 'ComponentObject', label: 'Component', hint: { refTypes: 'CMPO' } }, { base: 'ComponentCount', label: 'Count' }]} />;
  } else if (editor.snap && type === 'ALCH') {
    extra.effects = <CountedRows editor={editor} list="Effects" subrecord="EFID" seeded={false} noun="Effect"
      columns={[
        { base: 'EffectBaseEffect', label: 'Magic effect' }, { base: 'EffectMagnitude', label: 'Magnitude' },
        { base: 'EffectArea', label: 'Area' }, { base: 'EffectDuration', label: 'Duration' },
      ]} />;
  } else if (editor.snap && type === 'LIGH') {
    extra.light = <LightPreview snap={editor.snap} />;
  } else if (editor.snap && type === 'PERK') {
    extra.fragments = <PerkFragmentsPanel editor={editor} />;
  }
  return <RecordForm editor={editor} sections={layout.sections} hints={layout.hints} extra={extra} idPrefix={`object-${type}`} />;
}

export default function ObjectsEditor({ onBack }: { onBack: () => void }) {
  const [type, setType] = useState<ObjectType>('ACTI');
  const [record, setRecord] = useState<PickedRecord | null>(null);
  const noun = OBJECT_NAMES[type].toLowerCase();
  const toolbar = (
    <div className="rec-newbar">
      <label>Kind{' '}
        <select aria-label="Record kind" value={type} onChange={e => { setType(e.target.value as ObjectType); setRecord(null); }}>
          {OBJECT_TYPES.map(t => <option key={t} value={t}>{OBJECT_NAMES[t]}</option>)}
        </select>
      </label>
      <NewRecordBar key={type} type={type} noun={noun} onCreated={setRecord} />
    </div>
  );
  return (
    <RecordEditorScreen id="objects-editor" title="Base objects" noun={noun} refTypes={type}
      purpose={OBJECT_LAYOUTS[type].purpose}
      helpTopics={SCREEN_TOPICS.objects} onBack={onBack} record={record} onRecord={setRecord} toolbar={toolbar}>
      {rec => <ObjectRecord rec={rec} type={type} />}
    </RecordEditorScreen>
  );
}
