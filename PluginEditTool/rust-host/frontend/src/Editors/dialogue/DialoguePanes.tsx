import { useState } from 'react';
import RecordPicker from '../../panels/record/RecordPicker';
import { useFo4SchemaVersion } from '../../core/fo4Schema';
import HelpTip from '../help/HelpTip';
import {
  emotionLabel, isLocalized, lineText, REPLY_FLAGS, textProblem, topicLine, topicTitle, usesStringTable,
  type DialogueActions, type DialogueInfo, type DialogueTopic, type LineRef,
} from './dialogueModel';
import ReadOnlyFieldset from '../ReadOnlyFieldset';
import { useSpellCheck } from '../spellCheck';
import VoiceFiles from './VoiceFiles';
import FragmentCodeForm, { type FragmentFolders, type FragmentSlot, type FragmentWrite } from '../FragmentCodeForm';

interface ChatProps {
  topic: DialogueTopic | null;
  line: LineRef | null;
  labels: Record<string, string>;
  actions: DialogueActions;
  onSelectLine: (ref: LineRef) => void;
}

const conditionsChip = (info: DialogueInfo): string => {
  const count = info.conditions.length;
  if (count === 0) return 'No conditions';
  return `${count} ${count === 1 ? 'condition' : 'conditions'}`;
};

export function DialogueChat({ topic, line, labels, actions, onSelectLine }: ChatProps) {
  const [reply, setReply] = useState('');
  const spellCheck = useSpellCheck();
  const problem = textProblem(reply);

  if (!topic) {
    return (
      <section className="dlg-pane" aria-label="Conversation">
        <p className="dlg-empty">Pick a topic in the Topics tab to see what the player says and how the NPC answers.</p>
      </section>
    );
  }

  const addReply = async () => {
    if (problem || reply.trim() === '') return;
    if (await actions.addReply(topic, reply.trim())) setReply('');
  };

  return (
    <section className="dlg-pane dlg-chat" aria-label="Conversation">
      <div className="dlg-pane-head">
        <h4>{topicTitle(topic)}</h4>
        <HelpTip topicId="dialogue-topic" />
      </div>
      <div className="dlg-bubble dlg-bubble-player">
        <span className="dlg-who">Player</span>
        <span className={topic.name ? undefined : 'dlg-muted'}>{topicLine(topic)}</span>
      </div>
      {topic.infos.length === 0 && (
        <p className="dlg-empty">This topic has no replies yet. Add one below so the NPC has something to say.</p>
      )}
      {topic.infos.length > 0 && (
        <p className="dlg-muted">Click a line to edit it in the Details tab.</p>
      )}
      {topic.infos.map((info, replyIndex) => (
        <div key={info.formKey} className="dlg-reply-card">
          <div className="dlg-reply-head">
            <strong>Reply {replyIndex + 1}</strong>
            <span className={info.conditions.length === 0 ? 'dlg-chip dlg-chip-muted' : 'dlg-chip'}>{conditionsChip(info)}</span>
            {REPLY_FLAGS.filter(flag => (info.flags & flag.bit) !== 0).map(flag => (
              <span key={flag.bit} className="dlg-chip dlg-chip-flag" title={flag.label}>{flag.short}</span>
            ))}
            <HelpTip topicId="dialogue-reply" />
          </div>
          <ol className="dlg-lines" aria-label={`Lines of reply ${replyIndex + 1}`}>
            {info.responses.map((response, index) => (
              <li key={index}>
                <button type="button" className="dlg-line"
                  aria-pressed={line?.info === info.formKey && line.index === index}
                  onClick={() => onSelectLine({ info: info.formKey, index })}>
                  <span className="dlg-who">NPC · line {response.number} · {emotionLabel(response, labels)}</span>
                  <span className={usesStringTable(response) ? 'dlg-muted' : undefined}>{lineText(response)}</span>
                </button>
              </li>
            ))}
          </ol>
        </div>
      ))}
      <ReadOnlyFieldset>
        <form className="dlg-form" onSubmit={e => { e.preventDefault(); void addReply(); }}>
          <div className="dlg-field-head">
            <label htmlFor="dlg-new-reply">New NPC line</label>
            <HelpTip topicId="dialogue-line-text" />
          </div>
          <textarea id="dlg-new-reply" rows={2} spellCheck={spellCheck} value={reply} onChange={e => setReply(e.target.value)} />
          {problem && <p role="alert" className="dlg-problem">{problem}</p>}
          <button type="submit" disabled={reply.trim() === '' || problem !== null}>Add reply</button>
        </form>
      </ReadOnlyFieldset>
    </section>
  );
}

