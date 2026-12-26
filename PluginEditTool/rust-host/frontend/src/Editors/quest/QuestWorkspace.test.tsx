import { cleanup, fireEvent, render, screen, waitFor, within, act, renderHook } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi, describe } from 'vitest';
import QuestEditor from '../QuestEditor';
import { QuestWorkspace, CheckPanel } from './QuestWorkspace';
import { EMPTY_FORM } from './questModel';
import { openQuest, openTab, QUEST, stubBackend } from './questTestHarness';
import {
  type QuestSnapshot, CHECK_LIMIT, parseStages,
} from './questModel';
import { BACKEND_TIMEOUT_MS, TIMEOUT_TEXT, useQuestCheck } from './questHooks';

describe('QuestWorkspace', () => {
  const scrollIntoView = vi.fn();

  const THREE_STAGES = {
    stages: [
      { index: 10, flags: 0, logEntries: [{ logText: 'Find the courier', note: '', flags: 0 }] },
      { index: 20, flags: 0, logEntries: [{ logText: 'Talk to her', note: '', flags: 1 }] },
      { index: 30, flags: 0, logEntries: [{ logText: 'Leave', note: '', flags: 0 }] },
    ],
  };

  const tabCount = (name: RegExp) => screen.getByRole('tab', { name }).querySelector('.editor-tab-count')?.textContent ?? null;

  beforeEach(() => { scrollIntoView.mockClear(); Element.prototype.scrollIntoView = scrollIntoView; });
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  it('Detects: switching tabs shows only the chosen section, and the other sections are hidden', async () => {
    stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await screen.findByRole('button', { name: /^Stage 10/ });
    expect(screen.getByRole('tabpanel', { name: /^Overview/ }).querySelector('.quest-flow')).toBeTruthy();
    expect(screen.getAllByRole('tabpanel')).toHaveLength(1);
    openTab('Objectives');
    const objectives = screen.getByRole('tabpanel', { name: /^Objectives/ });
    expect(await within(objectives).findByLabelText('Objective 10 text')).toBeTruthy();
    expect(screen.queryByRole('tabpanel', { name: /^Overview/ })).toBeNull();
    expect(screen.queryByRole('button', { name: 'Hide chart' })).toBeNull();
    openTab('Aliases');
    expect(await screen.findByRole('button', { name: 'Add alias' })).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Add objective' })).toBeNull();
    openTab('Fragments');
    expect(screen.getByRole('tabpanel', { name: /^Fragments/ })).toBeTruthy();
    expect(screen.queryByRole('tabpanel', { name: /^Aliases/ })).toBeNull();
  });

  it('Detects: Edit in Stages on the chart detail panel opens the Stages tab with that stage selected and scrolled into view', async () => {
    stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 20/ }));
    expect(screen.getByRole('tab', { name: /^Overview/ }).getAttribute('aria-selected')).toBe('true');
    expect(scrollIntoView).not.toHaveBeenCalled();
    fireEvent.click(within(screen.getByRole('complementary', { name: 'Stage 20 details' })).getByRole('button', { name: 'Edit in Stages' }));
    const stages = screen.getByRole('tabpanel', { name: /^Stages/ });
    expect(screen.getByRole('tab', { name: /^Stages/ }).getAttribute('aria-selected')).toBe('true');
    expect(within(stages).getByRole('group', { name: 'Stage 20 flags' }).closest('.quest-card')?.classList.contains('quest-card-selected')).toBe(true);
    expect(within(stages).getByRole('group', { name: 'Stage 10 flags' }).closest('.quest-card')?.classList.contains('quest-card-selected')).toBe(false);
    expect(scrollIntoView).toHaveBeenCalledTimes(1);
  });

  it('Detects: the tab counts reflect the stages, objectives and aliases of the quest, and Fragments has no count', async () => {
    stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await waitFor(() => expect(tabCount(/^Stages/)).toBe('3'));
    expect(tabCount(/^Objectives/)).toBe('2');
    expect(tabCount(/^Aliases/)).toBe('1');
    expect(tabCount(/^Fragments/)).toBeNull();
    expect(screen.getByRole('tab', { name: /^Overview/ }).querySelector('.editor-tab-count')).toBeNull();
  });

  it('Detects: Overview shows a problem badge and a problem count once a check finds problems', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)),
      CheckQuest: vi.fn(async () => JSON.stringify([
        { Code: 'unresolved_link', Severity: 'error', FormKey: QUEST, Subrecord: 'ALID', Message: 'Alias link is broken' },
      ])),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(screen.getByRole('tab', { name: /^Overview/ }).textContent).not.toContain('problem');
    await waitFor(() => expect((screen.getByRole('button', { name: 'Check this quest' }) as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByRole('button', { name: 'Check this quest' }));
    expect(await screen.findByText(/^1 problem found$/)).toBeTruthy();
    expect(screen.getByRole('tab', { name: /^Overview/ }).textContent).toContain('problem');
    expect(screen.getByLabelText('Quest summary').textContent).toContain('3 stages');
  });

  it('Detects: the chosen tab stays selected after an edit, and a different quest starts on Overview', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)) });
    const view = render(<QuestWorkspace key="first" formKey={QUEST} plugin="Patch.esp" fragmentForm={EMPTY_FORM} onFragmentFormChange={() => {}} />);
    await screen.findByText(`Editing ${QUEST}`);
    openTab('Stages');
    const logText = await screen.findByLabelText('Stage 10 log entry 1 text');
    fireEvent.change(logText, { target: { value: 'Find the courier at the gate' } });
    fireEvent.blur(logText);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(screen.getByRole('tab', { name: /^Stages/ }).getAttribute('aria-selected')).toBe('true');
    view.rerender(<QuestWorkspace key="second" formKey="000900:Patch.esp" plugin="Patch.esp" fragmentForm={EMPTY_FORM} onFragmentFormChange={() => {}} />);
    await screen.findByText('Editing 000900:Patch.esp');
    expect(screen.getByRole('tab', { name: /^Overview/ }).getAttribute('aria-selected')).toBe('true');
  });

  it('Detects: after the game environment loads again, the picked quest is read again from the new load instead of showing the old data', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)) });
    const view = render(<QuestEditor onBack={() => {}} envLoads={1} />);
    await openQuest();
    const readsBefore = backend.GetQuestStages.mock.calls.length;
    view.rerender(<QuestEditor onBack={() => {}} envLoads={2} />);
    await waitFor(() => expect(backend.GetQuestStages.mock.calls.length).toBeGreaterThan(readsBefore));
    expect(await screen.findByText(`Editing ${QUEST}`)).toBeTruthy();
  });

  it('Detects: Papyrus code typed in the Fragments form is still there after the game environment loads again', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)) });
    const view = render(<QuestEditor onBack={() => {}} envLoads={1} />);
    await openQuest();
    openTab('Fragments');
    fireEvent.change(screen.getByLabelText('Script name'), { target: { value: 'QF_Courier_0010' } });
    fireEvent.change(screen.getByLabelText('Action 1 kind'), { target: { value: 'code' } });
    fireEvent.change(screen.getByLabelText('Action 1 code'), { target: { value: 'kmyQuest.StartTimer(5.0)' } });
    const readsBefore = backend.GetQuestStages.mock.calls.length;
    view.rerender(<QuestEditor onBack={() => {}} envLoads={2} />);
    await waitFor(() => expect(backend.GetQuestStages.mock.calls.length).toBeGreaterThan(readsBefore));
    await screen.findByText(`Editing ${QUEST}`);
    openTab('Fragments');
    expect((screen.getByLabelText('Script name') as HTMLInputElement).value).toBe('QF_Courier_0010');
    expect((screen.getByLabelText('Action 1 code') as HTMLTextAreaElement).value).toBe('kmyQuest.StartTimer(5.0)');
  });

  it('Detects: Check this quest started from another tab switches to Overview, where the check results appear', async () => {
    stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(THREE_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await screen.findByRole('button', { name: /^Stage 10/ });
    openTab('Stages');
    await waitFor(() => expect((screen.getByRole('button', { name: 'Check this quest' }) as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByRole('button', { name: 'Check this quest' }));
    expect(screen.getByRole('tab', { name: /^Overview/ }).getAttribute('aria-selected')).toBe('true');
    expect(await screen.findByText('No problems found.')).toBeTruthy();
  });

  it('Detects: a failed quest read shows its error instead of staying in the loading state', async () => {
    stubBackend({ GetQuestAliases: vi.fn(async () => { throw new Error('VMAD is truncated'); }) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(await screen.findByText('VMAD is truncated')).toBeTruthy();
    expect(screen.queryByText('Loading the quest...')).toBeNull();
  });

  it('Detects: the quest picker searches only quests with the typed text, and the picked quest shows its stage, objective and alias text', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    fireEvent.click(screen.getByRole('button', { name: 'Choose quest' }));
    fireEvent.change(screen.getByPlaceholderText(/Search EditorID or FormID/), { target: { value: 'Courier' } });
    await waitFor(() => expect(backend.SearchRecords).toHaveBeenLastCalledWith('Courier', 'QUST'));
    fireEvent.click(await screen.findByText(QUEST));
    await screen.findByText(`Editing ${QUEST}`);
    openTab('Stages');
    expect((await screen.findByLabelText('Stage 10 log entry 1 text') as HTMLTextAreaElement).value).toBe('Find the courier');
    openTab('Objectives');
    expect((screen.getByLabelText('Objective 10 text') as HTMLTextAreaElement).value).toBe('Locate the courier at the docks');
    openTab('Aliases');
    expect((screen.getByLabelText('Alias 0 name') as HTMLInputElement).value).toBe('Courier');
  });

  it('Detects: a failed stage read shows its error instead of staying in the loading state', async () => {
    stubBackend({ GetQuestStages: vi.fn(async () => { throw new Error('stage data is truncated'); }) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(await screen.findByText('stage data is truncated')).toBeTruthy();
    expect(screen.queryByText('Loading the quest...')).toBeNull();
  });
});

describe('QuestReadOnly', () => {
  const originalScrollIntoView = Element.prototype.scrollIntoView;

  beforeEach(() => { Element.prototype.scrollIntoView = vi.fn(); });
  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
    Element.prototype.scrollIntoView = originalScrollIntoView;
  });

  async function settlePluginList(backend: ReturnType<typeof stubBackend>) {
    await waitFor(() => expect(backend.GetEditablePlugins).toHaveBeenCalled());
    await act(async () => { await new Promise(resolve => setTimeout(resolve, 0)); });
  }

  it('Detects: a game-file quest shows the read-only banner and keeps every tab button enabled', async () => {
    const backend = stubBackend({ GetEditablePlugins: vi.fn(async () => '["Other.esp"]') });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(await screen.findByText(/Patch\.esp is a game file and cannot be changed/)).toBeTruthy();
    await settlePluginList(backend);
    for (const name of [/^Overview/, /^Stages/, /^Objectives/, /^Aliases/, /^Fragments/]) {
      expect(screen.getByRole('tab', { name }).matches(':disabled')).toBe(false);
    }
  });

  it('Detects: a game-file quest disables the objective text and number fields', async () => {
    stubBackend({ GetEditablePlugins: vi.fn(async () => '["Other.esp"]') });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await screen.findByText(/is a game file and cannot be changed/);
    openTab('Objectives');
    expect((screen.getByLabelText('Objective 10 text') as HTMLTextAreaElement).matches(':disabled')).toBe(true);
    expect((screen.getByLabelText('Objective 10 number') as HTMLInputElement).matches(':disabled')).toBe(true);
    expect(screen.getByRole('button', { name: 'Add objective' }).matches(':disabled')).toBe(true);
  });

  it('Detects: a game-file quest disables the stage log text, and the flow chart keeps box selection and Check this quest enabled', async () => {
    stubBackend({ GetEditablePlugins: vi.fn(async () => '["Other.esp"]') });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await screen.findByText(/is a game file and cannot be changed/);
    expect(screen.getByRole('button', { name: 'Check this quest' }).matches(':disabled')).toBe(false);
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    expect(screen.getByRole('button', { name: /^Stage 10/ }).matches(':disabled')).toBe(false);
    expect(screen.getByRole('button', { name: '+ next step' }).matches(':disabled')).toBe(true);
    expect(screen.getByRole('button', { name: 'Remove step' }).matches(':disabled')).toBe(true);
    expect((screen.getByLabelText('Stage 10 journal text') as HTMLTextAreaElement).matches(':disabled')).toBe(true);
    openTab('Stages');
    expect((screen.getByLabelText('Stage 10 log entry 1 text') as HTMLTextAreaElement).matches(':disabled')).toBe(true);
  });

  it('Detects: a writable quest shows no read-only banner and keeps the objective text enabled', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await settlePluginList(backend);
    openTab('Objectives');
    expect(screen.queryByText(/is a game file and cannot be changed/)).toBeNull();
    expect((screen.getByLabelText('Objective 10 text') as HTMLTextAreaElement).matches(':disabled')).toBe(false);
  });

  it('Detects: a game-file quest disables the stage and alias Conditions buttons', async () => {
    stubBackend({
      GetEditablePlugins: vi.fn(async () => '["Other.esp"]'),
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, startUp: true, logEntries: [{ logText: 'Find the courier', flags: 0, note: '', conditions: [] }] },
      ] })),
      GetQuestAliases: vi.fn(async () => JSON.stringify({ aliases: [
        { kind: 'reference', id: 0, name: 'Courier', flags: 0, conditions: [] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await screen.findByText(/is a game file and cannot be changed/);
    openTab('Stages');
    const stageButtons = await screen.findAllByRole('button', { name: 'Conditions (0)' });
    expect(stageButtons.length).toBeGreaterThan(0);
    for (const button of stageButtons) expect(button.matches(':disabled')).toBe(true);
    openTab('Aliases');
    const aliasButtons = await screen.findAllByRole('button', { name: 'Conditions (0)' });
    expect(aliasButtons.length).toBeGreaterThan(0);
    for (const button of aliasButtons) expect(button.matches(':disabled')).toBe(true);
  });
});

describe('CheckPanel', () => {
  const scrollIntoView = vi.fn();

  const TWO_STAGES = {
    stages: [
      { index: 10, flags: 0, logEntries: [{ logText: 'Find the courier', note: '', flags: 0 }] },
      { index: 20, flags: 0, logEntries: [{ logText: 'Done', note: '', flags: 1 }] },
    ],
  };
  const BRANCH = '000810:Patch.esp';
  const OUT_OF_DATE = 'This list is out of date. Check this quest again.';
  const PLUGIN = 'Patch.esp';
  const EMPTY_SNAPSHOT: QuestSnapshot = { stages: [], objectives: [], aliases: [], jumps: [], fragmentScripts: [] };
  const questRow = (subrecord: string, message: string) =>
    JSON.stringify([{ Code: 'unresolved_link', Severity: 'error', FormKey: QUEST, Subrecord: subrecord, Message: message }]);
  const deferredReply = () => {
    let resolve: (raw: string) => void = () => {};
    const promise = new Promise<string>(done => { resolve = done; });
    return { promise, resolve };
  };

  const checkButton = () => screen.getByRole('button', { name: 'Check this quest' }) as HTMLButtonElement;
  const runCheck = async () => {
    await waitFor(() => expect(checkButton().disabled).toBe(false));
    fireEvent.click(checkButton());
  };

  beforeEach(() => { scrollIntoView.mockClear(); Element.prototype.scrollIntoView = scrollIntoView; });
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); vi.useRealTimers(); });

  it('Detects: Check this quest stays disabled, with the reason shown, until the quest has loaded', async () => {
    stubBackend({ GetQuestStages: vi.fn(() => new Promise<string>(() => {})) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(checkButton().disabled).toBe(true);
    expect(screen.getByText('Wait for the quest to load.')).toBeTruthy();
  });

  it('Detects: while the record check runs the panel says it is checking, and the result replaces that text when the check ends', async () => {
    let finish: (raw: string) => void = () => {};
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      CheckQuest: vi.fn(() => new Promise<string>(resolve => { finish = resolve; })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    expect(await screen.findByText('Checking this quest...')).toBeTruthy();
    finish('[]');
    expect(await screen.findByText('No problems found.')).toBeTruthy();
    expect(screen.queryByText('Checking this quest...')).toBeNull();
  });

  it('Detects: the counts header matches the list, and errors are listed before warnings even when the record checker reports a warning first', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      GetDialogue: vi.fn(async () => JSON.stringify({ branches: [{ formKey: BRANCH }], topics: [] })),
      CheckQuest: vi.fn(async () => JSON.stringify([
        { Code: 'dialogue_branch_category_invalid', Severity: 'warning', FormKey: BRANCH, Message: 'Branch category is invalid' },
        { Code: 'unresolved_link', Severity: 'error', FormKey: QUEST, Subrecord: 'ALID', Message: 'Alias link is broken' },
      ])),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    const list = await screen.findByRole('list', { name: 'Problems found' });
    expect(screen.getByText('1 error')).toBeTruthy();
    expect(screen.getByText('1 warning')).toBeTruthy();
    expect(within(list).getAllByRole('listitem').map(item => item.querySelector('.quest-check-text')?.textContent))
      .toEqual(['Alias link is broken', 'Branch category is invalid']);
  });

  it('Detects: a dialogue finding shows its record id as copyable text, so the record can still be found by hand', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      GetDialogue: vi.fn(async () => JSON.stringify({ branches: [{ formKey: BRANCH }], topics: [] })),
      CheckQuest: vi.fn(async () => JSON.stringify([
        { Code: 'dialogue_branch_category_invalid', Severity: 'error', FormKey: BRANCH, Message: 'Branch category is invalid' },
      ])),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    const list = await screen.findByRole('list', { name: 'Problems found' });
    expect(within(list).getByText(BRANCH).tagName).toBe('CODE');
  });

  it('Detects: a quest with no problems shows the No problems found state with the time it was checked', async () => {
    stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    expect(await screen.findByText('No problems found.')).toBeTruthy();
    expect(screen.getByText('0 errors')).toBeTruthy();
    expect(screen.getByText('0 warnings')).toBeTruthy();
    expect(screen.getByText(/^Checked at /)).toBeTruthy();
  });

  it('Detects: the quest check calling the whole-load-order CheckForErrors instead of the quest-scoped CheckQuest', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    await screen.findByText('No problems found.');
    expect(backend.CheckQuest).toHaveBeenCalledWith(PLUGIN, QUEST, CHECK_LIMIT);
    expect(backend.CheckForErrors).not.toHaveBeenCalled();
  });

  it('Detects: Show stage on a stage finding selects that stage in the flow chart and the stage list', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [...TWO_STAGES.stages, { index: 30, flags: 0, logEntries: [] }] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    fireEvent.click(await screen.findByRole('button', { name: 'Show stage 30' }));
    expect(screen.getByRole('tab', { name: /^Stages/ }).getAttribute('aria-selected')).toBe('true');
    expect(screen.getByRole('button', { name: /^Stage 30/, hidden: true }).getAttribute('aria-pressed')).toBe('true');
    expect(screen.getByRole('group', { name: 'Stage 30 flags' }).closest('.quest-card')?.classList.contains('quest-card-selected')).toBe(true);
    expect(document.activeElement?.id).toBe('quest-stages-title');
  });

  it('Detects: Show the objectives pane on an objective finding moves focus to that pane', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      GetQuestObjectives: vi.fn(async () => JSON.stringify({
        objectives: [{ index: 10, flags: 0, displayText: 'Locate the courier', targets: [{ alias: 7, flags: 0, aliasName: '' }] }],
      })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    fireEvent.click(await screen.findByRole('button', { name: 'Show the objectives pane' }));
    expect(document.activeElement?.id).toBe('quest-objectives-title');
  });

  it('Detects: a rejected record check shows a friendly error with its details, instead of an uncaught exception', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      CheckQuest: vi.fn(async () => { throw new Error('Native check crashed'); }),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    expect(await screen.findByText('Checking this quest failed.')).toBeTruthy();
    expect(screen.getByText('Details: Native check crashed')).toBeTruthy();
    expect(document.querySelector('.quest-check-counts')).toBeNull();
    expect(screen.getByLabelText('Quest summary').textContent).toContain('Check not finished');
  });

  it('Detects: a record check reply that is not JSON shows the friendly error and stops the checking text, instead of hanging or crashing', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      CheckQuest: vi.fn(async () => 'not json'),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    expect(await screen.findByText('Checking this quest failed.')).toBeTruthy();
    expect(screen.getByText('Details: The game record check returned a result the editor could not read.')).toBeTruthy();
    expect(screen.queryByText('Checking this quest...')).toBeNull();
  });

  it('Detects: a saved stage makes the check results out of date, and checking again clears that line', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    await screen.findByText('No problems found.');
    expect(screen.queryByText(OUT_OF_DATE)).toBeNull();
    const logText = await screen.findByLabelText('Stage 10 log entry 1 text');
    fireEvent.change(logText, { target: { value: 'Find the courier at the gate' } });
    fireEvent.blur(logText);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(await screen.findByText(OUT_OF_DATE)).toBeTruthy();
    await runCheck();
    await waitFor(() => expect(screen.queryByText(OUT_OF_DATE)).toBeNull());
    expect(screen.getByText('No problems found.')).toBeTruthy();
  });

  it('Detects: a slow first record check that finishes after a second run started is dropped, so the second run result is the one shown', async () => {
    const first = deferredReply();
    const second = deferredReply();
    stubBackend({ CheckQuest: vi.fn().mockReturnValueOnce(first.promise).mockReturnValueOnce(second.promise) });
    const { result } = renderHook(() => useQuestCheck(PLUGIN, QUEST, EMPTY_SNAPSHOT));
    act(() => result.current.run());
    act(() => result.current.run());
    await act(async () => { second.resolve(questRow('ALID', 'Second run finding')); });
    await waitFor(() => expect(result.current.result?.findings.map(finding => finding.message)).toEqual(['Second run finding']));
    await act(async () => {
      first.resolve(questRow('ALID', 'First run finding'));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(result.current.result?.findings.map(finding => finding.message)).toEqual(['Second run finding']);
    expect(result.current.running).toBe(false);
  });

  it('Detects: an edit saved while the record check is still running marks the result out of date when it arrives', async () => {
    let finish: (raw: string) => void = () => {};
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      CheckQuest: vi.fn(() => new Promise<string>(resolve => { finish = resolve; })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    expect(await screen.findByText('Checking this quest...')).toBeTruthy();
    const logText = await screen.findByLabelText('Stage 10 log entry 1 text');
    fireEvent.change(logText, { target: { value: 'Find the courier at the gate' } });
    fireEvent.blur(logText);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    finish('[]');
    expect(await screen.findByText('No problems found.')).toBeTruthy();
    expect(screen.getByText(OUT_OF_DATE)).toBeTruthy();
  });

  it('Detects: Show the aliases pane on an alias finding moves focus to that pane', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      CheckQuest: vi.fn(async () => questRow('ALID', 'Alias link is broken')),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    fireEvent.click(await screen.findByRole('button', { name: 'Show the aliases pane' }));
    expect(document.activeElement?.id).toBe('quest-aliases-title');
  });

  it('Detects: Show the fragments pane on a script finding moves focus to that pane', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)),
      CheckQuest: vi.fn(async () => questRow('VMAD', 'Fragment script is broken')),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    fireEvent.click(await screen.findByRole('button', { name: 'Show the fragments pane' }));
    expect(document.activeElement?.id).toBe('quest-fragments-title');
  });

  it('Detects: a saved objective makes the check results out of date, so the list is not presented as current', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    await screen.findByText('No problems found.');
    const text = await screen.findByLabelText('Objective 10 text');
    fireEvent.change(text, { target: { value: 'Locate the courier at the gate' } });
    fireEvent.blur(text);
    await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(1));
    expect(await screen.findByText(OUT_OF_DATE)).toBeTruthy();
  });

  it('Detects: a saved alias makes the check results out of date, so the list is not presented as current', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    await screen.findByText('No problems found.');
    const name = await screen.findByLabelText('Alias 0 name');
    fireEvent.change(name, { target: { value: 'Courier North' } });
    fireEvent.blur(name);
    await waitFor(() => expect(backend.SetQuestAliases).toHaveBeenCalledTimes(1));
    expect(await screen.findByText(OUT_OF_DATE)).toBeTruthy();
  });

  it('Detects: a written script function makes the check results out of date, because the fragment jumps are read again', async () => {
    const backend = stubBackend({ GetQuestStages: vi.fn(async () => JSON.stringify(TWO_STAGES)) });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await runCheck();
    await screen.findByText('No problems found.');
    openTab('Fragments');
    fireEvent.change(screen.getByLabelText('Script name'), { target: { value: 'QF_Courier_0010' } });
    fireEvent.change(screen.getByLabelText('Script output folder'), { target: { value: 'C:/Out' } });
    fireEvent.change(screen.getByLabelText('Script imports folder'), { target: { value: 'C:/Imports' } });
    fireEvent.click(screen.getByRole('button', { name: 'Write script function' }));
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(1));
    expect(await screen.findByText(OUT_OF_DATE)).toBeTruthy();
  });

  const LOCAL_WARNING = 'No stage completes or fails the quest, so the quest can never finish.';
  const LOCAL_SNAPSHOT: QuestSnapshot = {
    stages: parseStages({ stages: [{ index: 10, flags: 0, logEntries: [{ logText: 'Find the courier', note: '', flags: 0 }] }] }),
    objectives: [],
    aliases: [],
    jumps: [],
    fragmentScripts: [],
  };

  function CheckHarness() {
    const check = useQuestCheck(PLUGIN, QUEST, LOCAL_SNAPSHOT);
    return (
      <>
        <button type="button" onClick={check.run}>Start check</button>
        <CheckPanel result={check.result} running={check.running} error={check.error} outOfDate={check.outOfDate}
          onOpen={() => {}} onRetry={check.run} />
      </>
    );
  }

  const startCheck = () => fireEvent.click(screen.getByRole('button', { name: 'Start check' }));
  const elapse = (ms: number) => act(async () => { vi.advanceTimersByTime(ms); });

  it('Detects: unmounting while a backend check is pending cancels its timeout, so the timer cannot update state afterwards', async () => {
    vi.useFakeTimers();
    const error = vi.spyOn(console, 'error').mockImplementation(() => {});
    try {
      stubBackend({ CheckQuest: vi.fn(() => new Promise<string>(() => {})) });
      const view = render(<CheckHarness />);
      startCheck();
      view.unmount();
      await act(async () => { vi.advanceTimersByTime(BACKEND_TIMEOUT_MS + 1); });
      expect(error).not.toHaveBeenCalled();
    } finally {
      error.mockRestore();
    }
  });

  it('Detects: a backend that never answers ends the check after the timeout, with the timeout message, the local rows and a Retry button', async () => {
    vi.useFakeTimers();
    stubBackend({ CheckQuest: vi.fn(() => new Promise<string>(() => {})) });
    render(<CheckHarness />);
    startCheck();
    expect(screen.getByText('Checking this quest...')).toBeTruthy();
    expect(screen.getByText(LOCAL_WARNING)).toBeTruthy();
    await elapse(BACKEND_TIMEOUT_MS);
    expect(screen.queryByText('Checking this quest...')).toBeNull();
    expect(screen.getByText(TIMEOUT_TEXT)).toBeTruthy();
    expect(screen.getByText(LOCAL_WARNING)).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Retry' })).toBeTruthy();
    expect(document.querySelector('.quest-check-counts')).toBeNull();
  });

  it('Detects: Retry after a timed-out check calls the backend again and shows the checking state while it runs', async () => {
    vi.useFakeTimers();
    const check = vi.fn(() => new Promise<string>(() => {}));
    stubBackend({ CheckQuest: check });
    render(<CheckHarness />);
    startCheck();
    await elapse(BACKEND_TIMEOUT_MS);
    fireEvent.click(screen.getByRole('button', { name: 'Retry' }));
    expect(check).toHaveBeenCalledTimes(2);
    expect(screen.queryByText(TIMEOUT_TEXT)).toBeNull();
    expect(screen.getByText('Checking this quest...')).toBeTruthy();
  });

  it('Detects: a scene lookup that never answers also ends in the timeout message, so the check cannot wait on it forever', async () => {
    vi.useFakeTimers();
    stubBackend({
      CheckQuest: vi.fn(async () => '[]'),
      GetReferencedBy: vi.fn(async () => JSON.stringify([{ Plugin: PLUGIN, FormKey: '000900:Patch.esp', EditorID: '', Type: 'SCEN' }])),
      GetScene: vi.fn(() => new Promise<string>(() => {})),
    });
    render(<CheckHarness />);
    startCheck();
    await elapse(BACKEND_TIMEOUT_MS);
    expect(screen.getByText(TIMEOUT_TEXT)).toBeTruthy();
    expect(screen.getByText(LOCAL_WARNING)).toBeTruthy();
  });

  it('Detects: a rejected backend call shows its error next to the local rows and stops the checking state', async () => {
    stubBackend({ CheckQuest: vi.fn(async () => { throw new Error('Native check crashed'); }) });
    render(<CheckHarness />);
    startCheck();
    expect(await screen.findByText('Checking this quest failed.')).toBeTruthy();
    expect(screen.getByText('Details: Native check crashed')).toBeTruthy();
    expect(screen.getByText(LOCAL_WARNING)).toBeTruthy();
    expect(screen.queryByText('Checking this quest...')).toBeNull();
  });

  it('Detects: a malformed backend reply shows its readable error and does not leave the checking state, for an object reply and for a null reply', async () => {
    for (const reply of [JSON.stringify({ rows: [] }), null]) {
      stubBackend({ CheckQuest: vi.fn(async () => reply) });
      const view = render(<CheckHarness />);
      startCheck();
      expect(await screen.findByText('Checking this quest failed.')).toBeTruthy();
      expect(screen.getByText('Details: The game record check returned a result the editor could not read.')).toBeTruthy();
      expect(screen.queryByText('Checking this quest...')).toBeNull();
      view.unmount();
    }
  });
});

