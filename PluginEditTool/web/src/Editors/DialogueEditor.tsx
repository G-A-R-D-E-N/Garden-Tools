import { useState, useMemo, useRef } from 'react';
import { ChevronLeft } from 'lucide-react';
import ConditionsEditor from '../panels/record/ConditionsEditor';
import RecordPicker, { type PickedRecord } from '../panels/record/RecordPicker';
import { getBackend } from '../core/backend';
import { errorText } from '../core/errors';
import HelpDrawer from './help/HelpDrawer';
import HelpTip from './help/HelpTip';
import { SCREEN_TOPICS } from './help/helpContent';
import { friendlyError, type FriendlyMessage } from './friendlyErrors';
import { useUndoStack } from './useUndoStack';
import { useSpellCheck } from './spellCheck';
import WritableScope from './WritableScope';
import { useWritableTarget } from './useWritableTarget';
import { EditorTabPanel, EditorTabs, type EditorTab } from './EditorTabs';
import {
  useDialogueActions, parseDialogue, topicTitle, type DialogueData, type DialogueInfo, type LineRef, type DialogueActions,
  REPLY_FLAGS, emotionLabel, lineText, textProblem, topicLine, usesStringTable, type DialogueTopic, isLocalized,
  type DialogueBranch,
} from './dialogue/dialogueModel';
import ReadOnlyFieldset from './ReadOnlyFieldset';
import VoiceFiles from './dialogue/VoiceFiles';
import DialogueExportPanel from './dialogue/DialogueExportPanel';
import FragmentCodeForm, { type FragmentFolders, type FragmentSlot, type FragmentWrite } from './FragmentCodeForm';
import './dialogue/DialogueScreen.css';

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

export const TOPIC_PAGE_SIZE = 50;

const LOOSE_KEY = 'loose';

interface TreeProps {
  dialogue: DialogueData;
  active: boolean;
  selectedTopic: string | null;
  actions: DialogueActions;
  onSelectTopic: (topicKey: string) => void;
  onCreateTopic: (topicKey: string) => void;
}

interface Section {
  key: string;
  branch: DialogueBranch | null;
  topics: DialogueTopic[];
}

interface Entry {
  section: Section;
  topic: DialogueTopic | null;
}

interface Run {
  section: Section;
  entries: Entry[];
}

interface Reveal {
  section: string;
  topic: string | null;
}

const matchesQuery = (topic: DialogueTopic, needle: string): boolean =>
  [topic.editorId, topic.formKey, topicTitle(topic), topic.name ?? '']
    .some(text => text.toLowerCase().includes(needle));

function buildSections(dialogue: DialogueData, needle: string): Section[] {
  const keep = (topic: DialogueTopic) => needle === '' || matchesQuery(topic, needle);
  const branchKeys = new Set(dialogue.branches.map(b => b.formKey));
  const sections: Section[] = dialogue.branches
    .map(branch => ({
      key: branch.formKey,
      branch,
      topics: dialogue.topics.filter(t => t.branch === branch.formKey && keep(t)),
    }))
    .filter(section => needle === '' || section.topics.length > 0);
  const loose = dialogue.topics.filter(t => (!t.branch || !branchKeys.has(t.branch)) && keep(t));
  if (loose.length > 0) sections.push({ key: LOOSE_KEY, branch: null, topics: loose });
  return sections;
}

function paginate(sections: Section[], collapsed: ReadonlySet<string>): Entry[][] {
  const pages: Entry[][] = [[]];
  let slots = 0;
  for (const section of sections) {
    const open = !collapsed.has(section.key);
    if (!open || section.topics.length === 0) {
      pages[pages.length - 1].push({ section, topic: null });
      continue;
    }
    for (const topic of section.topics) {
      if (slots === TOPIC_PAGE_SIZE) {
        pages.push([]);
        slots = 0;
      }
      pages[pages.length - 1].push({ section, topic });
      slots += 1;
    }
  }
  return pages;
}

