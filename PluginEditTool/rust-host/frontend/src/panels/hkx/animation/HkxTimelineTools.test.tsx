import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxHost } from '../../../core/backend';
import HkxTimelineTools from './HkxTimelineTools';

const reply = (saved: boolean) => ({
  source: 'abc123', ops: 1, bytes: 100, saved, frame_count: 3, duration: 2, track_count: 2, motion: 'default',
  annotation_tracks: [{ name: 'Root', annotations: 1 }],
  report: { annotations_dropped: 2, resampled: false, position_error: 0, rotation_error: 0, scale_error: 0 },
});

afterEach(() => cleanup());

describe('HkxTimelineTools', () => {
  it('previews first, then saves against the previewed source hash', async () => {
    const ClipEdit = vi.fn(async (_p: string, _o: unknown[], out: string) => JSON.stringify(reply(out !== '')));
    render(<HkxTimelineTools host={{ ClipEdit } as unknown as HkxHost} initialPath="C:/clip.hkx" disabled={false} />);
    expect((screen.getByText('Save edit') as HTMLButtonElement).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Output path'), { target: { value: 'C:/out.hkx' } });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Preview: 3 frames'));
    expect(screen.getByRole('status').textContent).toContain('2 dropped');
    expect(ClipEdit.mock.calls[0][2]).toBe('');
    fireEvent.click(screen.getByText('Save edit'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Saved: 3 frames'));
    expect(ClipEdit.mock.calls[1]).toEqual(['C:/clip.hkx', '[{"op":"trim","first":0,"last":1}]', 'C:/out.hkx',
      'abc123', false, null]);
    fireEvent.click(screen.getByText('Preview edit'));
    const saveButton = () => screen.getByText('Save edit') as HTMLButtonElement;
    await waitFor(() => expect(saveButton().disabled).toBe(false));
    fireEvent.click(screen.getByLabelText('Replace an existing file'));
    expect(saveButton().disabled).toBe(true);
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(saveButton().disabled).toBe(false));
    fireEvent.change(screen.getByLabelText('Clip storage'), { target: { value: 'spline' } });
    expect(saveButton().disabled).toBe(true);
  });

  it('shows the host refusal and refuses malformed ops before calling the host', async () => {
    const ClipEdit = vi.fn(async () => JSON.stringify({ error: 'op 0 refused: BadRange' }));
    render(<HkxTimelineTools host={{ ClipEdit } as unknown as HkxHost} initialPath="C:/clip.hkx" disabled={false} />);
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('BadRange'));
    fireEvent.change(screen.getByLabelText('Edit ops'), { target: { value: '[oops' } });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('not valid JSON'));
    expect(ClipEdit).toHaveBeenCalledTimes(1);
  });

  it('says the host build cannot edit a clip instead of showing an unchanged one', async () => {
    render(<HkxTimelineTools host={{} as HkxHost} initialPath="C:/clip.hkx" disabled={false} />);
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('cannot edit an animation clip'));
  });

  it('resyncs a skeleton or clip picked after the tab mounted and drops the preview of the old one', async () => {
    const host = { ClipEdit: vi.fn(async () => JSON.stringify(reply(false))) } as unknown as HkxHost;
    const saveButton = () => screen.getByText('Save edit') as HTMLButtonElement;
    const { rerender } = render(<HkxTimelineTools host={host} initialPath="C:/clip.hkx" disabled={false} />);
    expect((screen.getByLabelText('Mirror skeleton path') as HTMLInputElement).value).toBe('');
    rerender(<HkxTimelineTools host={host} initialPath="C:/clip.hkx" initialSkeletonPath="C:/rig.hkx" disabled={false} />);
    expect((screen.getByLabelText('Mirror skeleton path') as HTMLInputElement).value).toBe('C:/rig.hkx');
    fireEvent.change(screen.getByLabelText('Output path'), { target: { value: 'C:/out.hkx' } });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(saveButton().disabled).toBe(false));
    rerender(<HkxTimelineTools host={host} initialPath="C:/clip.hkx" initialSkeletonPath="C:/other-rig.hkx" disabled={false} />);
    expect(saveButton().disabled).toBe(true);
    expect(screen.queryByRole('status')).toBeNull();
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(saveButton().disabled).toBe(false));
    rerender(<HkxTimelineTools host={host} initialPath="C:/second.hkx" initialSkeletonPath="C:/other-rig.hkx" disabled={false} />);
    expect((screen.getByLabelText('Clip path') as HTMLInputElement).value).toBe('C:/second.hkx');
    expect(saveButton().disabled).toBe(true);
  });

  it('ignores a preview that answers after the header skeleton changed', async () => {
    let answer: (json: string) => void = () => {};
    const host = { ClipEdit: vi.fn(() => new Promise<string>(resolve => { answer = resolve; })) } as unknown as HkxHost;
    const tool = (rig: string) => <HkxTimelineTools host={host} initialPath="C:/clip.hkx" initialSkeletonPath={rig} disabled={false} />;
    const { rerender } = render(tool('C:/rig.hkx'));
    fireEvent.change(screen.getByLabelText('Output path'), { target: { value: 'C:/out.hkx' } });
    fireEvent.click(screen.getByText('Preview edit'));
    rerender(tool('C:/other-rig.hkx'));
    answer(JSON.stringify(reply(false)));
    await waitFor(() => expect((screen.getByText('Preview edit') as HTMLButtonElement).disabled).toBe(false));
    expect(screen.queryByRole('status')).toBeNull();
    expect((screen.getByText('Save edit') as HTMLButtonElement).disabled).toBe(true);
  });

  it('still reports a save that answers after the header skeleton changed', async () => {
    let answer: (json: string) => void = () => {};
    const ClipEdit = vi.fn()
      .mockImplementationOnce(async () => JSON.stringify(reply(false)))
      .mockImplementationOnce(() => new Promise<string>(resolve => { answer = resolve; }));
    const host = { ClipEdit } as unknown as HkxHost;
    const tool = (rig: string) => <HkxTimelineTools host={host} initialPath="C:/clip.hkx" initialSkeletonPath={rig} disabled={false} />;
    const { rerender } = render(tool('C:/rig.hkx'));
    const saveButton = () => screen.getByText('Save edit') as HTMLButtonElement;
    fireEvent.change(screen.getByLabelText('Output path'), { target: { value: 'C:/out.hkx' } });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(saveButton().disabled).toBe(false));
    fireEvent.click(saveButton());
    rerender(tool('C:/other-rig.hkx'));
    answer(JSON.stringify(reply(true)));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Saved: 3 frames'));
  });
});

