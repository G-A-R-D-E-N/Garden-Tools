import { act, cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi, describe } from 'vitest';
import QuestEditor from '../QuestEditor';
import { openQuest, openTab, stubBackend, undoButton } from './questTestHarness';

describe('StagesPane', () => {
  const scrollIntoView = vi.fn();
  const originalScrollIntoView = Element.prototype.scrollIntoView;

  beforeEach(() => { scrollIntoView.mockClear(); Element.prototype.scrollIntoView = scrollIntoView; });
  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
    Element.prototype.scrollIntoView = originalScrollIntoView;
  });

  it('Detects: a log entry with conditions opens them in the editor, and Save with no edits writes nothing', async () => {
    const condition = { function: 'GetStage', operator: '>=', param1: '000800:Patch.esp', value: 10, runOn: 'Subject' };
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: 'Find', note: '', flags: 0, conditions: [condition] }] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    fireEvent.click(await screen.findByRole('button', { name: 'Conditions (1)' }));
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(screen.queryByRole('button', { name: 'Save' })).toBeNull());
    expect(backend.SetQuestStages).not.toHaveBeenCalled();
  });

  it('Detects: editing a stage condition value and saving writes the new value in SetQuestStages, and Cancel writes nothing', async () => {
    const condition = { function: 'GetStage', operator: '>=', param1: '000800:Patch.esp', value: 10, runOn: 'Subject' };
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: 'Find', note: '', flags: 0, conditions: [condition] }] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    fireEvent.click(await screen.findByRole('button', { name: 'Conditions (1)' }));
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(backend.SetQuestStages).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Conditions (1)' }));
    fireEvent.change(document.querySelector('input.ce-cmp') as HTMLInputElement, { target: { value: '20' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])[0].logEntries[0].conditions).toEqual([{ ...condition, value: 20 }]);
  });

  it('Detects: a log entry whose conditions could not be read shows a note and no Conditions button', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: 'Find', note: '', flags: 0, conditionsUnreadable: true }] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    const panel = await screen.findByRole('tabpanel');
    expect(await within(panel).findByText(/Conditions could not be read/)).toBeTruthy();
    expect(within(panel).queryByRole('button', { name: /^Conditions/ })).toBeNull();
  });

  it('Detects: a log entry whose text is missing from the string table shows a note and keeps textMissing when a stage is saved', async () => {
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: null, flags: 0, textMissing: true, conditions: [] }] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(await screen.findByText(/Text not found in the string table/)).toBeTruthy();
    const note = screen.getByLabelText('Stage 10 log entry 1 note');
    fireEvent.change(note, { target: { value: 'Note' } });
    fireEvent.blur(note);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    const sent = JSON.parse(backend.SetQuestStages.mock.calls[0][2]);
    expect(sent[0].logEntries[0].textMissing).toBe(true);
    expect(sent[0].logEntries[0].logText).toBe('');
  });

  it('Detects: typing new log text into a log entry with textMissing clears textMissing in the payload and sends the typed text', async () => {
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: null, logTextId: 999, flags: 0, textMissing: true, conditions: [] }] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    const text = await screen.findByLabelText('Stage 10 log entry 1 text');
    fireEvent.change(text, { target: { value: 'New journal line' } });
    fireEvent.blur(text);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    const sent = JSON.parse(backend.SetQuestStages.mock.calls[0][2]);
    expect(sent[0].logEntries[0].textMissing).toBeUndefined();
    expect(sent[0].logEntries[0].logText).toBe('New journal line');
    expect(sent[0].logEntries[0].logTextId).toBe(999);
  });

  it('Detects: the Stages pane says conditions stay with their log entry when you save and where to edit them', async () => {
    stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    expect(await screen.findByText(/Conditions stay with their log entry when you save/)).toBeTruthy();
    expect(screen.getByText(/Use Conditions on a log entry to edit them/)).toBeTruthy();
  });

  it('Detects: clicking a flow chart box keeps the chart on Overview and selects that stage, then Edit in Stages scrolls its card into view', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [] },
        { index: 20, flags: 0, logEntries: [] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 20/ }));
    expect(screen.getByRole('tab', { name: /^Overview/ }).getAttribute('aria-selected')).toBe('true');
    expect(screen.getByRole('button', { name: /^Stage 20/ }).getAttribute('aria-pressed')).toBe('true');
    expect(scrollIntoView).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Edit in Stages' }));
    expect(screen.getByRole('tab', { name: /^Stages/ }).getAttribute('aria-selected')).toBe('true');
    expect(screen.getByRole('group', { name: 'Stage 20 flags' }).closest('.quest-card')?.classList.contains('quest-card-selected')).toBe(true);
    expect(screen.getByRole('group', { name: 'Stage 10 flags' }).closest('.quest-card')?.classList.contains('quest-card-selected')).toBe(false);
    expect(scrollIntoView).toHaveBeenCalledTimes(1);
  });

  it('Detects: Edit in Stages on the already selected stage scrolls its card into view again', async () => {
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [] },
        { index: 20, flags: 0, logEntries: [] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 20/ }));
    fireEvent.click(screen.getByRole('button', { name: 'Edit in Stages' }));
    expect(scrollIntoView).toHaveBeenCalledTimes(1);
    openTab('Overview');
    fireEvent.click(screen.getByRole('button', { name: 'Edit in Stages' }));
    expect(scrollIntoView).toHaveBeenCalledTimes(2);
  });

  it('Detects: the + next step button on a flow chart box saves the stages with a new stage after it', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: '+ next step' }));
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2]).map((item: { index: number }) => item.index)).toEqual([10, 20]);
    expect(await screen.findByRole('complementary', { name: 'Stage 20 details' })).toBeTruthy();
  });

  it('Detects: editing the journal text in the flow chart panel saves it, and Undo writes the old text back', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    const journal = await screen.findByLabelText('Stage 10 journal text');
    fireEvent.change(journal, { target: { value: 'Meet at the dock' } });
    fireEvent.blur(journal);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])[0].logEntries[0].logText).toBe('Meet at the dock');
    await waitFor(() => expect(undoButton().disabled).toBe(false));
    fireEvent.click(undoButton());
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(2));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[1][2])[0].logEntries[0].logText).toBe('Find the courier');
  });

  it('Detects: the Completes the quest checkbox in the flow chart panel saves the flag on the first log entry', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    const outcome = await screen.findByRole('group', { name: 'Stage 10 outcome' });
    fireEvent.click(within(outcome).getByRole('checkbox', { name: 'Completes the quest' }));
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])[0].logEntries[0].flags).toBe(1);
    await waitFor(() => expect((within(screen.getByRole('group', { name: 'Stage 10 outcome' }))
      .getByRole('checkbox', { name: 'Completes the quest' }) as HTMLInputElement).checked).toBe(true));
  });

  it('Detects: Remove step names the objective that is kept and saves nothing until it is confirmed', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Remove step' }));
    expect(screen.getByText(/Objective 10 is NOT removed/)).toBeTruthy();
    expect(backend.SetQuestStages).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Keep stage 10' }));
    expect(screen.getByRole('button', { name: 'Remove step' })).toBeTruthy();
    expect(backend.SetQuestStages).not.toHaveBeenCalled();
  });

  it('Detects: confirming Remove step saves an empty stage list and closes the panel', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Remove step' }));
    fireEvent.click(screen.getByRole('button', { name: 'Yes, remove stage 10' }));
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])).toEqual([]);
    expect(screen.queryByRole('complementary', { name: 'Stage 10 details' })).toBeNull();
  });

  it('Detects: a second stage edit is written only after the first ends, and it does not hide that the first failed', async () => {
    let reject: (error: Error) => void = () => undefined;
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: 'First', note: '', flags: 0 }] },
        { index: 20, flags: 0, logEntries: [{ logText: 'Second', note: '', flags: 0 }] },
      ] })),
      SetQuestStages: vi.fn<(...args: string[]) => Promise<string>>()
        .mockImplementationOnce(() => new Promise<string>((_, fail) => { reject = fail; }))
        .mockResolvedValue('ok'),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    for (const [stage, text] of [[10, 'Changed one'], [20, 'Changed two']] as const) {
      fireEvent.click(await screen.findByRole('button', { name: new RegExp(`^Stage ${stage}`) }));
      const journal = await screen.findByLabelText(`Stage ${stage} journal text`);
      fireEvent.change(journal, { target: { value: text } });
      fireEvent.blur(journal);
    }
    expect(backend.SetQuestStages).toHaveBeenCalledTimes(1);
    await act(async () => { reject(new Error('Native rejected the save')); });
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(2));
    const written = backend.SetQuestStages.mock.calls[1][2];
    expect(written).toContain('Changed two');
    expect(written).not.toContain('Changed one');
    expect(document.body.textContent).toContain('Native rejected the save');
  });

  it('Detects: a next step added while a save is pending is still selected', async () => {
    let finish: (reply: string) => void = () => undefined;
    const backend = stubBackend({
      SetQuestStages: vi.fn<(...args: string[]) => Promise<string>>()
        .mockImplementationOnce(() => new Promise<string>(resolve => { finish = resolve; }))
        .mockResolvedValue('ok'),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    const journal = await screen.findByLabelText('Stage 10 journal text');
    fireEvent.change(journal, { target: { value: 'Changed' } });
    fireEvent.blur(journal);
    fireEvent.click(screen.getByRole('button', { name: '+ next step' }));
    expect(backend.SetQuestStages).toHaveBeenCalledTimes(1);
    await act(async () => { finish('ok'); });
    expect(await screen.findByRole('complementary', { name: 'Stage 20 details' })).toBeTruthy();
  });

  it('Detects: a rejected stage save does not drop the stage it tried to remove from the next save', async () => {
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: 'First', note: '', flags: 0 }] },
        { index: 20, flags: 0, logEntries: [{ logText: 'Second', note: '', flags: 0 }] },
      ] })),
      SetQuestStages: vi.fn<(...args: string[]) => Promise<string>>()
        .mockRejectedValueOnce(new Error('Native rejected the save'))
        .mockResolvedValue('ok'),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 20/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Remove step' }));
    fireEvent.click(screen.getByRole('button', { name: 'Yes, remove stage 20' }));
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    const journal = await screen.findByLabelText('Stage 10 journal text');
    fireEvent.change(journal, { target: { value: 'Changed' } });
    fireEvent.blur(journal);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(2));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[1][2]).map((item: { index: number }) => item.index)).toEqual([10, 20]);
  });

  it('Detects: changing the outcome of a log entry with no journal text does not write an empty log text', async () => {
    const backend = stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [{ index: 10, flags: 0, logEntries: [{ logText: '', note: '', flags: 0, conditions: [] }] }] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    const outcome = await screen.findByRole('group', { name: 'Stage 10 log entry 1 outcome' });
    fireEvent.click(within(outcome).getByRole('checkbox', { name: 'Completes the quest' }));
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])[0].logEntries[0]).toEqual({ flags: 1, conditions: [] });
  });

  it('Detects: an added log entry can be undone on the Rust host, and Undo writes the list without it', async () => {
    const host = window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean };
    host.__FO4IDE_HTTP_BRIDGE__ = true;
    try {
      const backend = stubBackend();
      render(<QuestEditor onBack={() => {}} envLoads={0} />);
      await openQuest();
      openTab('Stages');
      fireEvent.click(await screen.findByRole('button', { name: 'Add log entry' }));
      await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
      expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])[0].logEntries).toHaveLength(2);
      await waitFor(() => expect(undoButton().disabled).toBe(false));
      fireEvent.click(undoButton());
      await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(2));
      expect(JSON.parse(backend.SetQuestStages.mock.calls[1][2])[0].logEntries.map((entry: { logText: string }) => entry.logText))
        .toEqual(['Find the courier']);
    } finally {
      delete host.__FO4IDE_HTTP_BRIDGE__;
    }
  });

  it('Detects: an edited stage log entry is written, and Undo writes the old text back and shows it again', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    const logText = await screen.findByLabelText('Stage 10 log entry 1 text');
    fireEvent.change(logText, { target: { value: 'Find the courier at the gate' } });
    fireEvent.blur(logText);
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[0][2])[0].logEntries[0].logText).toBe('Find the courier at the gate');
    await waitFor(() => expect(undoButton().disabled).toBe(false));
    fireEvent.click(undoButton());
    await waitFor(() => expect(backend.SetQuestStages).toHaveBeenCalledTimes(2));
    expect(JSON.parse(backend.SetQuestStages.mock.calls[1][2])[0].logEntries[0].logText).toBe('Find the courier');
    await waitFor(() => expect((screen.getByLabelText('Stage 10 log entry 1 text') as HTMLInputElement).value)
      .toBe('Find the courier'));
  });

  it('Detects: Hide chart collapses the flow chart, keeps the selected stage and the stage list, and Show chart brings the boxes back', async () => {
    stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    fireEvent.click(await screen.findByRole('button', { name: /^Stage 10/ }));
    const hide = screen.getByRole('button', { name: 'Hide chart' });
    expect(hide.getAttribute('aria-expanded')).toBe('true');
    fireEvent.click(hide);
    expect(screen.queryByRole('button', { name: /^Stage 10/ })).toBeNull();
    expect(screen.getByLabelText('Stage 10 log entry 1 text')).toBeTruthy();
    const show = screen.getByRole('button', { name: 'Show chart' });
    expect(show.getAttribute('aria-expanded')).toBe('false');
    fireEvent.click(show);
    expect(screen.getByRole('button', { name: /^Stage 10/ }).getAttribute('aria-pressed')).toBe('true');
    expect(screen.getByRole('button', { name: 'Hide chart' }).getAttribute('aria-expanded')).toBe('true');
  });

  it('Detects: a long log entry shows its whole text in a multi-line textarea instead of cutting it off', async () => {
    const long = "Diamond City is the largest settlement in the Commonwealth. It's the place to find the courier before the market closes.";
    stubBackend({
      GetQuestStages: vi.fn(async () => JSON.stringify({ stages: [
        { index: 10, flags: 0, logEntries: [{ logText: long, note: '', flags: 0 }] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Stages');
    const logText = await screen.findByLabelText('Stage 10 log entry 1 text');
    expect(logText.tagName).toBe('TEXTAREA');
    expect((logText as HTMLTextAreaElement).value).toBe(long);
  });
});

describe('ObjectivesPane', () => {
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  it('offers no undo after a removal on the Rust host, which cannot rebuild the removed row', async () => {
    const host = window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean };
    host.__FO4IDE_HTTP_BRIDGE__ = true;
    try {
      const backend = stubBackend();
      render(<QuestEditor onBack={() => {}} envLoads={0} />);
      await openQuest();
      openTab('Objectives');
      const text = await screen.findByLabelText('Objective 10 text');
      fireEvent.change(text, { target: { value: 'Meet the courier' } });
      fireEvent.blur(text);
      await waitFor(() => expect(undoButton().disabled).toBe(false));
      fireEvent.click(screen.getByRole('button', { name: 'Remove objective 20' }));
      await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(2));
      await waitFor(() => expect(undoButton().disabled).toBe(true));
    } finally {
      delete host.__FO4IDE_HTTP_BRIDGE__;
    }
  });

  it('Detects: an edited objective text is written, and Undo writes the old text back and shows it again', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Objectives');
    const text = await screen.findByLabelText('Objective 10 text');
    fireEvent.change(text, { target: { value: 'Meet the courier' } });
    fireEvent.blur(text);
    await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestObjectives.mock.calls[0][2])[0].displayText).toBe('Meet the courier');
    await waitFor(() => expect(undoButton().disabled).toBe(false));
    fireEvent.click(undoButton());
    await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(2));
    expect(JSON.parse(backend.SetQuestObjectives.mock.calls[1][2])[0].displayText).toBe('Locate the courier at the docks');
    await waitFor(() => expect((screen.getByLabelText('Objective 10 text') as HTMLInputElement).value)
      .toBe('Locate the courier at the docks'));
  });

  it('Detects: an objective with null text and textMissing shows a note and opens with empty text', async () => {
    stubBackend({
      GetQuestObjectives: vi.fn(async () => JSON.stringify({ objectives: [
        { index: 10, flags: 0, displayText: null, textMissing: true, targets: [] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    expect(await screen.findByText(/Text not found in the string table/)).toBeTruthy();
    expect((screen.getByLabelText('Objective 10 text') as HTMLTextAreaElement).value).toBe('');
  });

  it('Detects: renumbering an objective with textMissing clears textMissing in the payload, so the native setter does not keep the old text ID for the new number', async () => {
    const backend = stubBackend({
      GetQuestObjectives: vi.fn(async () => JSON.stringify({ objectives: [
        { index: 10, flags: 0, displayText: null, textMissing: true, targets: [] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    await screen.findByText(/Text not found in the string table/);
    const number = screen.getByLabelText('Objective 10 number');
    fireEvent.change(number, { target: { value: '11' } });
    fireEvent.blur(number);
    await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(1));
    const sent = JSON.parse(backend.SetQuestObjectives.mock.calls[0][2]);
    expect(sent[0].index).toBe(11);
    expect(sent[0].textMissing).toBeUndefined();
    expect(sent[0].displayText).toBe('');
  });

  it('Detects: typing new text into an objective with textMissing clears textMissing in the payload and sends the typed text', async () => {
    const backend = stubBackend({
      GetQuestObjectives: vi.fn(async () => JSON.stringify({ objectives: [
        { index: 10, flags: 0, displayText: null, textMissing: true, targets: [] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    const text = await screen.findByLabelText('Objective 10 text');
    fireEvent.change(text, { target: { value: 'Meet the courier' } });
    fireEvent.blur(text);
    await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(1));
    const sent = JSON.parse(backend.SetQuestObjectives.mock.calls[0][2]);
    expect(sent[0].textMissing).toBeUndefined();
    expect(sent[0].displayText).toBe('Meet the courier');
  });

  it('Detects: two objectives with the same number show an inline warning and SetQuestObjectives is not called', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Objectives');
    const number = await screen.findByLabelText('Objective 20 number');
    fireEvent.change(number, { target: { value: '10' } });
    fireEvent.blur(number);
    expect(await screen.findByText(/same number \(10\)/)).toBeTruthy();
    expect(backend.SetQuestObjectives).not.toHaveBeenCalled();
  });
});

describe('AliasesPane', () => {
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  it('Detects: clearing a collection alias flags box sends 0, and a flagless collection still sends no flags key', async () => {
    const backend = stubBackend({
      GetQuestAliases: vi.fn(async () => JSON.stringify({ aliases: [
        { kind: 'collection', entries: [{ id: 0 }], name: 'Crew', flags: 2 },
        { kind: 'collection', entries: [{ id: 1 }], name: 'Guards' },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    const flags = await screen.findByLabelText('Alias 0 flags');
    fireEvent.change(flags, { target: { value: '' } });
    fireEvent.blur(flags);
    await waitFor(() => expect(backend.SetQuestAliases).toHaveBeenCalledTimes(1));
    const [cleared, flagless] = JSON.parse(backend.SetQuestAliases.mock.calls[0][2]);
    expect(cleared.flags).toBe(0);
    expect('flags' in flagless).toBe(false);
  });

  it('Detects: switching an alias to collection with no entries is blocked, so native never receives an empty collection', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    fireEvent.change(await screen.findByLabelText('Alias 0 kind'), { target: { value: 'collection' } });
    expect((await screen.findByRole('alert')).textContent).toContain('needs at least one entry');
    expect((screen.getByLabelText('Alias 0 kind') as HTMLSelectElement).value).toBe('reference');
    expect(backend.SetQuestAliases).not.toHaveBeenCalled();
  });

  it('Detects: the Aliases pane says saving keeps fill rules, keywords and items, which the editor cannot show or edit', async () => {
    stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    expect(await screen.findByText(/Fill rules, keywords and items are kept when you save/)).toBeTruthy();
  });

  it('Detects: Save in an alias Conditions editor with no edits writes nothing', async () => {
    const condition = { function: 'GetIsID', operator: '==', param1: '000800:Patch.esp', value: 1, runOn: 'Subject' };
    const backend = stubBackend({
      GetQuestAliases: vi.fn(async () => JSON.stringify({ aliases: [
        { kind: 'reference', id: 0, name: 'Courier', flags: 0, conditions: [condition] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    fireEvent.click(await screen.findByRole('button', { name: 'Conditions (1)' }));
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(screen.queryByRole('button', { name: 'Save' })).toBeNull());
    expect(backend.SetQuestAliases).not.toHaveBeenCalled();
  });

  it('Detects: editing an alias condition value and saving writes the new value in SetQuestAliases, and Cancel writes nothing', async () => {
    const condition = { function: 'GetIsID', operator: '==', param1: '000800:Patch.esp', value: 1, runOn: 'Subject' };
    const backend = stubBackend({
      GetQuestAliases: vi.fn(async () => JSON.stringify({ aliases: [
        { kind: 'reference', id: 0, name: 'Courier', flags: 0, conditions: [condition] },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    fireEvent.click(await screen.findByRole('button', { name: 'Conditions (1)' }));
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect(backend.SetQuestAliases).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Conditions (1)' }));
    fireEvent.change(document.querySelector('input.ce-cmp') as HTMLInputElement, { target: { value: '0' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(backend.SetQuestAliases).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestAliases.mock.calls[0][2])[0].conditions).toEqual([{ ...condition, value: 0 }]);
  });

  it('Detects: an alias whose conditions could not be read shows a note and no Conditions button', async () => {
    stubBackend({
      GetQuestAliases: vi.fn(async () => JSON.stringify({ aliases: [
        { kind: 'reference', id: 0, name: 'Courier', flags: 0, conditionsUnreadable: true },
      ] })),
    });
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    const panel = await screen.findByRole('tabpanel');
    expect(await within(panel).findByText(/Conditions could not be read/)).toBeTruthy();
    expect(within(panel).queryByRole('button', { name: /^Conditions/ })).toBeNull();
  });

  it('Detects: an edited alias name is written, and Undo writes the old name back and shows it again', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    const name = await screen.findByLabelText('Alias 0 name');
    fireEvent.change(name, { target: { value: 'Courier Ann' } });
    fireEvent.blur(name);
    await waitFor(() => expect(backend.SetQuestAliases).toHaveBeenCalledTimes(1));
    expect(JSON.parse(backend.SetQuestAliases.mock.calls[0][2])).toEqual([{ kind: 'reference', id: 0, name: 'Courier Ann', flags: 0 }]);
    await waitFor(() => expect(undoButton().disabled).toBe(false));
    fireEvent.click(undoButton());
    await waitFor(() => expect(backend.SetQuestAliases).toHaveBeenCalledTimes(2));
    expect(JSON.parse(backend.SetQuestAliases.mock.calls[1][2])).toEqual([{ kind: 'reference', id: 0, name: 'Courier', flags: 0 }]);
    await waitFor(() => expect((screen.getByLabelText('Alias 0 name') as HTMLInputElement).value).toBe('Courier'));
  });
});

describe('FragmentsPane', () => {
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  it('Detects: a second script write is sent, and Undo resends the previous actions for the same stage and log entry', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Fragments');
    fireEvent.change(await screen.findByLabelText('Script name'), { target: { value: 'QF_Courier_0010' } });
    fireEvent.change(screen.getByLabelText('Script output folder'), { target: { value: 'C:/Out' } });
    fireEvent.change(screen.getByLabelText('Script imports folder'), { target: { value: 'C:/Game/Scripts' } });
    fireEvent.change(screen.getByLabelText('Action 1 number'), { target: { value: '20' } });
    fireEvent.click(screen.getByRole('button', { name: 'Write script function' }));
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(1));
    fireEvent.change(screen.getByLabelText('Action 1 number'), { target: { value: '30' } });
    fireEvent.click(screen.getByRole('button', { name: 'Write script function' }));
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(2));
    await waitFor(() => expect(undoButton().disabled).toBe(false));
    fireEvent.click(undoButton());
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(3));
    expect(JSON.parse(String(backend.SetQuestFragment.mock.calls[1][7]))).toEqual([{ kind: 'stage', value: 30 }]);
    expect(JSON.parse(String(backend.SetQuestFragment.mock.calls[2][7]))).toEqual([{ kind: 'stage', value: 20 }]);
    expect(backend.SetQuestFragment.mock.calls[2].slice(0, 7)).toEqual(
      ['Patch.esp', '000800:Patch.esp', 0, 0, 'QF_Courier_0010', 'C:/Out', 'C:/Game/Scripts']);
  });

  it('Detects: a code action sends its Papyrus text and kmyQuest type, and the write waits for code to be typed', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Fragments');
    fireEvent.change(await screen.findByLabelText('Script name'), { target: { value: 'QF_Courier_0010' } });
    fireEvent.change(screen.getByLabelText('Script output folder'), { target: { value: 'C:/Out' } });
    fireEvent.change(screen.getByLabelText('Script imports folder'), { target: { value: 'C:/Game/Scripts' } });
    fireEvent.change(screen.getByLabelText('Action 1 kind'), { target: { value: 'code' } });
    expect(screen.queryByLabelText('Action 1 number')).toBeNull();
    const write = screen.getByRole('button', { name: 'Write script function' }) as HTMLButtonElement;
    expect(write.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Action 1 code'), { target: { value: 'kmyQuest.StartTimer(5.0)' } });
    fireEvent.change(screen.getByLabelText('Action 1 kmyQuest type'), { target: { value: ' CourierScript ' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add action' }));
    expect(write.disabled).toBe(false);
    fireEvent.click(write);
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(1));
    expect(JSON.parse(String(backend.SetQuestFragment.mock.calls[0][7]))).toEqual([
      { kind: 'code', code: 'kmyQuest.StartTimer(5.0)', kmyQuest: 'CourierScript' },
      { kind: 'stage', value: 0 },
    ]);
  });

  it('Detects: the typed script form and the write history survive switching to another tab and back', async () => {
    const backend = stubBackend();
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Fragments');
    fireEvent.change(await screen.findByLabelText('Script name'), { target: { value: 'QF_Courier_0010' } });
    fireEvent.change(screen.getByLabelText('Script output folder'), { target: { value: 'C:/Out' } });
    fireEvent.change(screen.getByLabelText('Script imports folder'), { target: { value: 'C:/Game/Scripts' } });
    openTab('Stages');
    openTab('Fragments');
    expect((screen.getByLabelText('Script name') as HTMLInputElement).value).toBe('QF_Courier_0010');
    fireEvent.click(screen.getByRole('button', { name: 'Write script function' }));
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(1));
    fireEvent.click(screen.getByRole('button', { name: 'Write script function' }));
    await waitFor(() => expect(backend.SetQuestFragment).toHaveBeenCalledTimes(2));
    await waitFor(() => expect(undoButton().disabled).toBe(false));
  });
});

describe('queued quest list edits', () => {
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  it('preserves rapid edits to separate objectives in successive writes', async () => {
    let finish!: (value: string) => void;
    const backend = stubBackend();
    backend.SetQuestObjectives.mockImplementationOnce(() => new Promise(resolve => { finish = resolve; }));
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Objectives');
    const first = await screen.findByLabelText('Objective 10 text');
    const second = screen.getByLabelText('Objective 20 text');
    fireEvent.change(first, { target: { value: 'First update' } });
    fireEvent.blur(first);
    fireEvent.change(second, { target: { value: 'Second update' } });
    fireEvent.blur(second);
    expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(1);
    await act(async () => finish('ok'));
    await waitFor(() => expect(backend.SetQuestObjectives).toHaveBeenCalledTimes(2));
    const saved = JSON.parse(backend.SetQuestObjectives.mock.calls[1][2]);
    expect(saved.map((item: { displayText: string }) => item.displayText)).toEqual(['First update', 'Second update']);
  });

  it('preserves rapid edits to one alias in successive writes', async () => {
    let finish!: (value: string) => void;
    const backend = stubBackend();
    backend.SetQuestAliases.mockImplementationOnce(() => new Promise(resolve => { finish = resolve; }));
    render(<QuestEditor onBack={() => {}} envLoads={0} />);
    await openQuest();
    openTab('Aliases');
    const name = await screen.findByLabelText('Alias 0 name');
    const flags = screen.getByLabelText('Alias 0 flags');
    fireEvent.change(name, { target: { value: 'Updated' } });
    fireEvent.blur(name);
    fireEvent.change(flags, { target: { value: '4' } });
    fireEvent.blur(flags);
    expect(backend.SetQuestAliases).toHaveBeenCalledTimes(1);
    await act(async () => finish('ok'));
    await waitFor(() => expect(backend.SetQuestAliases).toHaveBeenCalledTimes(2));
    const saved = JSON.parse(backend.SetQuestAliases.mock.calls[1][2]);
    expect(saved[0]).toEqual(expect.objectContaining({ name: 'Updated', flags: 4 }));
  });
});
