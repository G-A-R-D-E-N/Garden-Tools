import { useEffect, useState } from 'react';
import { framePoints } from './clothCamera';
import type { ClothFrames, Point } from './clothClient';

export function usePlayback(preview: ClothFrames | null): { frame: Point[] | null; index: number } {
  const [at, setAt] = useState<{ preview: ClothFrames | null; index: number }>({ preview: null, index: 0 });
  useEffect(() => {
    if (!preview?.frames.length) return undefined;
    const timer = window.setInterval(() => setAt(current => ({
      preview, index: current.preview === preview ? (current.index + 1) % preview.frames.length : 1 % preview.frames.length,
    })), 1000 / preview.fps);
    return () => window.clearInterval(timer);
  }, [preview]);
  const index = at.preview === preview ? at.index : 0;
  const flat = preview?.frames[index];
  return { frame: flat ? framePoints(flat) : null, index };
}