describe('HkxTimelineTools op form', () => {
  const opsText = () => (screen.getByLabelText('Edit ops') as HTMLTextAreaElement).value;
  const pick = (op: string) => fireEvent.change(screen.getByLabelText('Op to add'), { target: { value: op } });
  const fill = (label: string, value: string) => fireEvent.change(screen.getByLabelText(label), { target: { value } });
  const add = () => fireEvent.click(screen.getByText('Add op'));
  const show = (ClipEdit = vi.fn<(path: string, ops: string) => Promise<string>>(async () => JSON.stringify(reply(false)))) => {
    render(<HkxTimelineTools host={{ ClipEdit } as unknown as HkxHost} initialPath="C:/clip.hkx" disabled={false} />);
    return ClipEdit;
  };

  it('appends the ops it builds to the op list the preview sends', async () => {
    const ClipEdit = show();
    pick('retime');
    fill('Time scale', '2');
    fireEvent.click(screen.getByLabelText('Keep the frame rate (resample)'));
    add();
    expect(JSON.parse(opsText())).toEqual([{ op: 'trim', first: 0, last: 1 }, { op: 'retime', scale: 2, keep_frame_rate: true }]);
    pick('set_key');
    fill('Track', '1');
    fill('Frame', '3');
    fill('Translation x, y, z', '0.5, 0 -2');
    add();
    expect(JSON.parse(opsText())[2]).toEqual({ op: 'set_key', track: 1, frame: 3, translation: [0.5, 0, -2] });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(ClipEdit).toHaveBeenCalledTimes(1));
    expect(ClipEdit.mock.calls[0][1]).toBe(opsText());
  });

  it('names the field of a bad value and leaves the op list alone', () => {
    const ClipEdit = show();
    const before = opsText();
    add();
    expect(screen.getByRole('alert').textContent).toContain('First frame is required');
    fill('First frame', '1.5');
    fill('Last frame', '3');
    add();
    expect(screen.getByRole('alert').textContent).toContain('First frame must be a whole number');
    pick('set_key');
    fill('Track', '0');
    fill('Frame', '0');
    add();
    expect(screen.getByRole('alert').textContent).toContain('set_key needs a translation');
    fill('Rotation x, y, z, w', '0, 0, 1');
    add();
    expect(screen.getByRole('alert').textContent).toContain('Rotation x, y, z, w must be 4 numbers');
    expect(opsText()).toBe(before);
    fireEvent.change(screen.getByLabelText('Edit ops'), { target: { value: '[oops' } });
    pick('trim');
    fill('First frame', '0');
    fill('Last frame', '3');
    add();
    expect(screen.getByRole('alert').textContent).toContain('not valid JSON');
    expect(ClipEdit).not.toHaveBeenCalled();
  });

  it('builds a retime to a length and refuses a retime with both or neither of scale and length', () => {
    show();
    pick('retime');
    fill('New length (s)', '2.5');
    add();
    expect(JSON.parse(opsText())[1]).toEqual({ op: 'retime', duration: 2.5 });
    pick('retime');
    fill('Time scale', '2');
    fill('New length (s)', '2.5');
    add();
    expect(screen.getByRole('alert').textContent).toContain('exactly one of a time scale and a new length');
    fill('Time scale', '');
    fill('New length (s)', '');
    add();
    expect(screen.getByRole('alert').textContent).toContain('exactly one of a time scale and a new length');
    expect(JSON.parse(opsText())).toHaveLength(2);
  });

  it('shows the kept backup in the status line', async () => {
    const saved = { ...reply(true), backup: 'C:/clip.hkx.bak' };
    show(vi.fn(async () => JSON.stringify(saved)));
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Previous file kept as C:/clip.hkx.bak'));
  });

  it('starts a new list after Clear ops', () => {
    show();
    fireEvent.click(screen.getByText('Clear ops'));
    fill('First frame', '2');
    fill('Last frame', '5');
    add();
    expect(opsText()).toBe('[{"op":"trim","first":2,"last":5}]');
  });
});
