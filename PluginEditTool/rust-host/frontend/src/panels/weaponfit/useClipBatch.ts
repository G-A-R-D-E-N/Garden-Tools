import { useRef, useState } from 'react';
import { bridgeErrorText } from '../../core/errors';
import { clipCheck, failedClipCheck, type ClipCheck, type ClipRef, type WeaponReport } from './weaponModel';

export function useClipBatch() {
  const [results, setResults] = useState<ClipCheck[] | null>(null);
  const [progress, setProgress] = useState('');
  const run = useRef(0);

  const cancel = () => {
    run.current += 1;
    setProgress('');
  };

  const reset = () => {
    cancel();
    setResults(null);
  };

  const start = async (clips: ClipRef[], check: (clip: ClipRef) => Promise<WeaponReport>) => {
    const mine = ++run.current;
    setResults([]);
    for (const [index, clip] of clips.entries()) {
      setProgress(`Checking clip ${index + 1} of ${clips.length}: ${clip.name}`);
      let row: ClipCheck;
      try {
        row = clipCheck(clip, await check(clip));
      } catch (failure) {
        row = failedClipCheck(clip, bridgeErrorText(failure));
      }
      if (mine !== run.current) return;
      setResults(current => [...(current ?? []), row]);
    }
    setProgress('');
  };

  return { results, progress, start, cancel, reset };
}
