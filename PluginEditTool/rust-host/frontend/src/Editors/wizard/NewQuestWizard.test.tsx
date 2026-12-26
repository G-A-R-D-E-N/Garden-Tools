import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import type { Backend } from '../../core/backend';
import { stubBackend } from '../quest/questTestHarness';
import EditorsHome from '../EditorsHome';
import { TOUR_STORAGE_KEY } from '../help/useTour';
import NewQuestWizard from './NewQuestWizard';
import {
  buildCreateCalls, buildQuestCalls, buildSceneCalls, CHOICE_TWO_ENDINGS, describeSceneAndDialogue, ESCORT,
  FETCH_AN_ITEM, fill, isLinked, KILL_A_TARGET, NEW_BRANCH, NEW_RECORD, NEW_SCENE, NEW_TOPIC, questNameError,
  QUEST_TEMPLATES, runQuestCalls, TALK_TO_SOMEONE, WIZARD_HELP_TOPICS, type Answers, type BackendCall,
  type QuestRun, type QuestTemplate,
} from './wizardDomain';

afterEach(() => { cleanup(); vi.unstubAllGlobals(); localStorage.clear(); });

const CREATED = '000D00:Patch.esp';
const NAME_LABEL = 'What is the quest\'s internal name?';
const HITS: Record<string, object> = {
  NPC_: { FormKey: '000900:Patch.esp', EditorID: 'CourierBob', Type: 'NPC_', Plugin: 'Patch.esp' },
  LCTN: { FormKey: '000A00:Patch.esp', EditorID: 'MillSite', Type: 'LCTN', Plugin: 'Patch.esp' },
  MISC: { FormKey: '000B00:Patch.esp', EditorID: 'RustyLocket', Type: 'MISC', Plugin: 'Patch.esp' },
};
const LABELS: Record<string, string> = {
  '000900:Patch.esp': 'Courier Bob',
  '000A00:Patch.esp': 'Abandoned Mill',
  '000B00:Patch.esp': 'Rusty Locket',
};
const PLUGINS = [
  { Name: 'Patch.esp', Kind: 'plugin', LoadOrder: 1, Editable: true, Size: 1 },
];

const BRANCH = '000E00:Patch.esp';
const TOPIC = '000F00:Patch.esp';
const INFO = '001000:Patch.esp';
const SCENE = '001100:Patch.esp';

function sceneStubs() {
  return {
    CreateDialogueBranch: vi.fn(async () => JSON.stringify({ formKey: BRANCH })),
    CreateDialogueTopic: vi.fn(async () => JSON.stringify({ formKey: TOPIC })),
    CreateInfo: vi.fn(async () => JSON.stringify({ formKey: INFO })),
    CreateScene: vi.fn(async () => JSON.stringify({ formKey: SCENE })),
    AddScenePhase: vi.fn(async () => 'ok'),
    AddSceneActor: vi.fn(async () => 'ok'),
    SetSceneActor: vi.fn(async () => 'ok'),
    AddSceneAction: vi.fn(async () => 'ok'),
    SetSceneAction: vi.fn(async () => 'ok'),
    SetDialogueBranchStart: vi.fn(async () => 'ok'),
  };
}

type WizardBackend = ReturnType<typeof stubBackend> & {
  CreateRecord: ReturnType<typeof vi.fn>;
  SetField: ReturnType<typeof vi.fn>;
  CreateSeqFile: ReturnType<typeof vi.fn>;
  SetDialogueBranchStart: ReturnType<typeof vi.fn>;
  DeleteRecord: ReturnType<typeof vi.fn>;
};

function wizardBackend(overrides: Record<string, unknown> = {}): WizardBackend {
  return stubBackend({
    GetActivePlugins: vi.fn(async () => JSON.stringify(PLUGINS)),
    SearchRecords: vi.fn(async (_query: string, typeFilter: string) => JSON.stringify([HITS[typeFilter]])),
    ResolveFormKeyLabels: vi.fn(async (csv: string) => JSON.stringify(Object.fromEntries(csv.split(',').map(key => [key, LABELS[key]])))),
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: CREATED })),
    SetField: vi.fn(async () => 'ok'),
    CreateSeqFile: vi.fn(async () => 'Wrote Patch.esp.seq.'),
    DeleteRecord: vi.fn(async () => 'ok'),
    ...sceneStubs(),
    ...overrides,
  }) as WizardBackend;
}

async function pickRecord(row: string, label: string) {
  fireEvent.click(screen.getByRole('button', { name: 'Choose' }));
  fireEvent.click(await screen.findByText(row));
  await screen.findByText(label);
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
}

