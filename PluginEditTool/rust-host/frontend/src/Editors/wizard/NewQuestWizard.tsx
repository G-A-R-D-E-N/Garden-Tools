import { useEffect, useState } from 'react';
import { ChevronLeft } from 'lucide-react';
import RecordPicker, { type PickedRecord } from '../../panels/record/RecordPicker';
import { getBackend, type ActivePlugin } from '../../core/backend';
import { errorText } from '../../core/errors';
import { friendlyError, type FriendlyMessage } from '../friendlyErrors';
import HelpDrawer from '../help/HelpDrawer';
import HelpTip from '../help/HelpTip';
import { SCREEN_TOPICS } from '../help/helpContent';
import { ErrorNote } from '../quest/QuestWorkspace';
import {
  buildCreateCalls, deleteMadeRecords, describeSceneAndDialogue, isLinked, madeRecordKeys, questNameError,
  QUEST_TEMPLATES, runQuestCalls, type Answers, type FormKeys, type PluginQuestion, type QuestRun,
  type QuestTemplate, type RecordQuestion, type WizardStep,
} from './wizardDomain';
import './NewQuestWizard.css';

const PLUGIN_QUESTION: PluginQuestion = {
  id: 'plugin', kind: 'plugin', label: 'Which plugin should the quest go in?', help: 'wizard-plugin',
};
const LOCALIZED_REASON = 'This plugin keeps its text in string files (it is localized). The wizard cannot write dialogue text into a localized plugin yet, so templates with dialogue or scenes (Talk to someone, Escort, Choice with two endings) are unavailable here. Fetch an item and Kill a target also write journal and objective text, which the wizard cannot write into a localized plugin yet, so they are unavailable too. Choose a plugin that is not localized to use the wizard.';

function rollbackNote(made: number, outcome: Awaited<ReturnType<typeof deleteMadeRecords>>): FriendlyMessage {
  if (outcome.remaining.length === 0) {
    return { text: `Deleted ${made} record${made === 1 ? '' : 's'} from the half-made quest. You can create the quest again.` };
  }
  const failure = friendlyError(outcome.error ?? '');
  return {
    ...failure,
    text: `Deleted ${made - outcome.remaining.length} of ${made} records. The rest could not be deleted: ${failure.text} Try the delete again, or remove the rest by hand.`,
  };
}

function useQuestCreation(backend: ReturnType<typeof getBackend>, onCreated: (quest: PickedRecord) => void) {
  const [plugins, setPlugins] = useState<ActivePlugin[]>([]);
  const [busy, setBusy] = useState(false);
  const [madeKey, setMadeKey] = useState<string | null>(null);
  const [rollback, setRollback] = useState<string[] | null>(null);
  const [error, setError] = useState<FriendlyMessage | null>(() => (backend ? null : { text: 'No backend bridge.' }));

  useEffect(() => {
    if (!backend) return;
    let live = true;
    (async () => {
      try {
        const list = JSON.parse(await backend.GetActivePlugins()) as ActivePlugin[];
        if (live) setPlugins(list.filter(plugin => plugin.Editable));
      } catch (e) {
        if (live) setError(friendlyError(errorText(e)));
      }
    })();
    return () => { live = false; };
  }, [backend]);

  const reset = () => {
    setError(null);
    setMadeKey(null);
    setRollback(null);
  };

  const deleteHalfMade = async (plugin: string) => {
    if (!backend || rollback === null) return;
    setBusy(true);
    const outcome = await deleteMadeRecords(backend, plugin, rollback);
    setBusy(false);
    setMadeKey(prev => (prev !== null && outcome.remaining.includes(prev) ? prev : null));
    setRollback(outcome.remaining.length > 0 ? outcome.remaining : null);
    setError(rollbackNote(rollback.length, outcome));
  };

  const create = async ({ template, answers, formKeys, localized }: {
    template: QuestTemplate; answers: Answers; formKeys: FormKeys; localized: boolean;
  }) => {
    if (!backend || localized) return;
    setBusy(true);
    setError(null);
    setMadeKey(null);
    setRollback(null);
    const run: QuestRun = { formKey: null, made: new Map() };
    try {
      await runQuestCalls(backend, buildCreateCalls(template, answers, formKeys), run);
    } catch (e) {
      const failure = friendlyError(errorText(e));
      setError(run.formKey
        ? { ...failure, text: `${failure.text} Part of the quest was made. Open it to see what is there, or delete the half-made quest.` }
        : failure);
      setMadeKey(run.formKey);
      setRollback(run.formKey ? madeRecordKeys(run) : null);
      setBusy(false);
      return;
    }
    const formKey = run.formKey ?? '';
    try {
      await backend.CreateSeqFile(answers.plugin, '');
    } catch (e) {
      const failure = friendlyError(errorText(e));
      setError({
        ...failure,
        text: `The quest was made, but its SEQ file was not written. ${failure.text} Create it from the record menu (Create SEQ file) before testing.`,
      });
      setMadeKey(formKey);
      setBusy(false);
      return;
    }
    setBusy(false);
    onCreated({ formKey, plugin: answers.plugin });
  };

  return { plugins, busy, madeKey, rollback, error, setError, reset, deleteHalfMade, create };
}