interface DetailsProps {
  info: DialogueInfo | null;
  index: number;
  labels: Record<string, string>;
  actions: DialogueActions;
  active: boolean;
  plugin?: string;
}

export function DialogueDetails({ info, index, labels, actions, active, plugin }: DetailsProps) {
  if (!info || !info.responses[index]) {
    return (
      <aside className="dlg-pane" aria-label="Selected line">
        <p className="dlg-empty">Pick a reply line in the Conversation tab to edit its text, number, emotion and flags.</p>
      </aside>
    );
  }
  const response = info.responses[index];
  return (
    <aside className="dlg-pane dlg-details" aria-label="Selected line">
      <ReadOnlyFieldset>
        <LineForm key={`${info.formKey}:${index}:${response.number}:${response.text ?? ''}:${response.emotion ?? ''}`}
          info={info} index={index} labels={labels} actions={actions} active={active} />
      </ReadOnlyFieldset>
      {plugin && <VoiceFiles plugin={plugin} info={info.formKey} index={index} />}
    </aside>
  );
}

interface LineFormProps {
  info: DialogueInfo;
  index: number;
  labels: Record<string, string>;
  actions: DialogueActions;
  active: boolean;
}

function LineForm({ info, index, labels, actions, active }: LineFormProps) {
  useFo4SchemaVersion();
  const response = info.responses[index];
  const localized = isLocalized(info);
  const [text, setText] = useState(response.text ?? '');
  const spellCheck = useSpellCheck();
  const [number, setNumber] = useState(String(response.number));
  const [pickingEmotion, setPickingEmotion] = useState(false);
  const problem = textProblem(text);
  const parsedNumber = Number(number);
  const numberOk = Number.isInteger(parsedNumber) && parsedNumber >= 1 && parsedNumber <= 255;
  const dirty = text !== (response.text ?? '') || parsedNumber !== response.number;

  const saveLine = () => {
    if (problem || !numberOk) return;
    void actions.saveLine(info, index, { text, number: parsedNumber });
  };

  return (
    <>
      <div className="dlg-pane-head">
        <h4>Line {response.number}</h4>
      </div>
      {localized && (
        <p className="dlg-muted">This reply keeps its text in the string table, so its lines cannot be changed here yet.</p>
      )}
      <div className="dlg-form-grid">
        <div className="dlg-group dlg-span-2">
          <h5>Text</h5>
          <div className="dlg-field-head">
            <label htmlFor="dlg-line-text">Line text</label>
            <HelpTip topicId="dialogue-line-text" />
          </div>
          <textarea id="dlg-line-text" rows={4} spellCheck={spellCheck} value={text} disabled={localized} onChange={e => setText(e.target.value)} />
          {problem && <p role="alert" className="dlg-problem">{problem}</p>}
        </div>

        <div className="dlg-group">
          <h5>Delivery</h5>
          <div className="dlg-field-head">
            <label htmlFor="dlg-line-number">Line number</label>
            <HelpTip topicId="dialogue-line-number" />
          </div>
          <input id="dlg-line-number" type="number" min={1} max={255} value={number} disabled={localized}
            onChange={e => setNumber(e.target.value)} />
          {!numberOk && <p role="alert" className="dlg-problem">Line number must be a whole number from 1 to 255.</p>}
        </div>

        <div className="dlg-group">
          <h5>Emotion</h5>
          <div className="dlg-field-head">
            <span>{emotionLabel(response, labels)}</span>
            <HelpTip topicId="dialogue-emotion" />
          </div>
          <div className="dlg-row">
            <button type="button" disabled={localized} onClick={() => setPickingEmotion(true)}>Pick emotion</button>
            {response.emotion && (
              <button type="button" disabled={localized} onClick={() => void actions.saveLine(info, index, { emotion: null })}>
                Clear emotion
              </button>
            )}
          </div>
        </div>
      </div>
      {pickingEmotion && (
        <RecordPicker title="Emotion" refType="Keyword" refTypes="KYWD"
          onPick={key => { setPickingEmotion(false); void actions.saveLine(info, index, { emotion: key }); }}
          onClose={() => setPickingEmotion(false)} />
      )}

      <fieldset className="dlg-flags">
        <legend>Reply flags</legend>
        <div className="dlg-flag-grid">
          {REPLY_FLAGS.map(flag => (
            <div key={flag.bit} className="dlg-flag">
              <label>
                <input type="checkbox" checked={(info.flags & flag.bit) !== 0}
                  onChange={() => void actions.setFlags(info, info.flags ^ flag.bit)} />
                {' '}{flag.label}
              </label>
              <HelpTip topicId={flag.help} />
            </div>
          ))}
        </div>
      </fieldset>

      <div className="dlg-actions">
        <button type="button" disabled={localized || !dirty || problem !== null || !numberOk} onClick={saveLine}>
          Save line
        </button>
        <RemoveReply key={`${info.formKey}:${index}:${active}`} info={info} actions={actions} />
        <p className="dlg-muted">Removing a reply cannot be undone with Ctrl+Z.</p>
      </div>
    </>
  );
}

