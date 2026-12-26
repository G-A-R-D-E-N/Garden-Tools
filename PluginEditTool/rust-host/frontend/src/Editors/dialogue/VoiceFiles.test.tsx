import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import VoiceFiles from './VoiceFiles';

const FUZ = 'Sound/Voice/Patch.esp/MaleEvenToned/00000803_1.fuz';
const HKX = 'Sound/Voice/Patch.esp/MaleEvenToned/00000803_1.hkx';

function install(found: Record<string, object>) {
  const backend = {
    GetRecordsOfType: vi.fn(async () => JSON.stringify([
      { FormKey: '000010:Fallout4.esm', EditorID: 'MaleEvenToned', Plugin: 'Fallout4.esm' },
      { FormKey: '000011:Fallout4.esm', EditorID: 'FemaleCoward', Plugin: 'Fallout4.esm' },
    ])),
    GetVoicePath: vi.fn(async (_p: string, _i: string, _v: string, _l?: string, ext?: string) =>
      JSON.stringify({ paths: [ext === 'hkx' ? HKX : FUZ] })),
  };
  const nif = {
    ResolveAsset: vi.fn(async (path: string, extract: boolean) => {
      const hit = found[path];
      if (!hit) return JSON.stringify({ Found: false });
      return JSON.stringify(extract ? { ...hit, ExtractedTo: 'C:/Cache/voice.fuz' } : hit);
    }),
  };
  const audio = { PreviewSound: vi.fn(async () => JSON.stringify({ dataUrl: 'data:audio/wav;base64,AAAA' })) };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend, nif, audio } } } });
  return { backend, nif, audio };
}

const loose = { Found: true, Winner: { Kind: 'loose', Provider: 'Patch', Container: '', Inner: FUZ }, Others: [] };

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
  Reflect.deleteProperty(window, 'chrome');
});

describe('VoiceFiles', () => {
  // Detects: expected paths must come from GetVoicePath for the picked voice type and show found/missing per file.
  it('lists the expected fuz and hkx paths for the picked voice type and whether each resolves', async () => {
    const { backend } = install({ [FUZ]: loose });
    render(<VoiceFiles plugin="Patch.esp" info="000803:Patch.esp" index={0} />);
    fireEvent.click(screen.getByRole('button', { name: 'Voice files' }));
    await screen.findByRole('option', { name: 'FemaleCoward' });
    fireEvent.change(screen.getByLabelText('Voice type'), { target: { value: 'MaleEvenToned' } });
    await screen.findByText(FUZ);
    expect(backend.GetVoicePath).toHaveBeenCalledWith('Patch.esp', '000803:Patch.esp', 'MaleEvenToned', undefined, 'fuz');
    expect(backend.GetVoicePath).toHaveBeenCalledWith('Patch.esp', '000803:Patch.esp', 'MaleEvenToned', undefined, 'hkx');
    await screen.findByText('Found in Patch (loose file)');
    expect(screen.getByText('Not found')).toBeTruthy();
    expect(screen.getAllByRole('button', { name: 'Play' })).toHaveLength(1);
  });

  // Detects: play must extract the file (BA2 voice lines) and hand the decoded WAV to an Audio element.
  it('plays the resolved fuz through extraction and the sound preview', async () => {
    const play = vi.fn(async () => undefined);
    const created: string[] = [];
    vi.stubGlobal('Audio', class { constructor(src: string) { created.push(src); } play = play; });
    const { nif, audio } = install({ [FUZ]: loose });
    render(<VoiceFiles plugin="Patch.esp" info="000803:Patch.esp" index={0} />);
    fireEvent.click(screen.getByRole('button', { name: 'Voice files' }));
    await screen.findByRole('option', { name: 'FemaleCoward' });
    fireEvent.change(screen.getByLabelText('Voice type'), { target: { value: 'MaleEvenToned' } });
    fireEvent.click(await screen.findByRole('button', { name: 'Play' }));
    await waitFor(() => expect(play).toHaveBeenCalled());
    expect(nif.ResolveAsset).toHaveBeenCalledWith(FUZ, true, 50);
    expect(audio.PreviewSound).toHaveBeenCalledWith('C:/Cache/voice.fuz');
    expect(created).toEqual(['data:audio/wav;base64,AAAA']);
  });

  it('still shows the other file when one asset check fails', async () => {
    const { nif } = install({});
    nif.ResolveAsset.mockImplementation(async (path: string) => {
      if (path === HKX) throw new Error('index is busy');
      return JSON.stringify(loose);
    });
    render(<VoiceFiles plugin="Patch.esp" info="000803:Patch.esp" index={0} />);
    fireEvent.click(screen.getByRole('button', { name: 'Voice files' }));
    await screen.findByRole('option', { name: 'FemaleCoward' });
    fireEvent.change(screen.getByLabelText('Voice type'), { target: { value: 'MaleEvenToned' } });
    expect(await screen.findByText('Found in Patch (loose file)')).toBeTruthy();
    expect(screen.getByText('Could not check: index is busy')).toBeTruthy();
    expect(screen.queryByText('Checking…')).toBeNull();
  });

  // Detects: a decode failure must surface as a message instead of a silent no-op.
  it('shows the decode error when playback fails', async () => {
    const { audio } = install({ [FUZ]: loose });
    audio.PreviewSound.mockResolvedValue(JSON.stringify({ error: 'The sound could not be decoded: bad' }));
    render(<VoiceFiles plugin="Patch.esp" info="000803:Patch.esp" index={0} />);
    fireEvent.click(screen.getByRole('button', { name: 'Voice files' }));
    await screen.findByRole('option', { name: 'FemaleCoward' });
    fireEvent.change(screen.getByLabelText('Voice type'), { target: { value: 'MaleEvenToned' } });
    fireEvent.click(await screen.findByRole('button', { name: 'Play' }));
    expect((await screen.findByRole('alert')).textContent).toContain('could not be decoded');
  });
});
