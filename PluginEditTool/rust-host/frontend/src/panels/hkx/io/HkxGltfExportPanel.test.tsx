import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxHost } from '../../../core/backend';
import HkxGltfExportPanel from './HkxGltfExportPanel';
import { exportGltfAnimation, type GltfExportResult } from './hkxWriteClient';

const exported: GltfExportResult = {
  saved: true, output: 'C:\\out\\walk.glb', overwrote: false, bytes: 2048,
  report: {
    bones: 4, animated: 3, frames: 31, frame_rate: 30, duration: 1, annotations_written: 2, annotations_skipped: 1,
    float_tracks: 0, root_motion: true,
  },
};

const hostWith = (reply: unknown) =>
  ({ ExportGltfAnimation: vi.fn(async () => JSON.stringify(reply)) } as unknown as HkxHost);

const fill = (label: string, value: string) => fireEvent.change(screen.getByLabelText(label), { target: { value } });

afterEach(() => cleanup());

describe('HkxGltfExportPanel', () => {
  it('sends the arguments in RPC order and reports what the export holds', async () => {
    const host = hostWith(exported);
    render(<HkxGltfExportPanel host={host} skeletonPath={'C:\\t\\skeleton.hkx'} clipPath={'C:\\t\\walk.hkx'} disabled={false} />);
    fill('Output glb path', 'C:\\out\\walk.glb');
    fill('Exported animation name', 'Walk');
    fireEvent.click(screen.getByText('Export glb'));
    await waitFor(() => expect(screen.getByRole('status')).toBeTruthy());
    expect(host.ExportGltfAnimation).toHaveBeenCalledWith(
      'C:\\t\\walk.hkx', 'C:\\t\\skeleton.hkx', 'C:\\out\\walk.glb', 'Walk', false);
    const text = screen.getByRole('status').textContent ?? '';
    expect(text).toContain('3 of 4 bones animated');
    expect(text).toContain('(1 unreadable ones left out)');
    expect(text).toContain('root motion baked into the root bone');
  });

  it('shows the host refusal text unchanged', async () => {
    const refusal = 'AdditiveClip: the clip is additive.';
    render(<HkxGltfExportPanel host={hostWith({ error: refusal })} skeletonPath="s.hkx" clipPath="c.hkx" disabled={false} />);
    fill('Output glb path', 'o.glb');
    fireEvent.click(screen.getByText('Export glb'));
    await waitFor(() => expect(screen.getByRole('alert')).toBeTruthy());
    expect(screen.getByRole('alert').textContent).toBe(refusal);
  });

  it('names the inputs of a result that answers after the header clip changed', async () => {
    let answer: (json: string) => void = () => {};
    const host = { ExportGltfAnimation: vi.fn(() => new Promise<string>(resolve => { answer = resolve; })) } as unknown as HkxHost;
    const panel = (clipPath: string) => <HkxGltfExportPanel host={host} skeletonPath="s.hkx" clipPath={clipPath} disabled={false} />;
    const { rerender } = render(panel('walk.hkx'));
    fill('Output glb path', 'o.glb');
    fireEvent.click(screen.getByText('Export glb'));
    rerender(panel('run.hkx'));
    answer(JSON.stringify(exported));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('For walk.hkx with s.hkx: '));
  });

  it('refuses before calling the host when a path is missing', async () => {
    const host = hostWith(exported);
    await expect(exportGltfAnimation(host, {
      clipPath: 'a', skeletonPath: 'b', outputPath: ' ', name: '', overwrite: false,
    })).rejects.toThrow('Pick the output .glb first.');
    expect(host.ExportGltfAnimation).not.toHaveBeenCalled();
  });
});