function RemoveReply({ info, actions }: { info: DialogueInfo; actions: DialogueActions }) {
  const [armed, setArmed] = useState(false);
  return (
    <button type="button" className="dlg-danger"
      onClick={() => { if (armed) void actions.removeReply(info); else setArmed(true); }}>
      {armed ? 'Click again to remove this reply' : 'Remove reply'}
    </button>
  );
}

const REPLY_FRAGMENT_SLOTS = [
  { id: 'begin', label: 'Begin (when the reply starts)', functionName: 'Fragment_Begin' },
  { id: 'end', label: 'End (when the reply finishes)', functionName: 'Fragment_End' },
] as const;

interface FragmentFormProps {
  info: DialogueInfo;
  actions: DialogueActions | null;
  folders: FragmentFolders;
  onFolders: (folders: FragmentFolders) => void;
}

function DialogueFragmentForm({ info, actions, folders, onFolders }: FragmentFormProps) {
  const slots: FragmentSlot[] = REPLY_FRAGMENT_SLOTS.map(slot => ({
    ...slot, bound: info.fragments.find(f => f.function === slot.functionName),
  }));
  const write = actions
    ? (fragment: FragmentWrite) => actions.setFragmentCode(info, { ...fragment, end: fragment.slot === 'end' })
    : null;
  return (
    <FragmentCodeForm slots={slots} initialSlot="end" defaultScript={`TIF_${info.formKey.split(':')[0]}`} owner="reply"
      placeholder="akSpeaker is the speaking actor, for example: akSpeaker.SetValue(Aggression, 1)" helpTopic="dialogue-fragment"
      folders={folders} onFolders={onFolders} write={write} />
  );
}

interface ScriptsProps {
  info: DialogueInfo | null;
  actions: DialogueActions | null;
  onEditConditions: (info: DialogueInfo) => void;
}

export function DialogueScripts({ info, actions, onEditConditions }: ScriptsProps) {
  const [folders, setFolders] = useState<FragmentFolders>({ outputDir: '', importsDir: '' });
  if (!info) {
    return (
      <section className="dlg-pane" aria-label="Conditions and scripts">
        <p className="dlg-empty">Pick a reply in the Conversation tab first. Conditions and script fragments belong to one reply.</p>
      </section>
    );
  }
  const count = info.conditions.length;
  return (
    <section className="dlg-pane dlg-scripts" aria-label="Conditions and scripts">
      <div className="dlg-pane-head">
        <h4>Conditions</h4>
        <HelpTip topicId="dialogue-conditions" />
      </div>
      <p className="dlg-muted">{count === 0 ? 'Conditions: none' : `Conditions: ${count} set`}</p>
      <div className="dlg-row">
        <ReadOnlyFieldset>
          <button type="button" onClick={() => onEditConditions(info)}>Edit conditions</button>
        </ReadOnlyFieldset>
      </div>
      <div className="dlg-pane-head">
        <h4>Script fragments</h4>
        <HelpTip topicId="dialogue-fragment" />
      </div>
      {info.fragments.length === 0
        ? <p className="dlg-muted">No script fragment is attached to this reply.</p>
        : <ul className="dlg-list">{info.fragments.map(f => <li key={f.index}>{f.script} · {f.function}</li>)}</ul>}
      <DialogueFragmentForm key={info.formKey} info={info} actions={actions} folders={folders} onFolders={setFolders} />
    </section>
  );
}