describe('QuestUndoPersistence', () => {
  const originalScrollIntoView = Element.prototype.scrollIntoView;

  beforeEach(() => { Element.prototype.scrollIntoView = vi.fn(); });
  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
    Element.prototype.scrollIntoView = originalScrollIntoView;
  });

  it('keeps quest undo history until the queued write succeeds and retains it on failure', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    const logText = await screen.findByLabelText('Stage 10 log entry 1 text');
    fireEvent.change(logText, { target: { value: 'Updated journal line' } });
    fireEvent.blur(logText);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));

    let rejectUndo!: (reason: Error) => void;
    backend.SetQuestStages.mockImplementationOnce(() => new Promise((_, reject) => { rejectUndo = reject; }));
    const undo = screen.getByRole('button', { name: 'Undo' }) as HTMLButtonElement;
    const redo = screen.getByRole('button', { name: 'Redo' }) as HTMLButtonElement;
    expect(undo.disabled).toBe(false);
    expect(redo.disabled).toBe(true);

    fireEvent.click(undo);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(2));
    expect(undo.disabled).toBe(true);
    expect(redo.disabled).toBe(true);

    await act(async () => { rejectUndo(new Error('stage write failed')); });
    expect(await screen.findByText('stage write failed')).toBeTruthy();
    expect(undo.disabled).toBe(false);
    expect(redo.disabled).toBe(true);

    fireEvent.click(undo);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(3));
    await waitFor(() => expect(redo.disabled).toBe(false));
  });
});