function pageOf(pages: Entry[][], reveal: Reveal): number {
  const byTopic = reveal.topic === null
    ? -1
    : pages.findIndex(page => page.some(entry => entry.topic?.formKey === reveal.topic));
  if (byTopic >= 0) return byTopic;
  return pages.findIndex(page => page.some(entry => entry.section.key === reveal.section));
}

function groupRuns(entries: Entry[]): Run[] {
  const runs: Run[] = [];
  for (const entry of entries) {
    const last = runs.at(-1);
    if (last && last.section.key === entry.section.key) last.entries.push(entry);
    else runs.push({ section: entry.section, entries: [entry] });
  }
  return runs;
}

const replyWord = (count: number): string => `${count} ${count === 1 ? 'reply' : 'replies'}`;

export function DialogueTree({
  dialogue, active, selectedTopic, actions, onSelectTopic, onCreateTopic,
}: TreeProps) {
  const [adding, setAdding] = useState<'branch' | 'topic' | null>(null);
  const [query, setQuery] = useState('');
  const [page, setPage] = useState(0);
  const [collapsed, setCollapsed] = useState<Set<string>>(() => new Set());
  const [reveal, setReveal] = useState<Reveal | null>(null);
  const selected = dialogue.topics.find(t => t.formKey === selectedTopic) ?? null;
  const needle = query.trim().toLowerCase();
  const sections = useMemo(() => buildSections(dialogue, needle), [dialogue, needle]);
  const pages = useMemo(() => paginate(sections, collapsed), [sections, collapsed]);
  const revealed = reveal === null ? -1 : pageOf(pages, reveal);
  const current = Math.min(revealed >= 0 ? revealed : page, pages.length - 1);
  const runs = groupRuns(pages[current] ?? []);
  const topicCount = sections.reduce((count, section) => count + section.topics.length, 0);
  const toggle = (kind: 'branch' | 'topic') => setAdding(prev => (prev === kind ? null : kind));
  const toggleSection = (key: string) => setCollapsed(prev => {
    const next = new Set(prev);
    if (next.has(key)) next.delete(key);
    else next.add(key);
    return next;
  });
  const revealAfterCreate = (section: string, topic: string | null) => {
    setQuery('');
    setCollapsed(prev => {
      if (!prev.has(section)) return prev;
      const next = new Set(prev);
      next.delete(section);
      return next;
    });
    setReveal({ section, topic });
  };
  const branchCreated = (formKey: string | null) => {
    setAdding(null);
    if (formKey) revealAfterCreate(formKey, null);
  };
  const topicCreated = (formKey: string | null, section: string) => {
    setAdding(null);
    if (formKey) onCreateTopic(formKey);
    revealAfterCreate(section, formKey);
  };
  const startName = (branch: DialogueBranch) => {
    const start = dialogue.topics.find(t => t.formKey === branch.topic);
    return start ? topicTitle(start) : 'none yet';
  };

  const topicRow = (topic: DialogueTopic, branch: DialogueBranch | null) => (
    <li key={topic.formKey}>
      <button type="button" className="dlg-topic" aria-pressed={topic.formKey === selectedTopic}
        onClick={() => onSelectTopic(topic.formKey)}>
        <span className="dlg-topic-title">
          {topicTitle(topic)}
          {branch?.topic === topic.formKey && <span className="dlg-chip">Start topic</span>}
        </span>
        <span className="dlg-muted">{topic.editorId} {'\u00B7'} {replyWord(topic.infos.length)}</span>
      </button>
    </li>
  );

  return (
    <nav className="dlg-pane dlg-topics" aria-label="Branches and topics">
      <div className="dlg-pane-head">
        <h4>Topics</h4>
        <HelpTip topicId="dialogue-branch" />
      </div>
      <div className="dlg-toolbar">
        <input type="search" aria-label="Search topics" placeholder="Search by editor ID, form key or name"
          value={query} onChange={e => { setQuery(e.target.value); setReveal(null); setPage(0); }} />
        <button type="button" onClick={() => toggle('branch')}>New branch</button>
        <button type="button" onClick={() => toggle('topic')}>New topic</button>
      </div>
      {adding === 'branch' && (
        <ReadOnlyFieldset><BranchForm actions={actions} onCreated={branchCreated} /></ReadOnlyFieldset>
      )}
      {adding === 'topic' && (
        <ReadOnlyFieldset>
          <TopicForm branches={dialogue.branches} actions={actions} onCreated={topicCreated} />
        </ReadOnlyFieldset>
      )}
      {dialogue.branches.length === 0 && dialogue.topics.length === 0 && (
        <p className="dlg-empty">This quest has no dialogue yet. Start with a branch, then add a topic to it.</p>
      )}
      {needle !== '' && topicCount === 0 && <p className="dlg-empty">No topic matches "{query.trim()}".</p>}
      {topicCount > 0 && (
        <div className="dlg-pager">
          <span className="dlg-muted">{topicCount} {topicCount === 1 ? 'topic' : 'topics'}</span>
          {pages.length > 1 && (
            <>
              <button type="button" disabled={current === 0}
                onClick={() => { setReveal(null); setPage(current - 1); }}>Previous</button>
              <span className="dlg-muted">Page {current + 1} of {pages.length}</span>
              <button type="button" disabled={current >= pages.length - 1}
                onClick={() => { setReveal(null); setPage(current + 1); }}>Next</button>
            </>
          )}
        </div>
      )}
      {active && runs.map(run => {
        const { section } = run;
        const { branch } = section;
        const open = !collapsed.has(section.key);
        return (
          <div key={section.key} className="dlg-branch">
            <button type="button" className="dlg-group-head" aria-expanded={open}
              onClick={() => toggleSection(section.key)}>
              <span>{branch ? (branch.editorId || branch.formKey) : 'Topics without a branch'}</span>
              <span className="dlg-chip">{section.topics.length}</span>
            </button>
            {open && branch && (
              <div className="dlg-group-body">
                <p className="dlg-muted">Start topic: {startName(branch)}</p>
                <ReadOnlyFieldset>
                  <button type="button" disabled={!selected}
                    onClick={() => { if (selected) void actions.setBranchStart(branch, selected); }}>
                    Make the selected topic the start
                  </button>
                </ReadOnlyFieldset>
                {!selected && <p className="dlg-muted">Pick a topic to make it the start of this branch.</p>}
              </div>
            )}
            {open && section.topics.length === 0 && <p className="dlg-muted">No topics in this branch yet.</p>}
            {open && section.topics.length > 0 && (
              <ul className="dlg-list">
                {run.entries.flatMap(entry => (entry.topic ? [topicRow(entry.topic, branch)] : []))}
              </ul>
            )}
          </div>
        );
      })}
    </nav>
  );
}

