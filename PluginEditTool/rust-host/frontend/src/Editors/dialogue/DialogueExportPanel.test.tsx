import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import DialogueExportPanel from './DialogueExportPanel';
import { voiceFound, type VoiceLine } from './dialogueExportModel';

const QUEST = '000800:Patch.esp';
const line = (over: Partial<VoiceLine>): VoiceLine => ({
  infoFormKey: '000803:Patch.esp', response: 1, topic: 'Hello', speaker: 'Piper', voiceType: 'NPCFPiper', text: 'Hi.',
  fuzPath: 'Sound\\Voice\\Patch.esp\\NPCFPiper\\00000803_1.fuz', wavPath: '', fuzFound: true, wavFound: false, lipFound: false, ...over,
});

const downloads: { name: string; blob: Blob }[] = [];

beforeEach(() => {
  downloads.length = 0;
  let blob: Blob | null = null;
  vi.stubGlobal('URL', Object.assign(URL, { createObjectURL: (b: Blob) => { blob = b; return 'blob:x'; }, revokeObjectURL: () => {} }));
  vi.spyOn(HTMLAnchorElement.prototype, 'click').mockImplementation(function (this: HTMLAnchorElement) {
    downloads.push({ name: this.download, blob: blob as unknown as Blob });
  });
});
afterEach(() => { cleanup(); vi.unstubAllGlobals(); vi.restoreAllMocks(); });

function stub(backend: Record<string, unknown>) {
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend } } });
}

it('exports the quest and downloads the text', async () => {
  const ExportDialogue = vi.fn(async () => JSON.stringify({ plugin: 'Patch.esp', text: 'LINE ID\tX\n', rows: 3, missingVoice: 2 }));
  stub({ ExportDialogue });
  render(<DialogueExportPanel plugin="Patch.esp" questFormKey={QUEST} onImported={() => {}} />);
  fireEvent.click(screen.getByRole('button', { name: 'Export tab-separated file' }));
  await screen.findByText(/Exported 3 lines to dialogueExport_Patch.esp_000800.txt. 2 without a voice file./);
  expect(ExportDialogue).toHaveBeenCalledWith('Patch.esp', QUEST);
  expect(downloads[0].name).toBe('dialogueExport_Patch.esp_000800.txt');
  expect(await downloads[0].blob.text()).toBe('LINE ID\tX\n');
});

it('exports the whole plugin with an empty quest scope', async () => {
  const ExportDialogue = vi.fn(async () => ({ plugin: 'Patch.esp', text: '', rows: 1, missingVoice: 0 }));
  stub({ ExportDialogue });
  render(<DialogueExportPanel plugin="Patch.esp" questFormKey={QUEST} onImported={() => {}} />);
  fireEvent.click(screen.getByRole('radio', { name: 'Whole plugin' }));
  fireEvent.click(screen.getByRole('button', { name: 'Export tab-separated file' }));
  await screen.findByText(/Exported 1 line to dialogueExport_Patch.esp.txt/);
  expect(ExportDialogue).toHaveBeenCalledWith('Patch.esp', '');
});

it('previews an import, then applies it and refreshes', async () => {
  const ImportDialogue = vi.fn(async (_p: string, _t: string, apply: boolean) => JSON.stringify({
    applied: 2, unchanged: 1, errors: ['line 3: the row has too few columns'], staged: apply,
    issues: [{ line: 4, message: 'unknown TOPICINFO' }],
  }));
  const onImported = vi.fn();
  stub({ ImportDialogue });
  render(<DialogueExportPanel plugin="Patch.esp" questFormKey={QUEST} onImported={onImported} />);
  const file = new File(['LINE ID\tTOPICINFO\n'], 'edited.txt', { type: 'text/plain' });
  fireEvent.change(screen.getByLabelText('Dialogue export file'), { target: { files: [file] } });
  await screen.findByText(/2 lines would change, 1 unchanged, 2 skipped/);
  expect(screen.getByText('Line 4: unknown TOPICINFO')).toBeTruthy();
  expect(screen.getByText('line 3: the row has too few columns')).toBeTruthy();
  expect(ImportDialogue).toHaveBeenCalledTimes(1);
  expect(ImportDialogue.mock.calls[0][2]).toBe(false);
  expect(onImported).not.toHaveBeenCalled();
  fireEvent.click(screen.getByRole('button', { name: 'Apply import' }));
  await waitFor(() => expect(onImported).toHaveBeenCalledTimes(1));
  expect(ImportDialogue).toHaveBeenLastCalledWith('Patch.esp', 'LINE ID\tTOPICINFO\n', true);
  await screen.findByText(/Imported 2 changed lines from edited.txt/);
});

