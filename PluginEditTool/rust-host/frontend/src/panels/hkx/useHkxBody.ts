import { useState } from 'react';
import { getNif } from '../../core/backend';
import type { HkxBodySpec } from '../../popout/hkxPopoutProtocol';
import type { HkxBody } from './HkxViewport';
import { loadSkinnedBody } from './hkxBody';
import { messageOf } from './hkxPanelParsing';

export function useHkxBody(setError: (message: string) => void) {
  const [body, setBody] = useState<HkxBody | null>(null);
  const [bodySpec, setBodySpec] = useState<HkxBodySpec | null>(null);
  const [textureMisses, setTextureMisses] = useState<string[]>([]);

  const showBody = async (nifPath: string, textureRoot: string) => {
    const nif = getNif();
    if (!nif) { setError('NIF bridge unavailable.'); return false; }
    try {
      setTextureMisses([]);
      setBody(await loadSkinnedBody(nif, nifPath, textureRoot, rel => setTextureMisses(found => (found.includes(rel) ? found : [...found, rel]))));
      setBodySpec({ nifPath, textureRoot });
      setError('');
      return true;
    } catch (e) {
      setError(messageOf(e));
      return false;
    }
  };

  return { body, bodySpec, textureMisses, showBody };
}
