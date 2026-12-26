import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { SwfStage } from './SwfStage';
import type { SwfMovie } from './useSwfMovie';

afterEach(cleanup);

it('does not jump to 0 when the Timeline or Frame box under "Objects on" is cleared', () => {
  const pickFrame = vi.fn<(timeline: number, frame: number) => Promise<void>>(async () => {});
  const movie = { timeline: 1, frame: 3, instances: [], pickFrame, preview: { rootFrames: 5, previewFrame: 0, frameSvg: '' },
    placements: { placements: [], placementTag: null } } as unknown as SwfMovie;
  render(<SwfStage movie={movie} />);
  for (const [label, value] of [['Timeline', ''], ['Timeline', '2'], ['Frame', ''], ['Frame', '4']]) {
    fireEvent.change(screen.getByLabelText(label), { target: { value } });
  }
  expect(pickFrame.mock.calls).toEqual([[2, 0], [1, 4]]);
});