function BranchForm({ actions, onCreated }: { actions: DialogueActions; onCreated: (formKey: string | null) => void }) {
  const [editorId, setEditorId] = useState('');
  const problem = textProblem(editorId);
  const submit = async () => {
    if (problem || editorId.trim() === '') return;
    const made = await actions.createBranch(editorId.trim());
    if (made.ok) onCreated(made.formKey);
  };
  return (
    <form className="dlg-form" onSubmit={e => { e.preventDefault(); void submit(); }}>
      <div className="dlg-field-head">
        <label htmlFor="dlg-branch-id">Editor ID</label>
        <HelpTip topicId="dialogue-editor-id" />
      </div>
      <input id="dlg-branch-id" value={editorId} onChange={e => setEditorId(e.target.value)} />
      {problem && <p role="alert" className="dlg-problem">{problem}</p>}
      <button type="submit" disabled={problem !== null || editorId.trim() === ''}>Create branch</button>
    </form>
  );
}

function TopicForm({ branches, actions, onCreated }: {
  branches: DialogueBranch[];
  actions: DialogueActions;
  onCreated: (formKey: string | null, section: string) => void;
}) {
  const [editorId, setEditorId] = useState('');
  const [name, setName] = useState('');
  const spellCheck = useSpellCheck();
  const [priority, setPriority] = useState('50');
  const [branch, setBranch] = useState('');
  const priorityValue = Number(priority);
  const priorityOk = priority.trim() !== '' && Number.isFinite(priorityValue);
  const problem = textProblem(name) ?? textProblem(editorId);
  const ready = problem === null && name.trim() !== '' && priorityOk;
  const submit = async () => {
    if (!ready) return;
    const made = await actions.createTopic({ editorId: editorId.trim(), name: name.trim(), priority: priorityValue, branch: branch || null });
    if (made.ok) onCreated(made.formKey, branch || LOOSE_KEY);
  };
  return (
    <form className="dlg-form" onSubmit={e => { e.preventDefault(); void submit(); }}>
      <div className="dlg-field-head">
        <label htmlFor="dlg-topic-name">Player line</label>
        <HelpTip topicId="dialogue-topic" />
      </div>
      <input id="dlg-topic-name" spellCheck={spellCheck} value={name} onChange={e => setName(e.target.value)} />
      <div className="dlg-field-head">
        <label htmlFor="dlg-topic-id">Editor ID</label>
        <HelpTip topicId="dialogue-editor-id" />
      </div>
      <input id="dlg-topic-id" value={editorId} onChange={e => setEditorId(e.target.value)} />
      <div className="dlg-field-head">
        <label htmlFor="dlg-topic-priority">Priority</label>
        <HelpTip topicId="dialogue-priority" />
      </div>
      <input id="dlg-topic-priority" type="number" value={priority} onChange={e => setPriority(e.target.value)} />
      <div className="dlg-field-head">
        <label htmlFor="dlg-topic-branch">Branch</label>
        <HelpTip topicId="dialogue-branch" />
      </div>
      <select id="dlg-topic-branch" value={branch} onChange={e => setBranch(e.target.value)}>
        <option value="">No branch</option>
        {branches.map(b => <option key={b.formKey} value={b.formKey}>{b.editorId || b.formKey}</option>)}
      </select>
      {problem && <p role="alert" className="dlg-problem">{problem}</p>}
      <button type="submit" disabled={!ready}>Create topic</button>
    </form>
  );
}

