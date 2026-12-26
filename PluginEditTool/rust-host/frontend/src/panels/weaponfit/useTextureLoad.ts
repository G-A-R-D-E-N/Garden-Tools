import { useMemo } from 'react';
import { getNif } from '../../core/backend';
import type { TextureLoad } from './WeaponViewport';

export function useTextureLoad(nifPath: string | undefined, textureRoot: string | null): TextureLoad | null {
  return useMemo(() => {
    const host = getNif();
    if (!nifPath || textureRoot === null || !host?.GetTexture) return null;
    return (relPath, reconstructZ = false) =>
      host.GetTexture(nifPath, relPath, textureRoot, reconstructZ).catch(() => '');
  }, [nifPath, textureRoot]);
}