it('disables apply when nothing would change', async () => {
  stub({ ImportDialogue: vi.fn(async () => ({ applied: 0, unchanged: 5, errors: [], staged: false, issues: [] })) });
  render(<DialogueExportPanel plugin="Patch.esp" questFormKey={QUEST} onImported={() => {}} />);
  fireEvent.change(screen.getByLabelText('Dialogue export file'), { target: { files: [new File(['x'], 'a.txt')] } });
  await screen.findByText(/0 lines would change/);
  expect((screen.getByRole('button', { name: 'Apply import' }) as HTMLButtonElement).disabled).toBe(true);
});

it('shows an import failure', async () => {
  stub({ ImportDialogue: vi.fn(async () => { throw new Error('missing TOPICINFO column'); }) });
  render(<DialogueExportPanel plugin="Patch.esp" questFormKey={QUEST} onImported={() => {}} />);
  fireEvent.change(screen.getByLabelText('Dialogue export file'), { target: { files: [new File(['x'], 'a.txt')] } });
  expect((await screen.findByRole('alert')).textContent).toContain('missing TOPICINFO column');
});

it('lists voice files with missing ones marked and generates a lip', async () => {
  const lines = [line({}), line({ infoFormKey: '000804:Patch.esp', fuzFound: false, fuzPath: 'Sound\\Voice\\Patch.esp\\NPCFPiper\\00000804_1.fuz' })];
  const GenerateLip = vi.fn(async () => JSON.stringify({ fileName: '00000804_1.lip', lipBase64: 'AQID', frames: 90, seconds: 2.5, durationSource: 'estimated' }));
  const GetVoiceReport = vi.fn(async () => JSON.stringify({ plugin: 'Patch.esp', lines }));
  stub({ GetVoiceReport, GenerateLip });
  render(<DialogueExportPanel plugin="Patch.esp" questFormKey={QUEST} onImported={() => {}} />);
  fireEvent.click(screen.getByRole('button', { name: 'Check voice files' }));
  await screen.findByText(/2 lines, 1 missing a voice file/);
  expect(GetVoiceReport).toHaveBeenCalledWith('Patch.esp', QUEST);
  expect(screen.getAllByText('Missing')).toHaveLength(1);
  expect(screen.getAllByText('Found')).toHaveLength(1);
  fireEvent.click(screen.getAllByRole('button', { name: 'Generate lip' })[1]);
  await screen.findByText(/Saved 00000804_1.lip: 90 frames for 2.5 s \(estimated\)/);
  expect(GenerateLip).toHaveBeenCalledWith('Patch.esp', '000804:Patch.esp', 1, 0);
  expect(downloads[0].name).toBe('00000804_1.lip');
  expect(Array.from(new Uint8Array(await downloads[0].blob.arrayBuffer()))).toEqual([1, 2, 3]);
});

it('counts a WAV with a LIP as voice present', () => {
  expect(voiceFound(line({ fuzFound: false, wavFound: true, lipFound: true }))).toBe(true);
  expect(voiceFound(line({ fuzFound: false, wavFound: true, lipFound: false }))).toBe(false);
});
