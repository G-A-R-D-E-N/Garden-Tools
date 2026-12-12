import * as THREE from 'three';
import type { CellHost } from '../../../core/backend';
import { loadCellTexture, loadPlainTexture } from '../viewport/cellTextureLoad';

export interface LandTextureLoader {
  load: (key: string) => Promise<THREE.Texture | null>;
  dispose: () => void;
}

export interface LandTextureSources {
  diffuse: (key: string) => Promise<string>;
  url: (path: string) => Promise<string>;
  decode: (url: string) => Promise<THREE.Texture>;
}

export function landTextureSources(cell: Pick<CellHost, 'GetLandTextureDiffuse'> | null | undefined): LandTextureSources {
  return {
    diffuse: async key => {
      if (!cell || typeof cell.GetLandTextureDiffuse !== 'function') return '';
      const parsed: unknown = JSON.parse(await cell.GetLandTextureDiffuse(key));
      const path = (parsed as { diffuse?: unknown } | null)?.diffuse;
      return typeof path === 'string' ? path : '';
    },
    url: path => loadCellTexture('', path),
    decode: url => loadPlainTexture(url, THREE.SRGBColorSpace),
  };
}

export function createLandTextureLoader(sources: LandTextureSources): LandTextureLoader {
  const memo = new Map<string, Promise<THREE.Texture | null>>();
  const loaded: THREE.Texture[] = [];
  let generation = 0;
  const fetch = async (key: string): Promise<THREE.Texture | null> => {
    const born = generation;
    try {
      const path = await sources.diffuse(key);
      if (!path) return null;
      const url = await sources.url(path);
      if (!url) return null;
      const texture = await sources.decode(url);
      if (born !== generation) {
        texture.dispose();
        return null;
      }
      loaded.push(texture);
      return texture;
    } catch {
      return null;
    }
  };
  return {
    load: key => {
      let hit = memo.get(key);
      if (!hit) {
        hit = fetch(key);
        memo.set(key, hit);
      }
      return hit;
    },
    dispose: () => {
      generation += 1;
      loaded.forEach(texture => texture.dispose());
      loaded.length = 0;
      memo.clear();
    },
  };
}