async function answerChoiceSteps() {
  fireEvent.click(screen.getByRole('button', { name: /Choice with two endings/ }));
  await screen.findByRole('option', { name: 'Patch.esp' });
  fireEvent.change(screen.getByLabelText('Which plugin should the quest go in?'), { target: { value: 'Patch.esp' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText(NAME_LABEL), { target: { value: 'The Raider Deal' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  await pickRecord('CourierBob', 'Courier Bob');
  fireEvent.change(screen.getByLabelText('What is the first choice?'), { target: { value: 'Spare the raiders' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText('What is the second choice?'), { target: { value: 'Hand the raiders over' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText('What does the player get for the first choice?'), { target: { value: '50 caps' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText('What does the player get for the second choice?'), { target: { value: '20 caps' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
}

async function answerEveryStep() {
  fireEvent.click(screen.getByRole('button', { name: /Fetch an item/ }));
  await screen.findByRole('option', { name: 'Patch.esp' });
  fireEvent.change(screen.getByLabelText('Which plugin should the quest go in?'), { target: { value: 'Patch.esp' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText(NAME_LABEL), { target: { value: 'The Lost Locket' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  await pickRecord('CourierBob', 'Courier Bob');
  await pickRecord('MillSite', 'Abandoned Mill');
  await pickRecord('RustyLocket', 'Rusty Locket');
  fireEvent.change(screen.getByLabelText('What does the player get as a reward?'), { target: { value: '50 caps' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
}

async function answerTalkSteps() {
  fireEvent.click(screen.getByRole('button', { name: /Talk to someone/ }));
  await screen.findByRole('option', { name: 'Patch.esp' });
  fireEvent.change(screen.getByLabelText('Which plugin should the quest go in?'), { target: { value: 'Patch.esp' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText(NAME_LABEL), { target: { value: 'The Old Friend' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  await pickRecord('CourierBob', 'Courier Bob');
  await pickRecord('MillSite', 'Abandoned Mill');
  fireEvent.change(screen.getByLabelText('What does the player get as a reward?'), { target: { value: '50 caps' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
}

it('Detects: finishing the wizard sends CreateRecord, stages, aliases and objectives, then the start-game flag, then the SEQ file, then opens the new quest', async () => {
  const createRecord = vi.fn(async () => JSON.stringify({ formKey: CREATED }));
  const setField = vi.fn(async () => 'ok');
  const backend = wizardBackend({ CreateRecord: createRecord, SetField: setField });
  const onCreated = vi.fn();
  render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
  await answerEveryStep();
  expect(screen.getByText(/sets the quest to start with the game/)).toBeTruthy();
  expect(screen.getByText(/writes the plugin's SEQ file/)).toBeTruthy();
  expect(screen.getByText(/will be duplicated/)).toBeTruthy();
  expect(screen.getByText(/Nothing moves the player past the first stage yet/)).toBeTruthy();
  expect(screen.queryByText(/\(not linked:/)).toBeNull();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await waitFor(() => expect(onCreated).toHaveBeenCalledWith({ formKey: CREATED, plugin: 'Patch.esp' }));
  expect(createRecord).toHaveBeenCalledWith('Patch.esp', 'QUST', { schema: true, editorId: 'The_Lost_Locket' });
  expect(setField).toHaveBeenCalledWith('Patch.esp', CREATED, 'QUST\\Flags', '1');
  expect(backend.CreateSeqFile).toHaveBeenCalledWith('Patch.esp', '');
  expect(backend.SetQuestStages).toHaveBeenCalledWith('Patch.esp', CREATED, expect.stringContaining('Go to Abandoned Mill and find Rusty Locket.'));
  expect(backend.SetQuestAliases).toHaveBeenCalledWith('Patch.esp', CREATED, expect.stringContaining('"uniqueActor":"000900:Patch.esp"'));
  expect(backend.SetQuestAliases).toHaveBeenCalledWith('Patch.esp', CREATED, expect.stringContaining('"specificLocation":"000A00:Patch.esp"'));
  expect(backend.SetQuestAliases).toHaveBeenCalledWith('Patch.esp', CREATED, expect.stringContaining('"createReference":{"object":"000B00:Patch.esp","alias":2,"create":"At"}'));
  const [create, stages, aliases, objectives, flags, seq] = [
    createRecord.mock.invocationCallOrder[0],
    backend.SetQuestStages.mock.invocationCallOrder[0],
    backend.SetQuestAliases.mock.invocationCallOrder[0],
    backend.SetQuestObjectives.mock.invocationCallOrder[0],
    setField.mock.invocationCallOrder[0],
    backend.CreateSeqFile.mock.invocationCallOrder[0],
  ];
  expect(create).toBeLessThan(stages);
  expect(stages).toBeLessThan(aliases);
  expect(aliases).toBeLessThan(objectives);
  expect(objectives).toBeLessThan(flags);
  expect(flags).toBeLessThan(seq);
});

it('Detects: when the SEQ file cannot be written after the quest is made, the wizard says so and keeps the made quest, instead of opening it silently', async () => {
  const backend = wizardBackend({
    CreateSeqFile: vi.fn(async () => { throw new Error('Plugin folder is read-only.'); }),
  });
  const onCreated = vi.fn();
  render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  const alert = await screen.findByRole('alert');
  expect(alert.textContent).toContain('The quest was made, but its SEQ file was not written.');
  expect(alert.textContent).toContain('Create SEQ file');
  expect(onCreated).not.toHaveBeenCalled();
  expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'QUST\\Flags', '1');
  fireEvent.click(screen.getByRole('button', { name: 'Open the quest anyway' }));
  expect(onCreated).toHaveBeenCalledWith({ formKey: CREATED, plugin: 'Patch.esp' });
});

it('Detects: a quest name that would give an editor ID starting with a digit cannot pass the name step, so the error shows before any call is made', async () => {
  const backend = wizardBackend();
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  fireEvent.click(screen.getByRole('button', { name: /Fetch an item/ }));
  await screen.findByRole('option', { name: 'Patch.esp' });
  fireEvent.change(screen.getByLabelText('Which plugin should the quest go in?'), { target: { value: 'Patch.esp' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  fireEvent.change(screen.getByLabelText(NAME_LABEL), { target: { value: '2 Lost Locket' } });
  expect(screen.getByText('The quest name cannot start with a number.')).toBeTruthy();
  expect((screen.getByRole('button', { name: 'Next' }) as HTMLButtonElement).disabled).toBe(true);
  fireEvent.change(screen.getByLabelText(NAME_LABEL), { target: { value: '!!!' } });
  expect(screen.getByText('The quest name needs at least one letter or number.')).toBeTruthy();
  expect(backend.CreateRecord).not.toHaveBeenCalled();
});

it.each(['CreateDialogueTopic', 'CreateInfo', 'CreateScene'] as const)(
  'Detects: when %s fails after the quest was made, the wizard shows the game message, says part of the quest was made, keeps the made key out of the text, and never sets the start-game flag',
  async (method) => {
    const backend = wizardBackend({
      [method]: vi.fn(async () => { throw new Error('Localized plugin refuses this record.'); }),
    });
    const onCreated = vi.fn();
    render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
    await answerTalkSteps();
    fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
    const alert = await screen.findByRole('alert');
    expect(alert.textContent).toContain('Localized plugin refuses this record.');
    expect(alert.textContent).toContain('Part of the quest was made');
    expect(alert.textContent).not.toContain(CREATED);
    expect(backend.SetQuestObjectives).toHaveBeenCalled();
    expect(backend.SetField).not.toHaveBeenCalled();
    expect(backend.CreateSeqFile).not.toHaveBeenCalled();
    expect(onCreated).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Open the quest anyway' }));
    expect(onCreated).toHaveBeenCalledWith({ formKey: CREATED, plugin: 'Patch.esp' });
  },
);

it('Detects: when the objectives call fails, the wizard stops, says part of the quest was made, and does not show the form key', async () => {
  wizardBackend({
    SetQuestObjectives: vi.fn(async () => { throw new Error('duplicate objective index'); }),
  });
  const onCreated = vi.fn();
  render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  const alert = await screen.findByRole('alert');
  expect(alert.textContent).toContain('Part of the quest was made');
  expect(alert.textContent).not.toContain(CREATED);
  expect(onCreated).not.toHaveBeenCalled();
  expect(screen.queryByRole('button', { name: 'Create quest' })).toBeNull();
  expect(screen.getByRole('button', { name: 'Open the quest anyway' })).toBeTruthy();
  fireEvent.click(screen.getByRole('button', { name: 'Previous' }));
  fireEvent.change(screen.getByLabelText('What does the player get as a reward?'), { target: { value: '100 caps' } });
  fireEvent.click(screen.getByRole('button', { name: 'Next' }));
  expect(screen.queryByRole('button', { name: 'Create quest' })).toBeNull();
  expect(screen.getByRole('button', { name: 'Open the quest anyway' })).toBeTruthy();
});

it('Detects: when the aliases call fails, no objectives call is sent, because the game rejects objective targets that are not aliases yet', async () => {
  const backend = wizardBackend({
    SetQuestAliases: vi.fn(async () => { throw new Error('alias write failed'); }),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  expect((await screen.findByRole('alert')).textContent).toContain('Part of the quest was made');
  expect(backend.SetQuestStages).toHaveBeenCalledTimes(1);
  expect(backend.SetQuestObjectives).not.toHaveBeenCalled();
});

it('Detects: when CreateRecord fails, no stage, alias or objective call is sent and Create quest stays available to retry', async () => {
  const backend = wizardBackend({
    CreateRecord: vi.fn(async () => { throw new Error('Editor ID already exists.'); }),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  const alert = await screen.findByRole('alert');
  expect(alert.textContent).toContain('Editor ID already exists.');
  expect(alert.textContent).not.toContain('Part of the quest was made');
  expect(backend.SetQuestStages).not.toHaveBeenCalled();
  expect(screen.getByRole('button', { name: 'Create quest' })).toBeTruthy();
});

it('Detects: when CreateRecord returns no form key, the wizard stops before any setter and says the game did not confirm the quest', async () => {
  const backend = wizardBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({})),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  const alert = await screen.findByRole('alert');
  expect(alert.textContent).toContain('The game did not confirm that the quest was made.');
  expect(alert.textContent).not.toContain('Part of the quest was made');
  expect(backend.SetQuestStages).not.toHaveBeenCalled();
});

it('Detects: a localized plugin disables every template with the reason shown on the plugin step and the chooser, and the wizard creates nothing', async () => {
  const stubs = sceneStubs();
  const backend = wizardBackend({
    ...stubs,
    GetActivePlugins: vi.fn(async () => JSON.stringify([{ ...PLUGINS[0], Localized: true }])),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  fireEvent.click(screen.getByRole('button', { name: /Talk to someone/ }));
  await screen.findByRole('option', { name: 'Patch.esp' });
  fireEvent.change(screen.getByLabelText('Which plugin should the quest go in?'), { target: { value: 'Patch.esp' } });
  expect(screen.getByText(/keeps its text in string files \(it is localized\)/)).toBeTruthy();
  expect((screen.getByRole('button', { name: 'Next' }) as HTMLButtonElement).disabled).toBe(true);
  fireEvent.click(screen.getByRole('button', { name: 'Previous' }));
  for (const title of ['Fetch an item', 'Kill a target', 'Talk to someone', 'Escort', 'Choice with two endings']) {
    expect((screen.getByRole('button', { name: new RegExp(title) }) as HTMLButtonElement).disabled).toBe(true);
  }
  expect(screen.getByText(/keeps its text in string files \(it is localized\)/)).toBeTruthy();
  expect(backend.CreateRecord).not.toHaveBeenCalled();
  expect(backend.SetQuestStages).not.toHaveBeenCalled();
  for (const mock of Object.values(stubs)) expect(mock).not.toHaveBeenCalled();
});

it('Detects: the delete button deletes every record the failed run made, scene and dialogue first and the quest last, in reverse creation order', async () => {
  const backend = wizardBackend({
    CreateInfo: vi.fn(async () => { throw new Error('Localized plugin refuses this record.'); }),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  await answerTalkSteps();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await screen.findByRole('alert');
  fireEvent.click(screen.getByRole('button', { name: 'Delete the half-made quest' }));
  await waitFor(() => expect(backend.DeleteRecord).toHaveBeenCalledTimes(3));
  expect(backend.DeleteRecord.mock.calls).toEqual([['Patch.esp', TOPIC], ['Patch.esp', BRANCH], ['Patch.esp', CREATED]]);
  await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('Deleted 3 records from the half-made quest.'));
  expect(screen.getByRole('button', { name: 'Create quest' })).toBeTruthy();
  expect(screen.queryByRole('button', { name: 'Open the quest anyway' })).toBeNull();
  expect(screen.queryByRole('button', { name: 'Delete the half-made quest' })).toBeNull();
});

it('Detects: a record the game refuses to delete is kept and reported, the others are deleted, and a retry deletes what is left', async () => {
  let refuseTopic = true;
  const backend = wizardBackend({
    CreateInfo: vi.fn(async () => { throw new Error('Localized plugin refuses this record.'); }),
    DeleteRecord: vi.fn(async (_plugin: string, key: string) => {
      if (key === TOPIC && refuseTopic) throw new Error('Topic is still the start of a branch.');
      return 'ok';
    }),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  await answerTalkSteps();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await screen.findByRole('alert');
  fireEvent.click(screen.getByRole('button', { name: 'Delete the half-made quest' }));
  await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('Deleted 2 of 3 records.'));
  expect(backend.DeleteRecord.mock.calls.map(call => call[1])).toEqual([TOPIC, BRANCH, CREATED, TOPIC]);
  expect(screen.queryByRole('button', { name: 'Create quest' })).toBeNull();
  expect(screen.queryByRole('button', { name: 'Open the quest anyway' })).toBeNull();
  refuseTopic = false;
  fireEvent.click(screen.getByRole('button', { name: 'Delete the half-made quest' }));
  await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('Deleted 1 record from the half-made quest.'));
  expect(backend.DeleteRecord).toHaveBeenLastCalledWith('Patch.esp', TOPIC);
  expect(screen.getByRole('button', { name: 'Create quest' })).toBeTruthy();
});

it('Detects: a plugin that is not open for editing is not offered as the place for the new quest', async () => {
  wizardBackend({
    GetActivePlugins: vi.fn(async () => JSON.stringify([
      ...PLUGINS,
      { Name: 'Base.esp', Kind: 'plugin', LoadOrder: 2, Editable: false, Size: 1 },
    ])),
  });
  render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  fireEvent.click(screen.getByRole('button', { name: /Fetch an item/ }));
  await screen.findByRole('option', { name: 'Patch.esp' });
  expect(screen.queryByRole('option', { name: 'Base.esp' })).toBeNull();
});

it('Detects: going Back from the quest the wizard just made, then choosing the Quest card, opens an empty editor instead of that quest', async () => {
  localStorage.setItem(TOUR_STORAGE_KEY, 'done');
  wizardBackend();
  render(<EditorsHome onClose={() => {}} envLoads={0} />);
  fireEvent.click(screen.getByRole('button', { name: /^New quest from template/ }));
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await screen.findByText(`Editing ${CREATED}`);
  fireEvent.click(screen.getByRole('button', { name: 'Back' }));
  fireEvent.click(screen.getByRole('button', { name: /Stages, objectives and aliases for one quest/ }));
  expect(await screen.findByText('Choose a quest to start editing it. Nothing changes until you edit a field.')).toBeTruthy();
  expect(screen.queryByText(`Editing ${CREATED}`)).toBeNull();
});

it('Detects: the template chooser dropping, renaming or reordering one of the five quest templates, so a beginner cannot start that kind of quest', () => {
  wizardBackend();
  const { container } = render(<NewQuestWizard onBack={() => {}} onCreated={vi.fn()} />);
  const titles = Array.from(container.querySelectorAll('.editors-card-title'), node => node.textContent);
  expect(titles).toEqual(['Fetch an item', 'Kill a target', 'Talk to someone', 'Escort', 'Choice with two endings']);
});

it('Detects: finishing Talk to someone making the dialogue and scene in an order where the scene action links to a topic that is not made yet', async () => {
  const stubs = sceneStubs();
  const createRecord = vi.fn(async () => JSON.stringify({ formKey: CREATED }));
  const backend = wizardBackend({ CreateRecord: createRecord, ...stubs });
  const onCreated = vi.fn();
  render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
  await answerTalkSteps();
  expect(screen.getByText('A scene with 2 parts: Meet, then Talk.')).toBeTruthy();
  expect(screen.getByText('Courier Bob speaks in the Talk part.')).toBeTruthy();
  expect(screen.queryByText(/will be duplicated/)).toBeNull();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await waitFor(() => expect(onCreated).toHaveBeenCalledWith({ formKey: CREATED, plugin: 'Patch.esp' }));
  const order = (mock: { mock: { invocationCallOrder: number[] } }) => mock.mock.invocationCallOrder[0];
  expect(order(createRecord)).toBeLessThan(order(stubs.CreateDialogueBranch));
  expect(order(stubs.CreateDialogueBranch)).toBeLessThan(order(stubs.CreateDialogueTopic));
  expect(order(stubs.CreateDialogueTopic)).toBeLessThan(order(stubs.CreateInfo));
  expect(order(stubs.CreateInfo)).toBeLessThan(order(stubs.CreateScene));
  expect(order(stubs.CreateScene)).toBeLessThan(order(stubs.AddScenePhase));
  expect(order(stubs.CreateDialogueTopic)).toBeLessThan(order(stubs.SetSceneAction));
  expect(stubs.CreateDialogueTopic).toHaveBeenCalledWith('Patch.esp', CREATED, expect.objectContaining({ branch: BRANCH, name: 'Are you Courier Bob? I was sent to speak with you.' }));
  expect(stubs.SetSceneAction).toHaveBeenCalledWith('Patch.esp', SCENE, 0, { actorAlias: 0, startPhase: 1, endPhase: 1, topic: TOPIC });
  expect(backend.SetQuestObjectives).toHaveBeenCalledWith('Patch.esp', CREATED, expect.stringContaining('"displayText":"Talk to Courier Bob at Abandoned Mill"'));
});

it('Detects: finishing Fetch an item sending any scene or dialogue call, because that template has no skeleton and must make only the quest', async () => {
  const stubs = sceneStubs();
  wizardBackend(stubs);
  const onCreated = vi.fn();
  render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
  await answerEveryStep();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await waitFor(() => expect(onCreated).toHaveBeenCalledWith({ formKey: CREATED, plugin: 'Patch.esp' }));
  for (const mock of Object.values(stubs)) expect(mock).not.toHaveBeenCalled();
});

it('Detects: finishing Choice with two endings with the review still saying the dialogue is not linked, or with the choice calls out of order, so the player could never reach stage 30 or 40', async () => {
  const stubs = sceneStubs();
  const createRecord = vi.fn(async () => JSON.stringify({ formKey: CREATED }));
  const backend = wizardBackend({ CreateRecord: createRecord, ...stubs });
  const onCreated = vi.fn();
  render(<NewQuestWizard onBack={() => {}} onCreated={onCreated} />);
  await answerChoiceSteps();
  expect(screen.getByText('The player can say: "Spare the raiders" or "Hand the raiders over".')).toBeTruthy();
  expect(screen.getByText('Courier Bob answers, and each choice ends the quest at stage 30 or 40.')).toBeTruthy();
  expect(screen.getByText(/Each choice is offered only by Courier Bob, and only while the quest is at a stage from 10 to 20/)).toBeTruthy();
  expect(screen.getByText(/The choices set stage 30 or 40, which finishes the quest\. They are offered from stage 10, so the quest works as soon as it starts\. Nothing in the wizard moves the quest through any other stage\./)).toBeTruthy();
  expect(screen.queryByText(/Nothing moves the player past the first stage yet/)).toBeNull();
  expect(screen.queryByText(/will be duplicated/)).toBeNull();
  expect(screen.queryByText(/the first stage runs when the quest starts/)).toBeNull();
  expect(screen.queryByText(/dialogue is not linked to a character/)).toBeNull();
  fireEvent.click(screen.getByRole('button', { name: 'Create quest' }));
  await waitFor(() => expect(onCreated).toHaveBeenCalledWith({ formKey: CREATED, plugin: 'Patch.esp' }));
  const order = (mock: { mock: { invocationCallOrder: number[] } }) => mock.mock.invocationCallOrder[0];
  expect(order(createRecord)).toBeLessThan(order(stubs.CreateDialogueBranch));
  expect(order(stubs.CreateDialogueBranch)).toBeLessThan(order(stubs.CreateDialogueTopic));
  expect(order(stubs.CreateDialogueTopic)).toBeLessThan(order(stubs.CreateInfo));
  expect(order(stubs.CreateInfo)).toBeLessThan(order(stubs.SetDialogueBranchStart));
  expect(backend.SetField.mock.invocationCallOrder[0]).toBeGreaterThan(stubs.SetDialogueBranchStart.mock.invocationCallOrder[1]);
  expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'QUST\\Flags', '1');
  expect(backend.CreateSeqFile.mock.invocationCallOrder[0]).toBeGreaterThan(backend.SetField.mock.invocationCallOrder[0]);
  expect(stubs.CreateDialogueBranch).toHaveBeenCalledTimes(2);
  expect(stubs.CreateDialogueTopic).toHaveBeenNthCalledWith(1, 'Patch.esp', CREATED, expect.objectContaining({ name: 'Spare the raiders', branch: BRANCH }));
  expect(stubs.CreateDialogueTopic).toHaveBeenNthCalledWith(2, 'Patch.esp', CREATED, expect.objectContaining({ name: 'Hand the raiders over', branch: BRANCH }));
  expect(stubs.CreateInfo).toHaveBeenNthCalledWith(1, 'Patch.esp', TOPIC, expect.objectContaining({ responses: [{ text: 'Then it is done. Your reward is 50 caps.' }], setStageOnEnd: 30 }));
  expect(stubs.CreateInfo).toHaveBeenNthCalledWith(2, 'Patch.esp', TOPIC, expect.objectContaining({ responses: [{ text: 'Then it is done. Your reward is 20 caps.' }], setStageOnEnd: 40 }));
  expect(stubs.SetDialogueBranchStart).toHaveBeenNthCalledWith(1, 'Patch.esp', BRANCH, TOPIC);
  expect(stubs.SetDialogueBranchStart).toHaveBeenNthCalledWith(2, 'Patch.esp', BRANCH, TOPIC);
  expect(stubs.CreateScene).not.toHaveBeenCalled();
  expect(backend.SetQuestObjectives).toHaveBeenCalledWith('Patch.esp', CREATED, expect.stringContaining('"displayText":"Choose: Spare the raiders or Hand the raiders over"'));
});

interface ParsedStage { index: number; logEntries: { flags: number; logText: string }[]; }
interface ParsedObjective { displayText: string; targets: { alias: number }[]; }

const FORM_KEYS = {
  questGiver: '000900:Patch.esp',
  location: '000A00:Patch.esp',
  item: '000B00:Patch.esp',
  escortee: '000C00:Patch.esp',
  destination: '000D00:Patch.esp',
  target: '000E00:Patch.esp',
  person: '000F00:Patch.esp',
};

const sampleAnswers = (template: QuestTemplate): Answers => ({
  plugin: 'Patch.esp',
  ...Object.fromEntries(template.questions.map(question => [question.id, `Sample ${question.id}`])),
});

const jsonArg = <T,>(call: BackendCall): T => JSON.parse(call.args[2] as string) as T;

const ESCORT_ANSWERS = {
  plugin: 'Patch.esp', name: 'Safe Passage', questGiver: 'Courier Bob', escortee: 'Old Hannah', destination: 'Sanctuary', reward: '50 caps',
};

const CHOICE_ANSWERS = {
  plugin: 'Patch.esp', name: 'The Raider Deal', questGiver: 'Courier Bob', optionA: 'Spare the raiders', optionB: 'Hand the raiders over', reward: '50 caps', rewardB: '20 caps',
};

const ANSWERS = {
  plugin: 'Patch.esp',
  name: 'The Lost Locket',
  questGiver: 'Courier Bob',
  location: 'Abandoned Mill',
  item: 'Rusty Locket',
  reward: '50 caps',
};

it('Detects: a template edit silently changing the quest it creates, because fetch-an-item must keep its exact calls and JSON', () => {
  expect(buildQuestCalls(FETCH_AN_ITEM, ANSWERS, FORM_KEYS)).toEqual([
    { method: 'CreateRecord', args: ['Patch.esp', 'QUST', { schema: true, editorId: 'The_Lost_Locket' }] },
    {
      method: 'SetQuestStages',
      args: ['Patch.esp', NEW_RECORD, '[{"index":10,"flags":2,"logEntries":[{"flags":0,"logText":"Go to Abandoned Mill and find Rusty Locket.","conditions":[]}]},{"index":20,"flags":0,"logEntries":[{"flags":0,"logText":"You found Rusty Locket. Take it back to Courier Bob.","conditions":[]}]},{"index":30,"flags":0,"logEntries":[{"flags":1,"logText":"You gave Rusty Locket to Courier Bob. Reward: 50 caps.","conditions":[]}]}]'],
    },
    {
      method: 'SetQuestAliases',
      args: ['Patch.esp', NEW_RECORD, '[{"kind":"reference","id":0,"flags":null,"name":"QuestGiver","uniqueActor":"000900:Patch.esp"},{"kind":"reference","id":1,"flags":null,"name":"Item","createReference":{"object":"000B00:Patch.esp","alias":2,"create":"At"}},{"kind":"location","id":2,"flags":null,"name":"Location","specificLocation":"000A00:Patch.esp"}]'],
    },
    {
      method: 'SetQuestObjectives',
      args: ['Patch.esp', NEW_RECORD, '[{"index":10,"flags":0,"displayText":"Find Rusty Locket at Abandoned Mill","targets":[{"alias":2,"flags":0}]},{"index":20,"flags":0,"displayText":"Return Rusty Locket to Courier Bob","targets":[{"alias":0,"flags":0}]}]'],
    },
  ]);
});

it('Detects: a quest name with no letters or digits sending an empty editor ID to CreateRecord', () => {
  expect(() => buildQuestCalls(FETCH_AN_ITEM, { ...ANSWERS, name: '!!! ' }, FORM_KEYS)).toThrow('at least one letter or number');
});

it('Detects: a quest name starting with a digit reaching CreateRecord, because the editor ID would be rejected by the game', () => {
  expect(questNameError('!!! ')).toBe('The quest name needs at least one letter or number.');
  expect(questNameError('1st Locket')).toBe('The quest name cannot start with a number.');
  expect(questNameError('The Lost Locket')).toBeNull();
  expect(() => buildQuestCalls(FETCH_AN_ITEM, { ...ANSWERS, name: '2 Locket' }, FORM_KEYS)).toThrow('cannot start with a number');
});

it('Detects: stray spaces in an answer reaching a journal line or objective, because the text would show a gap before the punctuation', () => {
  expect(fill('Find {item} at {location}', { item: '  Rusty Locket ', location: 'Abandoned Mill' })).toBe('Find Rusty Locket at Abandoned Mill');
  expect(() => fill('Go to {location}.', { location: '   ' })).toThrow('No answer for {location}.');
});

it('Detects: an unanswered {blank} making the quest say "undefined" in its journal, because the build must stop instead', () => {
  expect(() => buildQuestCalls(FETCH_AN_ITEM, { plugin: 'Patch.esp', name: 'The Lost Locket' }, FORM_KEYS)).toThrow('{location}');
});

it('Detects: a picked NPC, location or item whose form key is missing, so the alias would ship unlinked while the review says it is linked', () => {
  expect(() => buildQuestCalls(FETCH_AN_ITEM, ANSWERS, { questGiver: FORM_KEYS.questGiver, item: FORM_KEYS.item })).toThrow('No record was picked for {location}.');
  expect(() => buildQuestCalls(FETCH_AN_ITEM, ANSWERS, { questGiver: FORM_KEYS.questGiver, location: FORM_KEYS.location })).toThrow('No record was picked for {item}.');
});

it('Detects: an item with no location alias to place it at, so the item stays unlinked and the review keeps its not-linked note', () => {
  const noLocation = { ...FETCH_AN_ITEM, objectives: [], aliases: FETCH_AN_ITEM.aliases.filter(alias => alias.kind !== 'location') };
  expect(isLinked(noLocation, 'item')).toBe(false);
  expect(isLinked(FETCH_AN_ITEM, 'item')).toBe(true);
  const aliases = jsonArg<{ name: string; createReference?: unknown }[]>(buildQuestCalls(noLocation, ANSWERS, FORM_KEYS)[2]);
  expect(aliases.find(alias => alias.name === 'Item')?.createReference).toBeUndefined();
});

it('Detects: a template whose stages, objectives, aliases or question help ids do not line up, so the quest it builds is broken or the wizard shows a help topic that does not exist', () => {
  const helpIds = WIZARD_HELP_TOPICS.map(topic => topic.id);
  for (const template of QUEST_TEMPLATES) {
    const calls = buildQuestCalls(template, sampleAnswers(template), FORM_KEYS);
    expect(calls.map(call => call.method)).toEqual(['CreateRecord', 'SetQuestStages', 'SetQuestAliases', 'SetQuestObjectives']);
    const stages = jsonArg<ParsedStage[]>(calls[1]);
    const aliases = jsonArg<{ id: number }[]>(calls[2]);
    const objectives = jsonArg<ParsedObjective[]>(calls[3]);
    const indexes = stages.map(stage => stage.index);
    expect(indexes.filter((index, i) => i > 0 && index <= indexes[i - 1])).toEqual([]);
    expect(stages.some(stage => stage.logEntries.some(entry => (entry.flags & 1) === 1))).toBe(true);
    const texts = [
      ...stages.flatMap(stage => stage.logEntries.map(entry => entry.logText)),
      ...objectives.map(objective => objective.displayText),
    ];
    expect(texts.filter(text => text.includes('{'))).toEqual([]);
    const questionHelp = template.questions.map(question => question.help);
    expect(questionHelp.filter(id => !helpIds.includes(id))).toEqual([]);
    expect(new Set(questionHelp).size).toBe(questionHelp.length);
    expect(objectives.flatMap(objective => objective.targets.map(target => target.alias)).filter(alias => aliases[alias] === undefined)).toEqual([]);
  }
});

it('Detects: the escort failure stage marked as completing the quest (flag 1) instead of failing it (flag 2), or the report stage completing before the player reports, so a dead escortee would count as a success', () => {
  expect(buildQuestCalls(ESCORT, ESCORT_ANSWERS, FORM_KEYS)[1]).toEqual({
    method: 'SetQuestStages',
    args: ['Patch.esp', NEW_RECORD, '[{"index":10,"flags":2,"logEntries":[{"flags":0,"logText":"Find Old Hannah and agree to take them to Sanctuary.","conditions":[]}]},{"index":20,"flags":0,"logEntries":[{"flags":0,"logText":"Take Old Hannah to Sanctuary.","conditions":[]}]},{"index":30,"flags":0,"logEntries":[{"flags":0,"logText":"Old Hannah reached Sanctuary. Report to Courier Bob for your reward: 50 caps.","conditions":[]}]},{"index":40,"flags":0,"logEntries":[{"flags":1,"logText":"You reported to Courier Bob. Reward: 50 caps.","conditions":[]}]},{"index":90,"flags":0,"logEntries":[{"flags":2,"logText":"Old Hannah died. The quest failed.","conditions":[]}]}]'],
  });
});

it('Detects: the two-ending template leaving one ending open (stage 40 not completing), so the player who makes the second choice would never finish the quest', () => {
  expect(buildQuestCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, FORM_KEYS)[1]).toEqual({
    method: 'SetQuestStages',
    args: ['Patch.esp', NEW_RECORD, '[{"index":10,"flags":2,"logEntries":[{"flags":0,"logText":"Talk to Courier Bob to hear your choice.","conditions":[]}]},{"index":20,"flags":0,"logEntries":[{"flags":0,"logText":"Decide between two options: Spare the raiders or Hand the raiders over.","conditions":[]}]},{"index":30,"flags":0,"logEntries":[{"flags":1,"logText":"You chose: Spare the raiders. Reward: 50 caps.","conditions":[]}]},{"index":40,"flags":0,"logEntries":[{"flags":1,"logText":"You chose: Hand the raiders over. Reward: 20 caps.","conditions":[]}]}]'],
  });
});

const TALK_ANSWERS = {
  plugin: 'Patch.esp', name: 'The Old Friend', person: 'Courier Bob', location: 'Abandoned Mill', reward: '50 caps',
};

const KILL_ANSWERS = {
  plugin: 'Patch.esp', name: 'Mill Bandit', questGiver: 'Courier Bob', target: 'Raider Boss', location: 'Abandoned Mill', reward: '50 caps',
};

it('Detects: the kill-a-target quest calls changing from what the wizard made before, because that template has no scene and must keep its exact quest calls', () => {
  expect(buildQuestCalls(KILL_A_TARGET, KILL_ANSWERS, FORM_KEYS)).toEqual([
    { method: 'CreateRecord', args: ['Patch.esp', 'QUST', { schema: true, editorId: 'Mill_Bandit' }] },
    {
      method: 'SetQuestStages',
      args: ['Patch.esp', NEW_RECORD, '[{"index":10,"flags":2,"logEntries":[{"flags":0,"logText":"Go to Abandoned Mill and find Raider Boss.","conditions":[]}]},{"index":20,"flags":0,"logEntries":[{"flags":0,"logText":"You defeated Raider Boss. Report back to Courier Bob.","conditions":[]}]},{"index":30,"flags":0,"logEntries":[{"flags":1,"logText":"You reported to Courier Bob. Reward: 50 caps.","conditions":[]}]}]'],
    },
    {
      method: 'SetQuestAliases',
      args: ['Patch.esp', NEW_RECORD, '[{"kind":"reference","id":0,"flags":null,"name":"QuestGiver","uniqueActor":"000900:Patch.esp"},{"kind":"reference","id":1,"flags":null,"name":"Target","uniqueActor":"000E00:Patch.esp"},{"kind":"location","id":2,"flags":null,"name":"Location","specificLocation":"000A00:Patch.esp"}]'],
    },
    {
      method: 'SetQuestObjectives',
      args: ['Patch.esp', NEW_RECORD, '[{"index":10,"flags":0,"displayText":"Find Raider Boss at Abandoned Mill","targets":[{"alias":2,"flags":0},{"alias":1,"flags":0}]},{"index":20,"flags":0,"displayText":"Report back to Courier Bob","targets":[{"alias":0,"flags":0}]}]'],
    },
  ]);
});

it('Detects: a fetch or kill template gaining a scene or starter dialogue, which would make the quest contain content its template never asked for', () => {
  for (const template of [FETCH_AN_ITEM, KILL_A_TARGET]) {
    expect(buildSceneCalls(template, sampleAnswers(template), {})).toEqual([]);
  }
});

const CHOICE_CONDITIONS = [
  { function: 'GetIsID', operator: '==', param1: FORM_KEYS.questGiver, value: 1 },
  { function: 'GetStage', operator: '>=', param1: NEW_RECORD, value: 10 },
  { function: 'GetStage', operator: '<=', param1: NEW_RECORD, value: 20 },
];

const choiceCalls = (i: number, prompt: string, reply: string, stage: number): BackendCall[] => [
  {
    method: 'CreateDialogueBranch',
    args: ['Patch.esp', NEW_RECORD, { editorId: `The_Raider_Deal_Choice${i + 1}_Branch`, category: 0, flags: 1 }],
    produces: `$newChoiceBranch${i}`,
  },
  {
    method: 'CreateDialogueTopic',
    args: ['Patch.esp', NEW_RECORD, {
      editorId: `The_Raider_Deal_Choice${i + 1}_Topic`, name: prompt, priority: 50, branch: `$newChoiceBranch${i}`,
      category: 0, subtype: 0, subtypeName: 'CUST',
    }],
    produces: `$newChoiceTopic${i}`,
  },
  {
    method: 'CreateInfo',
    args: ['Patch.esp', `$newChoiceTopic${i}`, {
      responses: [{ text: reply }], conditions: CHOICE_CONDITIONS, setStageOnEnd: stage,
    }],
  },
  { method: 'SetDialogueBranchStart', args: ['Patch.esp', `$newChoiceBranch${i}`, `$newChoiceTopic${i}`] },
];

it('Detects: the two-ending template making no way to finish, because neither choice line sets stage 30 or 40', () => {
  expect(buildSceneCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, FORM_KEYS)).toEqual([
    ...choiceCalls(0, 'Spare the raiders', 'Then it is done. Your reward is 50 caps.', 30),
    ...choiceCalls(1, 'Hand the raiders over', 'Then it is done. Your reward is 20 caps.', 40),
  ]);
  const conditionsJson = '[{"function":"GetIsID","operator":"==","param1":"000900:Patch.esp","value":1},{"function":"GetStage","operator":">=","param1":"$newQuest","value":10},{"function":"GetStage","operator":"<=","param1":"$newQuest","value":20}]';
  const infos = buildSceneCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, FORM_KEYS).filter(call => call.method === 'CreateInfo');
  expect(infos.map(call => JSON.stringify(call.args[2]))).toEqual([
    `{"responses":[{"text":"Then it is done. Your reward is 50 caps."}],"conditions":${conditionsJson},"setStageOnEnd":30}`,
    `{"responses":[{"text":"Then it is done. Your reward is 20 caps."}],"conditions":${conditionsJson},"setStageOnEnd":40}`,
  ]);
});

it('Detects: a choice offered by anyone but the quest giver, or at the wrong stage, because the condition must name the giver and the quest stages 10 to 20', () => {
  const infos = buildSceneCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, FORM_KEYS).filter(call => call.method === 'CreateInfo');
  expect(infos).toHaveLength(2);
  for (const info of infos) {
    const conditions = (info.args[2] as { conditions: { function: string; operator: string; param1: unknown; value: number }[] }).conditions;
    expect(conditions.filter(item => item.function === 'GetIsID').map(item => item.param1)).toEqual([FORM_KEYS.questGiver]);
    expect(conditions.filter(item => item.function === 'GetStage').map(item => [item.operator, item.param1, item.value])).toEqual([
      ['>=', NEW_RECORD, 10],
      ['<=', NEW_RECORD, 20],
    ]);
  }
});

it('Detects: the choice calls losing the quest giver, so the choice would be offered by nobody and the build would stop without a message', () => {
  expect(() => buildSceneCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, {})).toThrow('No record was picked for {questGiver}.');
  expect(() => buildSceneCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, { ...FORM_KEYS, questGiver: '' })).toThrow('No record was picked for {questGiver}.');
});

it('Detects: a template choice that sets a stage that does not exist or does not finish the quest, so the player who picks it would be stuck', () => {
  const withChoices = QUEST_TEMPLATES.filter(template => template.choices);
  expect(withChoices.map(template => template.id)).toContain('choice-two-endings');
  for (const template of withChoices) {
    const { choices } = template;
    if (!choices) continue;
    const stageIndexes = template.stages.map(stage => stage.index);
    expect(stageIndexes).toContain(choices.fromStage);
    expect(stageIndexes).toContain(choices.toStage);
    for (const option of choices.options) {
      expect(template.stages.find(stage => stage.index === option.setsStage)?.completes).toBe(true);
    }
  }
});

it('Detects: the runner sending a choice placeholder to the game as text, so the choice lines would point at nothing and the stage would never be set', async () => {
  const sequence = ['000D00:Patch.esp', '000E00:Patch.esp', '000F00:Patch.esp', '001000:Patch.esp', '001100:Patch.esp', '001200:Patch.esp', '001300:Patch.esp'];
  const madeMethods = ['CreateRecord', 'CreateDialogueBranch', 'CreateDialogueTopic', 'CreateInfo'];
  let issued = 0;
  const methods = ['CreateRecord', 'SetField', 'SetQuestStages', 'SetQuestObjectives', 'SetQuestAliases', 'CreateDialogueBranch', 'CreateDialogueTopic', 'CreateInfo', 'SetDialogueBranchStart'];
  const backend = Object.fromEntries(methods.map(name => [name, vi.fn(async () => (
    madeMethods.includes(name) ? JSON.stringify({ formKey: sequence[issued++] }) : 'ok'
  ))]));
  const run: QuestRun = { formKey: null, made: new Map() };
  await runQuestCalls(backend as unknown as Backend, buildCreateCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, FORM_KEYS), run);
  expect(backend.SetField.mock.invocationCallOrder[0]).toBeGreaterThan(backend.SetDialogueBranchStart.mock.invocationCallOrder[1]);
  expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', '000D00:Patch.esp', 'QUST\\Flags', '1');
  expect(backend.CreateDialogueTopic).toHaveBeenCalledWith('Patch.esp', '000D00:Patch.esp', expect.objectContaining({ branch: '000E00:Patch.esp' }));
  expect(backend.CreateDialogueTopic).toHaveBeenCalledWith('Patch.esp', '000D00:Patch.esp', expect.objectContaining({ branch: '001100:Patch.esp' }));
  expect(backend.CreateInfo).toHaveBeenCalledWith('Patch.esp', '000F00:Patch.esp', expect.objectContaining({
    conditions: [
      { function: 'GetIsID', operator: '==', param1: '000900:Patch.esp', value: 1 },
      { function: 'GetStage', operator: '>=', param1: '000D00:Patch.esp', value: 10 },
      { function: 'GetStage', operator: '<=', param1: '000D00:Patch.esp', value: 20 },
    ],
    setStageOnEnd: 30,
  }));
  expect(backend.CreateInfo).toHaveBeenCalledWith('Patch.esp', '001200:Patch.esp', expect.objectContaining({ setStageOnEnd: 40 }));
  expect(backend.SetDialogueBranchStart).toHaveBeenNthCalledWith(1, 'Patch.esp', '000E00:Patch.esp', '000F00:Patch.esp');
  expect(backend.SetDialogueBranchStart).toHaveBeenNthCalledWith(2, 'Patch.esp', '001100:Patch.esp', '001200:Patch.esp');
  for (const mock of Object.values(backend)) {
    expect(JSON.stringify(mock.mock.calls)).not.toContain('$new');
  }
});

it('Detects: the two-ending choice review dropping the choice lines or the giver, so the user is not shown what the wizard will create', () => {
  expect(describeSceneAndDialogue(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS)).toEqual([
    'The player can say: "Spare the raiders" or "Hand the raiders over".',
    'Courier Bob answers, and each choice ends the quest at stage 30 or 40.',
  ]);
});

it('Detects: the talk-to-someone scene and dialogue calls changing fields, order or the topic link, so the scene is written with fields the game does not read or a link to a topic not yet made', () => {
  expect(buildSceneCalls(TALK_TO_SOMEONE, TALK_ANSWERS, {})).toEqual([
    { method: 'CreateDialogueBranch', args: ['Patch.esp', NEW_RECORD, { editorId: 'The_Old_Friend_Branch' }], produces: NEW_BRANCH },
    {
      method: 'CreateDialogueTopic',
      args: ['Patch.esp', NEW_RECORD, { editorId: 'The_Old_Friend_Topic', name: 'Are you Courier Bob? I was sent to speak with you.', priority: 50, branch: NEW_BRANCH }],
      produces: NEW_TOPIC,
    },
    {
      method: 'CreateInfo',
      args: ['Patch.esp', NEW_TOPIC, { responses: [{ text: 'I have been waiting for you at Abandoned Mill.' }, { text: 'Thanks for coming. Your reward is 50 caps.' }] }],
    },
    { method: 'CreateScene', args: ['Patch.esp', NEW_RECORD, { editorId: 'The_Old_Friend_Scene' }], produces: NEW_SCENE },
    { method: 'AddScenePhase', args: ['Patch.esp', NEW_SCENE, 0, { name: 'Meet' }] },
    { method: 'AddScenePhase', args: ['Patch.esp', NEW_SCENE, 1, { name: 'Talk' }] },
    { method: 'AddSceneActor', args: ['Patch.esp', NEW_SCENE, 0] },
    { method: 'SetSceneActor', args: ['Patch.esp', NEW_SCENE, 0, { alias: 0 }] },
    { method: 'AddSceneAction', args: ['Patch.esp', NEW_SCENE, 0, 0] },
    { method: 'SetSceneAction', args: ['Patch.esp', NEW_SCENE, 0, { actorAlias: 0, startPhase: 1, endPhase: 1, topic: NEW_TOPIC }] },
  ]);
});

it('Detects: the escort scene and dialogue calls pointing the escortee action at the wrong alias or phase, so the scene would make the wrong character speak', () => {
  expect(buildSceneCalls(ESCORT, ESCORT_ANSWERS, {})).toEqual([
    { method: 'CreateDialogueBranch', args: ['Patch.esp', NEW_RECORD, { editorId: 'Safe_Passage_Branch' }], produces: NEW_BRANCH },
    {
      method: 'CreateDialogueTopic',
      args: ['Patch.esp', NEW_RECORD, { editorId: 'Safe_Passage_Topic', name: 'Do you need an escort to Sanctuary?', priority: 50, branch: NEW_BRANCH }],
      produces: NEW_TOPIC,
    },
    {
      method: 'CreateInfo',
      args: ['Patch.esp', NEW_TOPIC, { responses: [{ text: 'Yes. I will walk with you to Sanctuary.' }, { text: 'Stay close, and do not let me get hurt.' }] }],
    },
    { method: 'CreateScene', args: ['Patch.esp', NEW_RECORD, { editorId: 'Safe_Passage_Scene' }], produces: NEW_SCENE },
    { method: 'AddScenePhase', args: ['Patch.esp', NEW_SCENE, 0, { name: 'Meet' }] },
    { method: 'AddScenePhase', args: ['Patch.esp', NEW_SCENE, 1, { name: 'Walk' }] },
    { method: 'AddScenePhase', args: ['Patch.esp', NEW_SCENE, 2, { name: 'Arrive' }] },
    { method: 'AddSceneActor', args: ['Patch.esp', NEW_SCENE, 0] },
    { method: 'SetSceneActor', args: ['Patch.esp', NEW_SCENE, 0, { alias: 1 }] },
    { method: 'AddSceneAction', args: ['Patch.esp', NEW_SCENE, 0, 0] },
    { method: 'SetSceneAction', args: ['Patch.esp', NEW_SCENE, 0, { actorAlias: 1, startPhase: 0, endPhase: 0, topic: NEW_TOPIC }] },
  ]);
});

it('Detects: a scene skeleton whose actor slot is not a quest alias, whose action phase is past the last part, or whose line has an unfilled {blank}, so the scene is written broken', () => {
  for (const template of QUEST_TEMPLATES) {
    const scene = template.scene;
    if (!scene) continue;
    const slots = template.aliases.map(alias => alias.slot);
    expect(scene.actors.filter(slot => !slots.includes(slot))).toEqual([]);
    expect(scene.actions.filter(action => !scene.actors.includes(action.actor))).toEqual([]);
    expect(scene.actions.filter(action => action.phase < 0 || action.phase >= scene.phases.length)).toEqual([]);
    expect(scene.actions.some(action => action.kind === 'dialogue') && !template.dialogue).toBe(false);
    const calls = buildSceneCalls(template, sampleAnswers(template), FORM_KEYS);
    expect(calls.map(call => call.method)).toContain('CreateScene');
    expect(JSON.stringify(calls)).not.toMatch(/\{\w+\}/);
  }
});

it('Detects: the runner sending a scene or topic placeholder to the game as text instead of the form key the game returned, so the scene and its dialogue link would point at nothing', async () => {
  const keys: Record<string, string> = {
    CreateRecord: '000D00:Patch.esp', CreateDialogueBranch: '000E00:Patch.esp', CreateDialogueTopic: '000F00:Patch.esp',
    CreateInfo: '001000:Patch.esp', CreateScene: '001100:Patch.esp',
  };
  const methods = [
    'CreateRecord', 'SetField', 'SetQuestStages', 'SetQuestObjectives', 'SetQuestAliases', 'CreateScene', 'AddScenePhase', 'AddSceneActor',
    'SetSceneActor', 'AddSceneAction', 'SetSceneAction', 'CreateDialogueBranch', 'CreateDialogueTopic', 'CreateInfo',
  ];
  const backend = Object.fromEntries(methods.map(name => [name, vi.fn(async () => (
    name in keys ? JSON.stringify({ formKey: keys[name] }) : 'ok'
  ))]));
  const run: QuestRun = { formKey: null, made: new Map() };
  await runQuestCalls(backend as unknown as Backend, [
    ...buildQuestCalls(TALK_TO_SOMEONE, TALK_ANSWERS, FORM_KEYS), ...buildSceneCalls(TALK_TO_SOMEONE, TALK_ANSWERS, FORM_KEYS),
  ], run);
  expect(backend.CreateDialogueTopic).toHaveBeenCalledWith('Patch.esp', '000D00:Patch.esp', expect.objectContaining({ branch: '000E00:Patch.esp' }));
  expect(backend.CreateInfo).toHaveBeenCalledWith('Patch.esp', '000F00:Patch.esp', expect.anything());
  expect(backend.SetSceneAction).toHaveBeenCalledWith('Patch.esp', '001100:Patch.esp', 0, { actorAlias: 0, startPhase: 1, endPhase: 1, topic: '000F00:Patch.esp' });
});

it('Detects: the review sentences for Talk to someone dropping the scene parts or the reply lines, so the user is not shown what the wizard will create', () => {
  expect(describeSceneAndDialogue(TALK_TO_SOMEONE, TALK_ANSWERS)).toEqual([
    'A scene with 2 parts: Meet, then Talk.',
    'Courier Bob speaks in the Talk part.',
    'The player says: "Are you Courier Bob? I was sent to speak with you."',
    'The reply: "I have been waiting for you at Abandoned Mill." "Thanks for coming. Your reward is 50 caps."',
  ]);
});

it('Detects: the start-game flag written before the objective, alias or scene calls, so a failure later leaves a start-enabled half-built quest', () => {
  for (const template of QUEST_TEMPLATES) {
    const calls = buildCreateCalls(template, sampleAnswers(template), FORM_KEYS);
    expect(calls[calls.length - 1]).toEqual({ method: 'SetField', args: ['Patch.esp', NEW_RECORD, 'QUST\\Flags', '1'] });
    expect(calls.filter(call => call.method === 'SetField')).toHaveLength(1);
  }
});

it('Detects: the start-game flag being sent before the choice dialogue calls, so a failure in them would leave a start-enabled half-built quest', () => {
  const calls = buildCreateCalls(CHOICE_TWO_ENDINGS, CHOICE_ANSWERS, FORM_KEYS);
  const methods = calls.map(call => call.method);
  expect(calls[calls.length - 1]).toEqual({ method: 'SetField', args: ['Patch.esp', NEW_RECORD, 'QUST\\Flags', '1'] });
  expect(methods.indexOf('SetField')).toBe(methods.length - 1);
  expect(methods.lastIndexOf('CreateInfo')).toBeLessThan(methods.indexOf('SetField'));
  expect(methods.lastIndexOf('SetDialogueBranchStart')).toBeLessThan(methods.indexOf('SetField'));
});

const CREATE_KEYS: Record<string, string> = {
  CreateRecord: '000D00:Patch.esp', CreateDialogueBranch: '000E00:Patch.esp', CreateDialogueTopic: '000F00:Patch.esp',
  CreateInfo: '001000:Patch.esp', CreateScene: '001100:Patch.esp',
};
const CREATE_METHODS = [
  'CreateRecord', 'SetField', 'SetQuestStages', 'SetQuestObjectives', 'SetQuestAliases', 'CreateScene', 'AddScenePhase', 'AddSceneActor',
  'SetSceneActor', 'AddSceneAction', 'SetSceneAction', 'CreateDialogueBranch', 'CreateDialogueTopic', 'CreateInfo',
];

function createBackend(overrides: Record<string, unknown> = {}) {
  return {
    ...Object.fromEntries(CREATE_METHODS.map(name => [name, vi.fn(async () => (
      name in CREATE_KEYS ? JSON.stringify({ formKey: CREATE_KEYS[name] }) : 'ok'
    ))])),
    ...overrides,
  } as Record<string, ReturnType<typeof vi.fn>>;
}

it('Detects: the start-game flag is written only after the scene and dialogue calls all succeed, so a late failure leaves the quest not started by the game', async () => {
  const backend = createBackend();
  const run: QuestRun = { formKey: null, made: new Map() };
  await runQuestCalls(backend as unknown as Backend, buildCreateCalls(TALK_TO_SOMEONE, TALK_ANSWERS, FORM_KEYS), run);
  expect(backend.SetField.mock.invocationCallOrder[0]).toBeGreaterThan(backend.SetSceneAction.mock.invocationCallOrder[0]);
  expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATE_KEYS.CreateRecord, 'QUST\\Flags', '1');
});

it('Detects: a dialogue topic failure after the quest was staged never reaches the start-game flag, and the run keeps the made quest key', async () => {
  const backend = createBackend({
    CreateDialogueTopic: vi.fn(async () => { throw new Error('Localized plugin refuses dialogue topics.'); }),
  });
  const run: QuestRun = { formKey: null, made: new Map() };
  await expect(runQuestCalls(backend as unknown as Backend, buildCreateCalls(TALK_TO_SOMEONE, TALK_ANSWERS, FORM_KEYS), run))
    .rejects.toThrow('Localized plugin refuses dialogue topics.');
  expect(backend.SetQuestObjectives).toHaveBeenCalled();
  expect(backend.SetField).not.toHaveBeenCalled();
  expect(run.formKey).toBe(CREATE_KEYS.CreateRecord);
});
