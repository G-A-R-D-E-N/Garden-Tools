import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import DialogueExportPanel from './dialogue/DialogueExportPanel';
import VoiceFiles from './dialogue/VoiceFiles';
import FragmentCodeForm from './FragmentCodeForm';

const host = window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean };

describe('controls the Rust host gates', () => {
  beforeEach(() => { host.__FO4IDE_HTTP_BRIDGE__ = true; });
  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
    delete host.__FO4IDE_HTTP_BRIDGE__;
  });

  it('writes fragment code once the script, folders and code are filled in', () => {
    render(<FragmentCodeForm slots={[{ id: '0', label: 'Begin', functionName: 'Fragment_Begin' }]} initialSlot="0"
      defaultScript="TIF_000800" owner="reply" placeholder="" helpTopic="dialogue-fragment"
      folders={{ outputDir: 'out', importsDir: 'in' }} onFolders={vi.fn()} write={vi.fn(async () => true)} />);
    fireEvent.change(screen.getByLabelText('Fragment code'), { target: { value: 'SetStage(10)' } });
    expect((screen.getByRole('button', { name: 'Write fragment' }) as HTMLButtonElement).disabled).toBe(false);
  });

  it('offers lip generation for a voice line', async () => {
    const lines = [{ infoFormKey: '000803:Patch.esp', response: 1, topic: 'Hello', voiceType: 'NPCFPiper', text: 'Hi.', fuzPath: 'a.fuz' }];
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { GetVoiceReport: async () => ({ plugin: 'Patch.esp', lines }) } } } });
    render(<DialogueExportPanel plugin="Patch.esp" questFormKey="000800:Patch.esp" onImported={vi.fn()} />);
    fireEvent.click(screen.getByRole('button', { name: 'Check voice files' }));
    expect((await screen.findByRole('button', { name: 'Generate lip' }) as HTMLButtonElement).disabled).toBe(false);
  });

  it('offers dialogue export and voice lookup', () => {
    render(<><DialogueExportPanel plugin="Patch.esp" questFormKey="000800:Patch.esp" onImported={vi.fn()} />
      <VoiceFiles plugin="Patch.esp" info="000803:Patch.esp" index={0} /></>);
    expect(screen.getByRole('button', { name: 'Export tab-separated file' })).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Voice files' }) as HTMLButtonElement).disabled).toBe(false);
  });
});
