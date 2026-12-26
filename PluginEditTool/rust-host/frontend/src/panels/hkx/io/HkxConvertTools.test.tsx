import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxHost } from '../../../core/backend';
import HkxConvertTools from './HkxConvertTools';
import HkxRetargetPanel from './HkxRetargetPanel';
import type { HkxRetargetReply } from './hkxRetargetClient';

const reply = (saved: boolean, over: Record<string, unknown> = {}) => ({
  ok: true, status: 'ok', reason: '', source: 'abc123', source_version: 'hk_2014.1.0-r1',
  target_version: 'hk_2014.1.0-r1', same_version: true, evidence: 'fixtures', objects: 4, patched_objects: 0,
  changed_total: 0, changes: [], opaque_classes: ['hkaSkeletonMapper'], diagnostics: [], saved, ...over,
});

const changedReply = (saved: boolean) => reply(saved, {
  same_version: false, target_version: 'hk_2016.2.0-r1', patched_objects: 1, changed_total: 1,
  changes: [{ object: 8, class: 'hkaAnimationBinding', member: 'blendHint', before: '2', after: '7' }],
});

afterEach(() => cleanup());

describe('HkxConvertTools', () => {
  it('previews first, lists changed and opaque fields, then saves against the previewed source hash', async () => {
    const ConvertAsset = vi.fn(async (_p: string, _t: string, out: string) => JSON.stringify(changedReply(out !== '')));
    render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    expect((screen.getByText('Save conversion') as HTMLButtonElement).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Convert output path'), { target: { value: 'C:/b.hkx' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Preview: hk_2014.1.0-r1 to hk_2016.2.0-r1'));
    expect(screen.getByRole('status').textContent).toContain('1 fields changed, 1 classes left opaque');
    expect(screen.getByLabelText('Changed fields').textContent).toContain('hkaAnimationBinding 8 blendHint: 2 to 7');
    expect(screen.getByText(/Left opaque: hkaSkeletonMapper/)).toBeTruthy();
    expect(ConvertAsset.mock.calls[0][2]).toBe('');
    fireEvent.click(screen.getByText('Save conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Saved:'));
    expect(ConvertAsset.mock.calls[1]).toEqual(['C:/a.hkx', '', 'C:/b.hkx', 'abc123', false, 0]);
  });

  it('states the same-version limit and shows an identity preview with no changed fields', async () => {
    const ConvertAsset = vi.fn(async () => JSON.stringify(reply(false)));
    render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    expect(screen.getByText(/4-byte layouts are derived and unverified until issue #1731/)).toBeTruthy();
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('0 fields changed'));
    expect(screen.getByRole('status').textContent).toContain('same version, nothing to convert');
    expect(screen.queryByLabelText('Changed fields')).toBeNull();
  });

  it('sends the chosen pointer size and lists the converted classes, and shows a refusal that names the class', async () => {
    const ConvertAsset = vi.fn(async (...args: [string, string, string, string, boolean, number?]) => JSON.stringify(
      args[5] === 4
        ? reply(false, { same_version: true, relaid_out: true, source_pointer_size: 8, target_pointer_size: 4,
            derived_table_consistency_checked: true, narrow_layout_measured: false,
            round_trip_checked: false, fields_compared: true, relayout_blocks: 3, relayout_classes: ['hkaBone', 'hkRootLevelContainer'],
            evidence: 'pointer re-layout; 4-byte layout unverified', opaque_classes: [] })
        : reply(false, { ok: false, status: 'conversion-refused', reason: 'class hknpPhysicsSceneData has no verified 4-byte layout',
            opaque_classes: [] })));
    render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    fireEvent.change(screen.getByLabelText('Pointer size'), { target: { value: '4' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('8-byte to 4-byte pointers (2 classes converted)'));
    expect(screen.getByRole('status').textContent).toContain('4-byte layout derived, unverified; derived-table consistency checked; field values compared');
    expect(screen.getByLabelText('Converted classes').textContent).toContain('hkaBone, hkRootLevelContainer');
    expect(screen.getByLabelText('Converted classes').textContent).toContain('4-byte layout derived, unverified');
    expect(screen.getByLabelText('Conversion evidence').textContent).toContain('4-byte layout unverified');
    expect(ConvertAsset.mock.calls[0][5]).toBe(4);
    fireEvent.change(screen.getByLabelText('Pointer size'), { target: { value: '8' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('class hknpPhysicsSceneData has no verified 4-byte layout'));
    expect(ConvertAsset.mock.calls[1][5]).toBe(8);
    expect(screen.queryByText(/Converted classes/)).toBeNull();
  });

  it('refuses an ok reply that does not report the requested pointer width and says a 4-byte source was not field compared', async () => {
    const ConvertAsset = vi.fn(async (...args: [string, string, string, string, boolean, number?]) => JSON.stringify(
      args[5] === 8
        ? reply(false, { relaid_out: true, source_pointer_size: 4, target_pointer_size: 8,
            derived_table_consistency_checked: true, narrow_layout_measured: false, round_trip_checked: false,
            fields_compared: false, relayout_classes: ['hkaBone'], opaque_classes: [] })
        : reply(false, { opaque_classes: [] })));
    render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    fireEvent.change(screen.getByLabelText('Pointer size'), { target: { value: '4' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('ignored the pointer size'));
    expect(screen.queryByRole('status')).toBeNull();
    fireEvent.change(screen.getByLabelText('Pointer size'), { target: { value: '8' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('field values not compared'));
  });

  it('shows a refused conversion with its reason and keeps Save disabled', async () => {
    const ConvertAsset = vi.fn<(p: string, t: string) => Promise<string>>(async () => JSON.stringify(reply(false, {
      ok: false, status: 'unsupported-pair', reason: 'no verified conversion from a to b', changed_total: 0,
      changes: [], opaque_classes: [],
    })));
    render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    fireEvent.change(screen.getByLabelText('Convert output path'), { target: { value: 'C:/b.hkx' } });
    fireEvent.change(screen.getByLabelText('Target version'), { target: { value: 'hk_2012.2.1-r1' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Refused (unsupported-pair): no verified conversion'));
    expect((screen.getByText('Save conversion') as HTMLButtonElement).disabled).toBe(true);
    expect(ConvertAsset.mock.calls[0][1]).toBe('hk_2012.2.1-r1');
  });

  it('shows the host error and says an older host build cannot convert', async () => {
    const ConvertAsset = vi.fn(async () => JSON.stringify({ error: 'HKX not found' }));
    const { unmount } = render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('HKX not found'));
    unmount();
    render(<HkxConvertTools host={{} as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('cannot convert a Havok packfile'));
  });

  it('sends the chosen platform layout and refuses a host that ignored it', async () => {
    const ConvertAsset = vi.fn(async (...args: [string, string, string, string, boolean, number?, string?]) =>
      JSON.stringify(args[6] === 'ps4'
        ? reply(false, { layout: 'ps4', relaid_out: true, relayout_classes: ['hkaSplineCompressedAnimation'] })
        : reply(false)));
    render(<HkxConvertTools host={{ ConvertAsset } as unknown as HkxHost} initialPath="C:/a.hkx" disabled={false} />);
    fireEvent.change(screen.getByLabelText('Platform layout'), { target: { value: 'ps4' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('PS4 layout, 4 objects rewritten (1 classes)'));
    expect(ConvertAsset.mock.calls[0][6]).toBe('ps4');
    fireEvent.change(screen.getByLabelText('Platform layout'), { target: { value: 'pc' } });
    fireEvent.click(screen.getByText('Preview conversion'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('ignored the platform layout'));
  });
});

const retargetReply: HkxRetargetReply = {
  ok: true, status: 'Ok', message: '', source_bones: ['Root', 'ArmL'], target_bones: ['Root', 'LeftArm'],
  mapped: [{ source: 'Root', target: 'Root' }], unmatched_source: ['ArmL'], unmatched_target: ['LeftArm'],
  clips: 1, frames: 0, tracks: 0, scale: 1, additive: false, converted_from_ps4: false, limbs_skipped: false,
  unreached: 0, saved: false, out: '',
};

const fill = (label: string, value: string) => fireEvent.change(screen.getByLabelText(label), { target: { value } });

describe('HkxRetargetPanel', () => {
  it('saves with the bones picked in the mapping list and drops them when the target skeleton changes', async () => {
    const RetargetClip = vi.fn(async (...args: unknown[]) =>
      JSON.stringify(args[3] === '' ? retargetReply : { ...retargetReply, saved: true, out: 'C:\\o\\walk.hkx', tracks: 2, frames: 31 }));
    render(<HkxRetargetPanel host={{ RetargetClip } as unknown as HkxHost} skeletonPath="C:\a\skeleton.hkx"
                             clipPath="C:\a\walk.hkx" disabled={false} />);
    fill('Target skeleton HKX path', 'C:\\b\\skeleton.hkx');
    fireEvent.click(screen.getByRole('button', { name: 'Show bone mapping' }));
    await waitFor(() => screen.getByLabelText('Source bone for LeftArm'));
    fill('Source bone for LeftArm', 'ArmL');
    fill('Retargeted HKX path', 'C:\\o\\walk.hkx');
    fireEvent.click(screen.getByRole('button', { name: 'Retarget and save' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Saved C:\\o\\walk.hkx: 2 tracks'));
    expect(RetargetClip.mock.calls[1].slice(3, 5)).toEqual(
      ['C:\\o\\walk.hkx', JSON.stringify([{ source: 'ArmL', target: 'LeftArm' }])]);

    fill('Target skeleton HKX path', 'C:\\c\\skeleton.hkx');
    expect(screen.queryByLabelText('Source bone for LeftArm')).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Retarget and save' }));
    await waitFor(() => expect(RetargetClip).toHaveBeenCalledTimes(3));
    expect(RetargetClip.mock.calls[2][4]).toBe('[]');
  });

  // Detects limb rows or calibration paths that never reach the host, or an empty distance sent as zero.
  it('sends the pinned feet, gripping hands and calibration poses and reports what the limbs could not do', async () => {
    const RetargetClip = vi.fn(async (...args: unknown[]) => JSON.stringify({
      ...retargetReply, saved: true, out: args[3], unreached: 3, additive: true, limbs_skipped: true, converted_from_ps4: true,
    }));
    render(<HkxRetargetPanel host={{ RetargetClip } as unknown as HkxHost} skeletonPath="C:\a\skeleton.hkx"
                             clipPath="C:\a\walk.hkx" disabled={false} />);
    fill('Target skeleton HKX path', 'C:\\b\\skeleton.hkx');
    fill('Retargeted HKX path', 'C:\\o\\walk.hkx');
    fill('Source calibration pose HKX path', 'C:\\a\\pose.hkx');
    fill('Target calibration pose HKX path', 'C:\\b\\pose.hkx');
    fireEvent.click(screen.getByRole('button', { name: 'Add pinned foot' }));
    fill('Foot 1 root bone', 'Thigh');
    fill('Foot 1 middle bone', 'Calf');
    fill('Foot 1 end bone', 'Foot');
    fireEvent.click(screen.getByRole('button', { name: 'Add gripping hand' }));
    fill('Hand 1 root bone', 'Upper');
    fill('Hand 1 middle bone', 'Fore');
    fill('Hand 1 end bone', 'Hand');
    fill('Hand 1 anchor bone', 'Weapon');
    fill('Hand 1 release beyond', '12.5');
    fireEvent.click(screen.getByRole('button', { name: 'Retarget and save' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('3 limb goals were out of reach'));
    expect(screen.getByRole('status').textContent).toContain('not applied to the additive clip');
    expect(screen.getByRole('status').textContent).toContain('Read from a PS4 file');
    expect(RetargetClip.mock.calls[0].slice(7)).toEqual([
      JSON.stringify([{ root: 'Thigh', middle: 'Calf', end: 'Foot' }]),
      JSON.stringify([{ root: 'Upper', middle: 'Fore', end: 'Hand', anchor: 'Weapon', release_beyond: 12.5 }]),
      'C:\\a\\pose.hkx', 'C:\\b\\pose.hkx',
    ]);

    fireEvent.click(screen.getByRole('button', { name: 'Remove foot 1' }));
    fireEvent.click(screen.getByRole('button', { name: 'Retarget and save' }));
    await waitFor(() => expect(RetargetClip).toHaveBeenCalledTimes(2));
    expect(RetargetClip.mock.calls[1][7]).toBe('[]');
  });

  // Detects a batch that sends the single-clip paths or hides the clips that failed.
  it('retargets a folder and lists each clip that was not saved', async () => {
    const RetargetBatch = vi.fn(async () => JSON.stringify({
      total: 2, saved: 1, saved_clips: [{ clip: 'walk.hkx', limbs_skipped: false, unreached: 0 }],
      failed: [{ clip: 'sub/run.hkx', reason: 'Not saved: BadClip: broken' }], out: 'C:\\o',
    }));
    render(<HkxRetargetPanel host={{ RetargetBatch } as unknown as HkxHost} skeletonPath="C:\a\skeleton.hkx"
                             clipPath="C:\a\walk.hkx" disabled={false} />);
    fill('Target skeleton HKX path', 'C:\\b\\skeleton.hkx');
    fill('Clip folder path', 'C:\\a\\clips');
    fill('Retargeted folder path', 'C:\\o');
    fireEvent.click(screen.getByRole('button', { name: 'Retarget folder' }));
    await waitFor(() => expect(screen.getByRole('status').textContent).toContain('Saved 1 of 2 clips'));
    expect(screen.getByRole('list', { name: 'Clips that were not saved' }).textContent)
      .toContain('sub/run.hkx: Not saved: BadClip: broken');
    expect(RetargetBatch.mock.calls[0]).toEqual([
      'C:\\a\\clips', 'C:\\a\\skeleton.hkx', 'C:\\b\\skeleton.hkx', 'C:\\o', '[]', true, false, '[]', '[]', '', '',
    ]);
  });
});