const isAnswered = (answers: Answers, id: string) => (answers[id] ?? '').trim() !== '';

function TemplateCards({ localized, onChoose }: { localized: boolean; onChoose: (template: QuestTemplate) => void }) {
  return (
    <>
      {localized && <p className="editor-purpose" role="note">{LOCALIZED_REASON}</p>}
      <div className="editors-cards">
        {QUEST_TEMPLATES.map(item => (
          <button key={item.id} type="button" className="editors-card" disabled={localized}
            onClick={() => onChoose(item)}>
            <span className="editors-card-title">{item.title}</span>
            <span className="editors-card-text">{item.summary}</span>
          </button>
        ))}
      </div>
    </>
  );
}

function QuestionStep({ current, count, answers, plugins, localized, onAnswer, onPick, onPrevious, onNext }: {
  current: WizardStep;
  count: string;
  answers: Answers;
  plugins: ActivePlugin[];
  localized: boolean;
  onAnswer: (id: string, value: string) => void;
  onPick: (question: RecordQuestion) => void;
  onPrevious: () => void;
  onNext: () => void;
}) {
  const problem = current.id === 'name' ? questNameError(answers.name ?? '') : null;
  return (
    <div className="wizard-body">
      <p className="wizard-count">{count}</p>
      <p className="wizard-question">{current.label} <HelpTip topicId={current.help} /></p>
      {current.kind === 'text' && (
        <input className="wizard-input" aria-label={current.label} placeholder={current.placeholder}
          value={answers[current.id] ?? ''} onChange={e => onAnswer(current.id, e.target.value)} />
      )}
      {current.kind === 'plugin' && (
        <select aria-label={current.label} value={answers[current.id] ?? ''}
          onChange={e => onAnswer(current.id, e.target.value)}>
          <option value="">Choose a plugin</option>
          {plugins.map(plugin => <option key={plugin.Name} value={plugin.Name}>{plugin.Name}</option>)}
        </select>
      )}
      {current.kind === 'plugin' && localized && <p className="editor-purpose" role="note">{LOCALIZED_REASON}</p>}
      {current.kind === 'record' && (
        <div className="wizard-answer-row">
          <span>{answers[current.id] || 'Nothing chosen yet.'}</span>
          <button type="button" className="sidebar-action-btn" onClick={() => onPick(current)}>
            {answers[current.id] ? 'Change' : 'Choose'}
          </button>
        </div>
      )}
      {isAnswered(answers, current.id) && problem && <p className="editor-purpose" role="note">{problem}</p>}
      <div className="wizard-nav">
        <button type="button" className="sidebar-action-btn" onClick={onPrevious}>Previous</button>
        <button type="button" className="sidebar-action-btn"
          disabled={!isAnswered(answers, current.id) || problem !== null || localized}
          onClick={onNext}>Next</button>
      </div>
    </div>
  );
}

function ReviewStep({ template, flow, answers, creation, localized, onPrevious, onCreate, onOpen }: {
  template: QuestTemplate;
  flow: WizardStep[];
  answers: Answers;
  creation: ReturnType<typeof useQuestCreation>;
  localized: boolean;
  onPrevious: () => void;
  onCreate: () => void;
  onOpen: (formKey: string) => void;
}) {
  const { busy, madeKey, rollback } = creation;
  const placesItems = template.questions.some(question =>
    question.kind === 'record' && question.recordType === 'MISC' && isLinked(template, question.id) && isAnswered(answers, question.id));
  const choices = template.choices;
  const advanceNote = choices
    ? `The choices set stage ${choices.options.map(option => option.setsStage).join(' or ')}, which finishes the quest. They are offered from stage ${choices.fromStage}, so the quest works as soon as it starts. Nothing in the wizard moves the quest through any other stage.`
    : 'Nothing moves the player past the first stage yet. Add the fragments, dialogue results or scripts that set the next stage in the quest editor after you create the quest.';
  return (
    <div className="wizard-body">
      <p className="editor-purpose">
        Check the answers. The wizard writes the internal name, the journal lines, the objectives and the alias
        names. It sets the quest to start with the game and marks the first stage as the start-up stage. When the
        quest is made, it also writes the plugin&apos;s SEQ file, the same as the record menu&apos;s Create SEQ file,
        so the game starts the quest. It links each NPC and location you picked to its alias.
        {placesItems && ' It places each item you picked at the location as a new copy, so an item you already placed in the world with the mapper will be duplicated.'}
        {' '}A record marked not linked still has to be set in the Creation Kit.
      </p>
      <p className="editor-purpose" role="note">
        {advanceNote} <HelpTip topicId="wizard-stage-advance" />
      </p>
      <dl className="wizard-review">
        {flow.map(question => (
          <div key={question.id}>
            <dt>{question.label}</dt>
            <dd>
              {answers[question.id]}
              {question.kind === 'record' && !isLinked(template, question.id) && ' (not linked: set it in the Creation Kit)'}
            </dd>
          </div>
        ))}
      </dl>
      {(template.scene || template.dialogue || template.choices) && (
        <div className="wizard-extras">
          <h4>Scene and starter dialogue <HelpTip topicId={template.choices ? 'wizard-choices' : 'wizard-scene'} /></h4>
          <ul>
            {describeSceneAndDialogue(template, answers).map(line => <li key={line}>{line}</li>)}
          </ul>
          <p className="editor-purpose">
            {template.choices
              ? `Each choice is offered only by ${answers[template.choices.speaker]}, and only while the quest is at a stage from ${template.choices.fromStage} to ${template.choices.toStage}. Nothing shows the objectives to the player yet.`
              : 'The scene does not start by itself, and the dialogue is not linked to a character.'}
          </p>
        </div>
      )}
      <div className="wizard-nav">
        <button type="button" className="sidebar-action-btn" disabled={busy} onClick={onPrevious}>Previous</button>
        {madeKey === null && rollback === null && (
          <button type="button" className="sidebar-action-btn" disabled={busy || localized} onClick={onCreate}>Create quest</button>
        )}
        {madeKey !== null && (
          <button type="button" className="sidebar-action-btn" onClick={() => onOpen(madeKey)}>Open the quest anyway</button>
        )}
      </div>
    </div>
  );
}

