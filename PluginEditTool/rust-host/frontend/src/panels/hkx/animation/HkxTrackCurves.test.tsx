import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { HkxHost } from '../../../core/backend';
import HkxTimelineTools from './HkxTimelineTools';
import HkxTrackCurves from './HkxTrackCurves';
import { curveSet } from './hkxTrackCurveModel';

afterEach(() => cleanup());

const box = { width: 10, height: 10 };

describe('curveSet', () => {
  it('scales every component to one shared range', () => {
    const curve = curveSet([0, 10, 5, 5], 2, ['x', 'y'], box);
    expect([curve.min, curve.max]).toEqual([0, 10]);
    expect(curve.lines).toEqual([
      { name: 'x', points: '0.00,10.00 10.00,5.00' },
      { name: 'y', points: '0.00,0.00 10.00,5.00' },
    ]);
  });

  it('keeps a rotation on one hemisphere and draws a single frame as a level line', () => {
    const flipped = curveSet([0, 0, 0, 1, 0, 0, 0, -1], 2, ['x', 'y', 'z', 'w'], box, true);
    expect(flipped.min).toBeCloseTo(0);
    expect(flipped.max).toBe(1);
    expect(curveSet([2], 1, ['x'], box).lines[0].points).toBe('0.00,5.00 10.00,5.00');
  });
});

describe('HkxTrackCurves', () => {
  const page = { index: 0, frames: 2, shown: 2, truncated: false, translations: [0, 0, 0, 1, 1, 1],
    rotations: [0, 0, 0, 1, 0, 0, 0, 1], scales: [1, 1, 1, 1, 1, 1] };

  it('draws scale curves only for a scaled track', () => {
    const view = render(<HkxTrackCurves page={page} scaled={false} />);
    expect(screen.getAllByRole('img').map(chart => chart.getAttribute('aria-label')))
      .toEqual(['Translation curves', 'Rotation curves']);
    view.rerender(<HkxTrackCurves page={page} scaled />);
    expect(screen.getByLabelText('Scale curves').querySelectorAll('polyline')).toHaveLength(3);
  });
});

describe('mirror_pose from the timeline tools', () => {
  const ops = '[{"op":"mirror_pose","from":0,"to":1}]';
  const reply = JSON.stringify({
    source: 'abc', ops: 1, bytes: 4, saved: false, frame_count: 2, duration: 1, track_count: 2, motion: 'none',
    annotation_tracks: [],
    report: { annotations_dropped: 0, resampled: false, position_error: 0, rotation_error: 0, scale_error: 0,
      mirrored_pairs: 2, mirror_unwritten: ['RArm'], mirror_ambiguous: [] },
  });

  it('refuses without a skeleton, then sends its path and says what was not stored', async () => {
    const ClipEdit = vi.fn(async () => reply);
    render(<HkxTimelineTools host={{ ClipEdit } as unknown as HkxHost} initialPath="C:/clip.hkx" disabled={false} />);
    fireEvent.change(screen.getByLabelText('Edit ops'), { target: { value: ops } });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('skeleton'));
    expect(ClipEdit).not.toHaveBeenCalled();
    fireEvent.change(screen.getByLabelText('Mirror skeleton path'), { target: { value: ' C:/rig.hkx ' } });
    fireEvent.click(screen.getByText('Preview edit'));
    await waitFor(() => expect(screen.getByRole('status').textContent)
      .toContain('mirrored across 2 bone pair(s), not stored (no track): RArm'));
    expect(ClipEdit).toHaveBeenCalledWith('C:/clip.hkx', ops, '', '', false, null, null, null, null, 'C:/rig.hkx');
  });
});