const CONDITIONS_PATH = 'Conditions';

type DialogueTab = 'conversation' | 'topics' | 'details' | 'scripts' | 'export';

export default function DialogueEditor({ onBack }: { onBack: () => void }) {
  const backend = getBackend();
  const [helpOpen, setHelpOpen] = useState(false);
  const [quest, setQuest] = useState<PickedRecord | null>(null);
  const activeQuest = useRef<PickedRecord | null>(null);
  const request = useRef(0);
  const [loadedQuest, setLoadedQuest] = useState<PickedRecord | null>(null);
  const [pickingQuest, setPickingQuest] = useState(false);
  const [dialogue, setDialogue] = useState<DialogueData | null>(null);
  const [loading, setLoading] = useState(false);
  const [labels, setLabels] = useState<Record<string, string>>({});
  const [error, setError] = useState<FriendlyMessage | null>(null);
  const [topicKey, setTopicKey] = useState<string | null>(null);
  const [line, setLine] = useState<LineRef | null>(null);
  const [tab, setTab] = useState<DialogueTab>('topics');
  const [conditionsFor, setConditionsFor] = useState<{ info: DialogueInfo; before: string } | null>(null);
  const { push, reset, onKeyDown, scopeRef } = useUndoStack();
  const { readOnly } = useWritableTarget(quest?.plugin ?? '');

  const fail = (e: unknown) => setError(friendlyError(errorText(e)));

  const refresh = async (picked: PickedRecord) => {
    if (!backend || activeQuest.current !== picked) return;
    const generation = ++request.current;
    try {
      const data = parseDialogue(await backend.GetDialogue(picked.plugin, picked.formKey));
      if (activeQuest.current !== picked || request.current !== generation) return;
      setDialogue(data);
      setLoadedQuest(picked);
      const emotions = [...new Set(data.topics.flatMap(t => t.infos.flatMap(i =>
        i.responses.flatMap(r => (r.emotion ? [r.emotion] : [])))))];
      if (emotions.length > 0) {
        const got: Record<string, string> = JSON.parse(await backend.ResolveFormKeyLabels(emotions.join(',')));
        if (activeQuest.current === picked && request.current === generation) setLabels(prev => ({ ...prev, ...got }));
      }
    } catch (e) {
      if (activeQuest.current === picked && request.current === generation) fail(e);
    }
  };

  const write = async (call: () => Promise<unknown>): Promise<boolean> => {
    if (!quest || activeQuest.current !== quest || loadedQuest !== quest) return false;
    setError(null);
    try {
      await call();
    } catch (e) {
      if (activeQuest.current === quest) fail(e);
      return false;
    }
    if (activeQuest.current !== quest) return false;
    if (quest) await refresh(quest);
    return activeQuest.current === quest;
  };

  const pickQuest = async (picked: PickedRecord) => {
    activeQuest.current = picked;
    request.current++;
    setPickingQuest(false);
    setError(null);
    reset();
    setQuest(picked);
    setTopicKey(null);
    setLine(null);
    setTab('topics');
    setDialogue(null);
    setLoadedQuest(null);
    setLoading(true);
    await refresh(picked);
    if (activeQuest.current === picked) setLoading(false);
  };

  const openConditions = async (info: DialogueInfo) => {
    if (!backend || !quest) return;
    try {
      const before = await backend.GetConditionsAt(quest.plugin, info.formKey, CONDITIONS_PATH);
      setConditionsFor({ info, before });
    } catch (e) {
      fail(e);
    }
  };

  const conditionsSaved = async () => {
    if (!backend || !quest || !conditionsFor) return;
    const { info, before } = conditionsFor;
    const plugin = quest.plugin;
    setConditionsFor(null);
    const restore = (raw: string) => () => {
      void write(() => backend.SetConditionsAt(plugin, info.formKey, CONDITIONS_PATH, raw));
    };
    try {
      const after = await backend.GetConditionsAt(plugin, info.formKey, CONDITIONS_PATH);
      if (after !== before) push({ label: 'Change reply conditions', undo: restore(before), redo: restore(after) });
    } catch (e) {
      fail(e);
    }
    await refresh(quest);
  };

  const openTab = (next: DialogueTab) => {
    setTab(next);
    document.getElementById(`dlg-tab-${next}`)?.focus();
  };

  const actions = useDialogueActions(backend, loadedQuest === quest ? quest?.plugin : undefined,
    loadedQuest === quest ? quest?.formKey : undefined, write, push);
  const topic = dialogue?.topics.find(t => t.formKey === topicKey) ?? null;
  const info = topic && line ? (topic.infos.find(i => i.formKey === line.info) ?? null) : null;
  const branch = topic ? dialogue?.branches.find(b => b.formKey === topic.branch) : undefined;
  const replyNumber = topic && info ? topic.infos.indexOf(info) + 1 : 0;
  const crumbs = quest && dialogue ? [
    quest.formKey,
    ...(topic ? [branch ? (branch.editorId || branch.formKey) : 'No branch', topicTitle(topic)] : []),
    ...(replyNumber > 0 ? [`Reply ${replyNumber}`] : []),
  ] : [];
  const tabs: EditorTab[] = [
    { id: 'conversation', label: 'Conversation', count: topic ? topic.infos.length : undefined },
    { id: 'topics', label: 'Topics', count: dialogue?.topics.length },
    { id: 'details', label: 'Details' },
    { id: 'scripts', label: 'Conditions & scripts' },
    { id: 'export', label: 'Export & voice' },
  ];

  return (
    <section ref={scopeRef} tabIndex={-1} className="editor-screen" aria-labelledby="dialogue-editor-title"
      onKeyDown={readOnly ? undefined : onKeyDown}>
      <div className="editor-screen-body dlg-body">
        <header className="editor-screen-header">
          <button type="button" className="sidebar-action-btn" onClick={onBack}><ChevronLeft size={14} /> Back</button>
          <h3 id="dialogue-editor-title">Dialogue</h3>
          <button type="button" className="sidebar-action-btn" aria-expanded={helpOpen}
            onClick={() => setHelpOpen(open => !open)}>Help</button>
        </header>
        <p className="editor-purpose">
          Dialogue is what characters say. Pick a quest, then a topic, to see the conversation and edit each NPC line.
        </p>
        <div className="dlg-row">
          <span>Quest: {quest?.formKey ?? 'none picked yet'}</span>
          <HelpTip topicId="dialogue-quest" />
          <button type="button" onClick={() => setPickingQuest(true)}>{quest ? 'Change quest' : 'Pick a quest'}</button>
        </div>
        {error && (
          <div role="alert" className="dlg-problem">
            <p>{error.text}</p>
            {error.details && <details><summary>Details</summary><code>{error.details}</code></details>}
          </div>
        )}
        {!backend && <div className="editor-empty">The backend is not connected, so dialogue cannot be read.</div>}
        {backend && !quest && (
          <div className="editor-empty">Pick a quest to see its dialogue. Each quest owns its own branches, topics and replies.</div>
        )}
        {quest && loading && <div className="editor-empty">Reading the quest's dialogue.</div>}
        {quest && dialogue && actions && (
          <WritableScope plugin={quest.plugin} formKey={quest.formKey} showCopy={false}>
            <div className="dlg-workspace">
              <nav className="dlg-crumbs" aria-label="Location">{crumbs.join(' › ')}</nav>
              <EditorTabs tabs={tabs} active={tab} onChange={id => setTab(id as DialogueTab)}
                ariaLabel="Dialogue sections" idPrefix="dlg" />
              <div className="dlg-tab-scroll">
                <EditorTabPanel id="conversation" idPrefix="dlg" active={tab === 'conversation'}>
                  <DialogueChat topic={topic} line={line} labels={labels} actions={actions}
                    onSelectLine={ref => { setLine(ref); openTab('details'); }} />
                </EditorTabPanel>
                <EditorTabPanel id="topics" idPrefix="dlg" active={tab === 'topics'}>
                  <DialogueTree dialogue={dialogue} active={tab === 'topics'} selectedTopic={topicKey} actions={actions}
                    onSelectTopic={key => { setTopicKey(key); setLine(null); openTab('conversation'); }}
                    onCreateTopic={key => { setTopicKey(key); setLine(null); }} />
                </EditorTabPanel>
                <EditorTabPanel id="details" idPrefix="dlg" active={tab === 'details'}>
                  <DialogueDetails info={info} index={line?.index ?? 0} labels={labels} actions={actions}
                    active={tab === 'details'} plugin={quest.plugin} />
                </EditorTabPanel>
                <EditorTabPanel id="scripts" idPrefix="dlg" active={tab === 'scripts'}>
                  <DialogueScripts info={info} actions={actions} onEditConditions={target => void openConditions(target)} />
                </EditorTabPanel>
                <EditorTabPanel id="export" idPrefix="dlg" active={tab === 'export'}>
                  <DialogueExportPanel plugin={quest.plugin} questFormKey={quest.formKey} onImported={() => void refresh(quest)} />
                </EditorTabPanel>
              </div>
            </div>
          </WritableScope>
        )}
        {pickingQuest && (
          <RecordPicker title="Quest" refType="Quest" refTypes="QUST"
            onPick={(formKey, plugin) => void pickQuest({ formKey, plugin })} onClose={() => setPickingQuest(false)} />
        )}
        {conditionsFor && quest && (
          <ConditionsEditor plugin={quest.plugin} record={conditionsFor.info.formKey} path={CONDITIONS_PATH}
            label="Reply conditions" onClose={() => setConditionsFor(null)} onSaved={() => void conditionsSaved()} />
        )}
      </div>
      {helpOpen && <HelpDrawer topicIds={SCREEN_TOPICS.dialogue} onClose={() => setHelpOpen(false)} />}
    </section>
  );
}