export default function NewQuestWizard({ onBack, onCreated }: {
  onBack: () => void;
  onCreated: (quest: PickedRecord) => void;
}) {
  const backend = getBackend();
  const [template, setTemplate] = useState<QuestTemplate | null>(null);
  const [step, setStep] = useState(0);
  const [answers, setAnswers] = useState<Answers>({});
  const [formKeys, setFormKeys] = useState<FormKeys>({});
  const [picking, setPicking] = useState<RecordQuestion | null>(null);
  const [helpOpen, setHelpOpen] = useState(false);
  const creation = useQuestCreation(backend, onCreated);
  const { plugins, busy, rollback, error, setError } = creation;

  const pluginLocalized = plugins.some(plugin => plugin.Name === answers.plugin && plugin.Localized === true);
  const flow: WizardStep[] = template ? [PLUGIN_QUESTION, ...template.questions] : [];
  const current = flow[step];
  const setAnswer = (id: string, value: string) => setAnswers(prev => ({ ...prev, [id]: value }));

  const choose = (next: QuestTemplate) => {
    setTemplate(next);
    setStep(0);
    setAnswers({});
    setFormKeys({});
    creation.reset();
  };

  const chooseRecord = async (question: RecordQuestion, formKey: string) => {
    setPicking(null);
    if (!backend) return;
    try {
      const labels = JSON.parse(await backend.ResolveFormKeyLabels(formKey)) as Record<string, string>;
      setAnswer(question.id, labels[formKey] || formKey);
      setFormKeys(prev => ({ ...prev, [question.id]: formKey }));
    } catch (e) {
      setError(friendlyError(errorText(e)));
    }
  };

  return (
    <section className="editor-screen" aria-labelledby="new-quest-title">
      <div className="editor-screen-body">
        <header className="editor-screen-header">
          <button type="button" className="sidebar-action-btn" onClick={onBack}><ChevronLeft size={14} /> Back</button>
          <h3 id="new-quest-title">New quest from template</h3>
          <button type="button" className="sidebar-action-btn" aria-expanded={helpOpen}
            onClick={() => setHelpOpen(open => !open)}>Help</button>
        </header>
        <p className="editor-purpose">
          Answer a few plain questions. The wizard builds a quest draft from your answers, then opens it in the Quest
          editor.
        </p>
        {error && <ErrorNote error={error} />}
        {rollback !== null && (
          <div className="wizard-nav">
            <button type="button" className="sidebar-action-btn" disabled={busy}
              onClick={() => void creation.deleteHalfMade(answers.plugin)}>
              Delete the half-made quest
            </button>
          </div>
        )}

        {template === null && <TemplateCards localized={pluginLocalized} onChoose={choose} />}

        {template !== null && current && (
          <QuestionStep current={current} count={`Question ${step + 1} of ${flow.length}`} answers={answers}
            plugins={plugins} localized={pluginLocalized} onAnswer={setAnswer} onPick={setPicking}
            onPrevious={() => (step === 0 ? setTemplate(null) : setStep(step - 1))}
            onNext={() => setStep(step + 1)} />
        )}

        {template !== null && step === flow.length && (
          <ReviewStep template={template} flow={flow} answers={answers} creation={creation} localized={pluginLocalized}
            onPrevious={() => setStep(step - 1)}
            onCreate={() => void creation.create({ template, answers, formKeys, localized: pluginLocalized })}
            onOpen={formKey => onCreated({ formKey, plugin: answers.plugin })} />
        )}

        {picking && (
          <RecordPicker title={picking.label} refType={picking.recordType} refTypes={picking.recordType}
            onPick={formKey => { void chooseRecord(picking, formKey); }}
            onClose={() => setPicking(null)} />
        )}
      </div>
      {helpOpen && <HelpDrawer topicIds={SCREEN_TOPICS.wizard} onClose={() => setHelpOpen(false)} />}
    </section>
  );
}
