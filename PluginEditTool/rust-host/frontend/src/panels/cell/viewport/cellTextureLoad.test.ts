import * as THREE from 'three';
import { afterEach, describe, expect, it, vi } from 'vitest';
import {
  applyTextureTiling, fitSize, loadPlainTexture, parseTextureKey, textureKey, CELL_TEXTURE_MAX_DIMENSION,
  DEFAULT_ROUGHNESS, EMISSIVE_INTENSITY_MAX, GLOW_WITHOUT_EMIT_INTENSITY, shapeMapPaths, shapeMaterialPlan,
  shapeTextureTiling, createTextureCache, glossToRoughnessInPlace, reconstructNormalZ,
  countMaterialNotFound, countMissing, countNoPath, createTextureReport, formatTextureReport, snapshotTextureReport,
  topMissing, EFFECT_DEFAULT_ALPHA, EFFECT_PENDING_FLAG, effectMaterialPlan, isMeshPickable, makeCellEffectMaterial,
  setCellEffectsVisible, syncEffectMaterialVisibility,
} from './cellTextureLoad';
import { refScreenPointsOf } from './cellViewportPointers';
import type { NifEffectParams, ShapeMaterialData } from '../../nif/nifGeo';

describe('cellMaterials', () => {
  function bgsm(overrides: Partial<ShapeMaterialData> = {}): ShapeMaterialData {
    return {
      diffuse: 'textures\\a_d.dds',
      normal: 'textures\\a_n.dds',
      smoothSpec: 'textures\\a_s.dds',
      glow: '',
      alphaBlend: false,
      alphaTest: false,
      alphaTestRef: 0,
      alpha: 1,
      twoSided: false,
      emitEnabled: false,
      emittanceColor: [0, 0, 0],
      emittanceMult: 0,
      smoothness: 0.6,
      ...overrides,
    };
  }

  describe('shapeMapPaths', () => {
    it('reads every map from a BGSM material', () => {
      expect(shapeMapPaths({ material: bgsm({ glow: 'textures\\a_l.dds' }) })).toEqual({
        diffuse: 'textures\\a_d.dds',
        normal: 'textures\\a_n.dds',
        smoothSpec: 'textures\\a_s.dds',
        glow: 'textures\\a_l.dds',
      });
    });

    it('falls back to NIF slots 0 and 1 and never uses a material path as a texture', () => {
      expect(shapeMapPaths({ textures: [{ slot: 0, path: 'd.dds' }, { slot: 1, path: 'n.dds' }] })).toEqual({
        diffuse: 'd.dds',
        normal: 'n.dds',
      });
      expect(shapeMapPaths({ bgsmPath: 'materials\\x.bgsm' }).diffuse).toBeUndefined();
      expect(shapeMapPaths({ bgsmPath: 'materials\\x.bgem' }).diffuse).toBeUndefined();
    });

    it('takes the NIF slot textures for maps the BGSM leaves empty', () => {
      const textures = [{ slot: 0, path: 'nif_d.dds' }, { slot: 1, path: 'nif_n.dds' }];
      expect(shapeMapPaths({ textures, material: bgsm({ diffuse: '', normal: ' ' }) })).toEqual({
        diffuse: 'nif_d.dds',
        normal: 'nif_n.dds',
        smoothSpec: 'textures\\a_s.dds',
      });
      expect(shapeMapPaths({ textures, material: bgsm() }).diffuse).toBe('textures\\a_d.dds');
    });

    it('drops empty paths', () => {
      expect(shapeMapPaths({ material: bgsm({ normal: '', smoothSpec: '  ' }) })).toEqual({
        diffuse: 'textures\\a_d.dds',
      });
    });
  });

  describe('shapeMaterialPlan', () => {
    it('keeps two-sided only when the BGSM says so, and stays double-sided for NIF shapes', () => {
      expect(shapeMaterialPlan({ material: bgsm({ twoSided: true }) }, false).side).toBe('double');
      expect(shapeMaterialPlan({ material: bgsm({ twoSided: false }) }, false).side).toBe('front');
      expect(shapeMaterialPlan({ textures: [] }, false).side).toBe('double');
    });

    it('turns alpha test into a threshold and blend into transparency', () => {
      const tested = shapeMaterialPlan({ material: bgsm({ alphaTest: true, alphaTestRef: 128, alphaBlend: true }) }, false);
      expect(tested.alphaTest).toBeCloseTo(128 / 255, 6);
      expect(tested.transparent).toBe(false);
      const blended = shapeMaterialPlan({ material: bgsm({ alphaBlend: true, alpha: 0.5 }) }, false);
      expect(blended.transparent).toBe(true);
      expect(blended.opacity).toBe(0.5);
    });

    it('takes roughness from smoothness, or from the map when one is loaded', () => {
      expect(shapeMaterialPlan({ material: bgsm({ smoothness: 0.6 }) }, false).roughness).toBeCloseTo(0.4, 6);
      expect(shapeMaterialPlan({ material: bgsm({ smoothness: 0 }) }, false).roughness).toBe(DEFAULT_ROUGHNESS);
      const mapped = shapeMaterialPlan({ material: bgsm() }, true);
      expect(mapped.roughness).toBe(1);
      expect(mapped.roughnessFromMap).toBe(true);
    });

    it('emits the emittance colour when enabled and a dim white glow otherwise', () => {
      const emit = shapeMaterialPlan({
        material: bgsm({ emitEnabled: true, emittanceColor: [1, 0.5, 0], emittanceMult: 2 }),
      }, false);
      expect(emit.emissive).toEqual([1, 0.5, 0]);
      expect(emit.emissiveIntensity).toBe(2);
      const glow = shapeMaterialPlan({ material: bgsm({ glow: 'textures\\a_l.dds' }) }, false);
      expect(glow.emissive).toEqual([1, 1, 1]);
      expect(glow.emissiveIntensity).toBe(GLOW_WITHOUT_EMIT_INTENSITY);
      expect(shapeMaterialPlan({ material: bgsm() }, false).emissive).toBeUndefined();
    });

    it('caps the emittance multiplier so glowing surfaces do not clip to white', () => {
      const blown = shapeMaterialPlan({
        material: bgsm({ emitEnabled: true, emittanceColor: [1, 1, 1], emittanceMult: 12 }),
      }, false);
      expect(blown.emissiveIntensity).toBe(EMISSIVE_INTENSITY_MAX);
      expect(GLOW_WITHOUT_EMIT_INTENSITY).toBeLessThan(0.5);
    });
  });

  describe('shapeTextureTiling', () => {
    it('maps nif.xml TexClampMode bit 1 to U and bit 0 to V', () => {
      expect(shapeTextureTiling({ textureClamp: 0 })).toEqual({ tileU: false, tileV: false });
      expect(shapeTextureTiling({ textureClamp: 1 })).toEqual({ tileU: false, tileV: true });
      expect(shapeTextureTiling({ textureClamp: 2 })).toEqual({ tileU: true, tileV: false });
      expect(shapeTextureTiling({ textureClamp: 3 })).toEqual({ tileU: true, tileV: true });
    });

    it('tiles both axes when the clamp mode is absent or out of range', () => {
      expect(shapeTextureTiling({})).toEqual({ tileU: true, tileV: true });
      expect(shapeTextureTiling({ textureClamp: 9 })).toEqual({ tileU: true, tileV: true });
    });

    it('lets the material tile flags win over the NIF clamp mode', () => {
      expect(shapeTextureTiling({ textureClamp: 3, material: bgsm({ tileU: false, tileV: true }) }))
        .toEqual({ tileU: false, tileV: true });
    });
  });
});

describe('cellTextureCache', () => {
  type Fake = { id: string; bytes: number; disposed: boolean; dispose: () => void };

  function fake(id: string, bytes = 100): Fake {
    const item: Fake = { id, bytes, disposed: false, dispose: () => { item.disposed = true; } };
    return item;
  }

  function options(overrides: Partial<Parameters<typeof createTextureCache<Fake>>[0]> = {}) {
    return {
      maxCount: 8,
      maxBytes: 10_000,
      concurrency: 4,
      sizeOf: (f: Fake) => f.bytes,
      load: async (key: string) => fake(key),
      ...overrides,
    };
  }

  describe('createTextureCache', () => {
    it('loads each key once when requested concurrently', async () => {
      let loads = 0;
      const cache = createTextureCache<Fake>(options({ load: async key => { loads++; return fake(key); } }));
      const [a, b] = await Promise.all([cache.acquire('plain|a'), cache.acquire('plain|a')]);
      expect(loads).toBe(1);
      expect(a).toBe(b);
      cache.dispose();
    });

    it('keeps a texture that a live material still holds, even past the count cap', async () => {
      const made = new Map<string, Fake>();
      const cache = createTextureCache<Fake>(options({
        maxCount: 1,
        load: async key => { const f = fake(key); made.set(key, f); return f; },
      }));
      await cache.acquire('a');
      await cache.acquire('b');
      expect(made.get('a')!.disposed).toBe(false);
      expect(made.get('b')!.disposed).toBe(false);
      cache.release('a');
      expect(made.get('a')!.disposed).toBe(true);
      expect(made.get('b')!.disposed).toBe(false);
      cache.dispose();
    });

    it('evicts unreferenced entries to stay within the byte budget', async () => {
      const made = new Map<string, Fake>();
      const cache = createTextureCache<Fake>(options({
        maxBytes: 250,
        load: async key => { const f = fake(key); made.set(key, f); return f; },
      }));
      for (const key of ['a', 'b', 'c']) {
        await cache.acquire(key);
        cache.release(key);
      }
      expect(made.get('a')!.disposed).toBe(true);
      expect(made.get('b')!.disposed).toBe(false);
      expect(made.get('c')!.disposed).toBe(false);
      expect(cache.bytes).toBe(200);
      cache.dispose();
    });

    it('disposes a load that finishes after the cache is disposed', async () => {
      let finish!: (f: Fake) => void;
      const cache = createTextureCache<Fake>(options({
        load: () => new Promise<Fake>(resolve => { finish = resolve; }),
      }));
      const pending = cache.acquire('late');
      await new Promise(resolve => setTimeout(resolve, 0));
      cache.dispose();
      const late = fake('late');
      finish(late);
      expect(await pending).toBeNull();
      expect(late.disposed).toBe(true);
      expect(cache.isDisposed).toBe(true);
    });

    it('disposes a load whose every holder released before it finished', async () => {
      let finish!: (f: Fake) => void;
      const cache = createTextureCache<Fake>(options({
        load: () => new Promise<Fake>(resolve => { finish = resolve; }),
      }));
      void cache.acquire('gone');
      await new Promise(resolve => setTimeout(resolve, 0));
      cache.release('gone');
      const late = fake('gone');
      finish(late);
      await new Promise(resolve => setTimeout(resolve, 0));
      expect(late.disposed).toBe(true);
      expect(cache.size).toBe(0);
      cache.dispose();
    });

    it('never runs more loads than the concurrency cap at once', async () => {
      let active = 0;
      let peak = 0;
      const cache = createTextureCache<Fake>(options({
        maxCount: 64,
        concurrency: 3,
        load: async key => {
          active++;
          peak = Math.max(peak, active);
          await new Promise(resolve => setTimeout(resolve, 5));
          active--;
          return fake(key);
        },
      }));
      await Promise.all(Array.from({ length: 12 }, (_, i) => cache.acquire(`k${i}`)));
      expect(peak).toBe(3);
      cache.dispose();
    });

    it('returns null for a failed load and does not throw', async () => {
      const cache = createTextureCache<Fake>(options({
        load: async () => { throw new Error('decode'); },
      }));
      await expect(cache.acquire('bad')).resolves.toBeNull();
      cache.dispose();
    });

    it('does not count a remembered miss toward the entry cap or cache it as a texture', async () => {
      const cache = createTextureCache<Fake>(options({
        maxCount: 1,
        load: async key => (key === 'missing' ? null : fake(key)),
      }));
      await cache.acquire('missing');
      expect(cache.size).toBe(0);
      await cache.acquire('a');
      cache.release('a');
      expect(cache.size).toBe(1);
      cache.dispose();
    });

    it('answers a remembered miss without reloading until its TTL passes', async () => {
      let clock = 1_000;
      let loads = 0;
      const cache = createTextureCache<Fake>(options({
        negativeTtlMs: 60_000,
        now: () => clock,
        load: async () => { loads++; return null; },
      }));
      expect(await cache.acquire('gone')).toBeNull();
      expect(await cache.acquire('gone')).toBeNull();
      expect(loads).toBe(1);
      clock += 60_000;
      expect(await cache.acquire('gone')).toBeNull();
    });

    it('retries a key whose load returned null instead of caching the miss', async () => {
      let loads = 0;
      const cache = createTextureCache<Fake>(options({ negativeTtlMs: 0, load: async key => { loads++; return loads === 1 ? null : fake(key); } }));
      await expect(cache.acquire('a')).resolves.toBeNull();
      const second = await cache.acquire('a');
      expect(second).not.toBeNull();
      expect(loads).toBe(2);
      cache.dispose();
    });

    it('retries a key whose load threw instead of remembering it as missing', async () => {
      let loads = 0;
      const cache = createTextureCache<Fake>(options({
        negativeTtlMs: 60_000,
        load: async key => {
          loads++;
          if (loads === 1) throw new Error('bridge not ready');
          return fake(key);
        },
      }));
      await expect(cache.acquire('a')).resolves.toBeNull();
      await expect(cache.acquire('a')).resolves.not.toBeNull();
      expect(loads).toBe(2);
      cache.dispose();
    });

    it('bounds the remembered misses so the oldest is retried first', async () => {
      const loads: string[] = [];
      const cache = createTextureCache<Fake>(options({
        load: async key => { loads.push(key); return null; },
      }));
      for (let i = 0; i < 4097; i++) await cache.acquire(`m${i}`);
      loads.length = 0;
      await cache.acquire('m4096');
      await cache.acquire('m0');
      expect(loads).toEqual(['m0']);
      cache.dispose();
    });

    it('skips a queued load whose holders all released before its slot freed, and frees the slot', async () => {
      const started: string[] = [];
      const gates = new Map<string, (f: Fake) => void>();
      const cache = createTextureCache<Fake>(options({
        concurrency: 1,
        load: key => { started.push(key); return new Promise<Fake>(resolve => { gates.set(key, resolve); }); },
      }));
      void cache.acquire('a');
      const queued = cache.acquire('b');
      await new Promise(resolve => setTimeout(resolve, 0));
      cache.release('b');
      cache.release('a');
      gates.get('a')!(fake('a'));
      expect(await queued).toBeNull();
      expect(started).toEqual(['a']);
      const next = cache.acquire('c');
      await new Promise(resolve => setTimeout(resolve, 0));
      expect(started).toEqual(['a', 'c']);
      gates.get('c')!(fake('c'));
      expect(await next).not.toBeNull();
      cache.dispose();
    });

    it('isolates failed acquireLease releases so they never cancel or evict a newer retry', async () => {
      let attempt = 0;
      let finishRetry!: (f: Fake) => void;
      const made: Fake[] = [];
      const cache = createTextureCache<Fake>(options({
        maxCount: 1,
        load: key => {
          attempt++;
          if (attempt === 1) return Promise.reject(new Error('transient'));
          if (key === 'tex') {
            return new Promise<Fake>(resolve => {
              finishRetry = f => { made.push(f); resolve(f); };
            });
          }
          return Promise.resolve(fake(key));
        },
      }));
      const failedLease = cache.acquireLease('tex');
      expect(await failedLease.promise).toBeNull();

      const retryLease = cache.acquireLease('tex');
      await new Promise(resolve => setTimeout(resolve, 0));
      failedLease.release();
      finishRetry(fake('tex-retry'));
      const retryTex = await retryLease.promise;
      expect(retryTex).not.toBeNull();
      expect(made[0].disposed).toBe(false);

      failedLease.release();
      const other = cache.acquireLease('other');
      await other.promise;
      expect(made[0].disposed).toBe(false);

      retryLease.release();
      expect(made[0].disposed).toBe(true);
      other.release();
      cache.dispose();
    });

    it('isolates a failed legacy acquire release so it never cancels a newer acquireLease retry', async () => {
      let attempt = 0;
      let finishRetry!: (f: Fake) => void;
      const made: Fake[] = [];
      const cache = createTextureCache<Fake>(options({
        maxCount: 1,
        load: key => {
          attempt++;
          if (attempt === 1) return Promise.reject(new Error('transient'));
          if (key === 'tex') {
            return new Promise<Fake>(resolve => {
              finishRetry = f => { made.push(f); resolve(f); };
            });
          }
          return Promise.resolve(fake(key));
        },
      }));
      expect(await cache.acquire('tex')).toBeNull();

      const retryLease = cache.acquireLease('tex');
      await new Promise(resolve => setTimeout(resolve, 0));
      cache.release('tex');
      finishRetry(fake('tex-retry'));
      expect(await retryLease.promise).not.toBeNull();
      expect(made[0].disposed).toBe(false);

      const other = cache.acquireLease('other');
      await other.promise;
      expect(made[0].disposed).toBe(false);

      retryLease.release();
      expect(made[0].disposed).toBe(true);
      other.release();
      cache.dispose();
    });

    it('ignores an unmatched legacy release so it never cancels or evicts an acquireLease entry', async () => {
      let finish!: (f: Fake) => void;
      const made: Fake[] = [];
      const cache = createTextureCache<Fake>(options({
        maxCount: 1,
        load: key => key === 'tex'
          ? new Promise<Fake>(resolve => { finish = f => { made.push(f); resolve(f); }; })
          : Promise.resolve(fake(key)),
      }));
      const lease = cache.acquireLease('tex');
      await new Promise(resolve => setTimeout(resolve, 0));
      cache.release('tex');
      finish(fake('tex'));
      expect(await lease.promise).not.toBeNull();
      expect(made[0].disposed).toBe(false);

      cache.release('tex');
      const other = cache.acquireLease('other');
      await other.promise;
      expect(made[0].disposed).toBe(false);

      lease.release();
      expect(made[0].disposed).toBe(true);
      other.release();
      cache.dispose();
    });
  });

  describe('reconstructNormalZ', () => {
    it('flips the DirectX green channel to OpenGL and rebuilds Z', () => {
      const rgba = new Uint8ClampedArray([128, 200, 0, 0]);
      reconstructNormalZ(rgba);
      expect(rgba[1]).toBe(55);
      const yOpenGL = -(200 / 255 * 2 - 1);
      const z = Math.sqrt(1 - yOpenGL * yOpenGL);
      expect(rgba[2]).toBe(Math.round((z * 0.5 + 0.5) * 255));
      expect(rgba[3]).toBe(255);
    });

    it('turns a low DirectX green value into a high OpenGL green value', () => {
      const rgba = new Uint8ClampedArray([128, 50, 0, 0]);
      reconstructNormalZ(rgba);
      expect(rgba[1]).toBe(205);
    });

    it('keeps a flat normal pointing straight out', () => {
      const rgba = new Uint8ClampedArray([128, 128, 0, 0]);
      reconstructNormalZ(rgba);
      expect(rgba[2]).toBe(255);
    });
  });

  describe('glossToRoughnessInPlace', () => {
    it('inverts the green channel and leaves red, blue and alpha alone', () => {
      const rgba = new Uint8ClampedArray([10, 200, 30, 255]);
      glossToRoughnessInPlace(rgba);
      expect([...rgba]).toEqual([10, 55, 30, 255]);
    });
  });
});

describe('cellTextureLoad', () => {
  describe('fitSize', () => {
    it('leaves maps at or under the cap untouched', () => {
      expect(fitSize(1024, 512, CELL_TEXTURE_MAX_DIMENSION)).toEqual({ width: 1024, height: 512 });
    });

    it('scales an oversized map so its longest side is the cap and the aspect is kept', () => {
      expect(fitSize(4096, 2048, CELL_TEXTURE_MAX_DIMENSION)).toEqual({ width: 1024, height: 512 });
      expect(fitSize(1024, 4096, CELL_TEXTURE_MAX_DIMENSION)).toEqual({ width: 256, height: 1024 });
    });

    it('never returns a zero side', () => {
      expect(fitSize(1, 8192, CELL_TEXTURE_MAX_DIMENSION).width).toBe(1);
    });
  });

  describe('texture tiling', () => {
    afterEach(() => { vi.unstubAllGlobals(); vi.restoreAllMocks(); });

    it('loads a texture with the wrap modes of its tiling', async () => {
      vi.stubGlobal('Image', class {
        src = '';
        naturalWidth = 2;
        naturalHeight = 2;
        async decode() {}
      });
      const context = {
        imageSmoothingQuality: '',
        drawImage() {},
        getImageData: (_x: number, _y: number, w: number, h: number) => ({ data: new Uint8ClampedArray(w * h * 4) }),
      };
      vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(context as unknown as CanvasRenderingContext2D);

      const clamped = await loadPlainTexture('u', THREE.SRGBColorSpace, { tileU: false, tileV: true });
      expect(clamped.wrapS).toBe(THREE.ClampToEdgeWrapping);
      expect(clamped.wrapT).toBe(THREE.RepeatWrapping);

      const defaulted = await loadPlainTexture('u', THREE.SRGBColorSpace);
      expect(defaulted.wrapS).toBe(THREE.RepeatWrapping);
      expect(defaulted.wrapT).toBe(THREE.RepeatWrapping);
    });

    it('avoids getImageData CPU readback when downscaling a plain texture', async () => {
      vi.stubGlobal('Image', class {
        src = '';
        naturalWidth = 2048;
        naturalHeight = 2048;
        async decode() {}
      });
      const getImageData = vi.fn();
      const context = {
        imageSmoothingQuality: '',
        drawImage: vi.fn(),
        getImageData,
      };
      vi.spyOn(HTMLCanvasElement.prototype, 'getContext').mockReturnValue(context as unknown as CanvasRenderingContext2D);

      const tex = await loadPlainTexture('u', THREE.SRGBColorSpace);
      expect(tex).toBeInstanceOf(THREE.CanvasTexture);
      expect(context.drawImage).toHaveBeenCalledTimes(1);
      expect(getImageData).not.toHaveBeenCalled();
    });

    it('sets each axis independently', () => {
      const tex = new THREE.Texture();
      applyTextureTiling(tex, { tileU: true, tileV: false });
      expect([tex.wrapS, tex.wrapT]).toEqual([THREE.RepeatWrapping, THREE.ClampToEdgeWrapping]);
    });

    it('keys the cache by wrap mode and parses the key back', () => {
      const tiled = textureKey('plain', { tileU: true, tileV: true }, 'Textures\\A|b.dds');
      const clamped = textureKey('plain', { tileU: false, tileV: true }, 'Textures\\A|b.dds');
      expect(tiled).not.toBe(clamped);
      expect(parseTextureKey(clamped)).toEqual({
        kind: 'plain', tiling: { tileU: false, tileV: true }, rel: 'textures\\a|b.dds',
      });
    });
  });
});

describe('cellTextureReport', () => {
  describe('cellTextureReport', () => {
    it('counts shapes with no diffuse path per shader type', () => {
      const report = createTextureReport();
      countNoPath(report, 'BSLightingShaderProperty');
      countNoPath(report, 'BSLightingShaderProperty');
      countNoPath(report, 'BSEffectShaderProperty');
      expect(report.noPath.get('BSLightingShaderProperty')).toBe(2);
      expect(report.noPath.get('BSEffectShaderProperty')).toBe(1);
    });

    it('keeps the ten most frequent distinct missing paths', () => {
      const report = createTextureReport();
      for (let i = 0; i < 12; i++) {
        for (let k = 0; k <= i; k++) countMissing(report, `textures\\p${i}.dds`);
      }
      const top = topMissing(report);
      expect(top).toHaveLength(10);
      expect(top[0]).toEqual(['textures\\p11.dds', 12]);
      expect(top[9]).toEqual(['textures\\p2.dds', 3]);
      expect(report.missing.size).toBe(12);
    });

    it('snapshots the report so later counts do not change it', () => {
      const report = createTextureReport();
      countMissing(report, 'a.dds');
      countNoPath(report, 'BSLightingShaderProperty');
      const snap = snapshotTextureReport(report);
      countMissing(report, 'a.dds');
      countMaterialNotFound(report);
      expect(snap.missing.get('a.dds')).toBe(1);
      expect(snap.noPath.get('BSLightingShaderProperty')).toBe(1);
      expect(snap.materialNotFound).toBe(0);
    });

    it('formats material, shader and missing-path detail lines', () => {
      const report = createTextureReport();
      countMaterialNotFound(report);
      countMaterialNotFound(report);
      countNoPath(report, 'BSLightingShaderProperty');
      countMissing(report, 'textures\\x.dds');
      const lines = formatTextureReport(report);
      expect(lines[0]).toBe('2 materials not found (bgsm path set, no material resolved)');
      expect(lines).toContain('1 shape with no diffuse path, shader BSLightingShaderProperty');
      expect(lines).toContain('Missing textures, top 1 of 1:');
      expect(lines).toContain('  textures\\x.dds (x1)');
    });

    it('formats an empty report as no lines', () => {
      expect(formatTextureReport(createTextureReport())).toEqual([]);
    });
  });
});

describe('cellEffectMaterial', () => {
  function effect(overrides: Partial<NifEffectParams> = {}): NifEffectParams {
    return {
      baseColor: [1, 1, 1, 1],
      baseColorScale: 1,
      alphaBlend: true,
      alphaDstBlend: 0,
      useFalloff: false,
      falloffStartAngle: 0,
      falloffStopAngle: 1,
      falloffStartOpacity: 1,
      falloffStopOpacity: 1,
      emissiveColor: [0, 0, 0],
      emissiveMultiple: 1,
      softFalloffDepth: 0,
      vertexAlpha: false,
      twoSided: false,
      ...overrides,
    } as NifEffectParams;
  }

  const SHADER_VERTEX = '#include <common>\nvoid main() {\n#include <project_vertex>\n}';
  const SHADER_FRAGMENT = '#include <common>\nvoid main() {\n#include <color_fragment>\n#include <opaque_fragment>\n}';

  function compile(mat: THREE.MeshBasicMaterial) {
    const shader = {
      uniforms: {} as Record<string, { value: unknown }>,
      vertexShader: SHADER_VERTEX,
      fragmentShader: SHADER_FRAGMENT,
    };
    mat.onBeforeCompile(shader as unknown as THREE.WebGLProgramParametersWithUniforms, null as unknown as THREE.WebGLRenderer);
    return shader;
  }

  describe('effectMaterialPlan', () => {
    it('scales the base colour and clamps each channel to one', () => {
      const plan = effectMaterialPlan(effect({ baseColor: [0.5, 0.2, 0.9, 1], baseColorScale: 3 }));
      expect(plan.colour[0]).toBe(1);
      expect(plan.colour[1]).toBeCloseTo(0.6, 9);
      expect(plan.colour[2]).toBe(1);
    });

    it('takes the opacity from the base colour alpha and leaves falloff to the shader', () => {
      const plan = effectMaterialPlan(effect({
        baseColor: [1, 1, 1, 0.4], useFalloff: true, falloffStartOpacity: 0, falloffStopOpacity: 1,
      }));
      expect(plan.opacity).toBeCloseTo(0.4, 9);
      expect(plan.falloff).toEqual({ startAngle: 0, stopAngle: 1, startOpacity: 0, stopOpacity: 1 });
    });

    it('uses additive blending when the destination blend is zero, and normal blending otherwise', () => {
      expect(effectMaterialPlan(effect({ alphaDstBlend: 0 })).additive).toBe(true);
      expect(effectMaterialPlan(effect({ alphaDstBlend: 1 })).additive).toBe(false);
      expect(effectMaterialPlan(effect({ alphaDstBlend: undefined })).additive).toBe(true);
    });

    // Detects a screen or button glow with no alpha blending being drawn see-through and added onto the scene.
    it('neither blends nor adds when the effect has no alpha blending', () => {
      const plan = effectMaterialPlan(effect({ alphaBlend: false, alphaDstBlend: 0 }));
      expect(plan.blend).toBe(false);
      expect(plan.additive).toBe(false);
      const mat = makeCellEffectMaterial(effect({ alphaBlend: false }));
      expect(mat.transparent).toBe(false);
      expect(mat.depthWrite).toBe(true);
      expect(mat.blending).toBe(THREE.NormalBlending);
    });

    it('is two-sided only when the effect says so', () => {
      expect(effectMaterialPlan(effect({ twoSided: true })).twoSided).toBe(true);
      expect(effectMaterialPlan(effect({ twoSided: false })).twoSided).toBe(false);
    });

    it('falls back to a soft low-alpha additive glow without an effect block', () => {
      expect(effectMaterialPlan(undefined)).toEqual({
        colour: [1, 1, 1], opacity: EFFECT_DEFAULT_ALPHA, blend: true, additive: true, twoSided: true, vertexAlpha: false,
        falloff: null, hideable: true,
      });
      expect(EFFECT_DEFAULT_ALPHA).toBeLessThanOrEqual(0.2);
    });
  });

  describe('makeCellEffectMaterial', () => {
    it('builds a transparent, depth-neutral, unlit material that is flagged as an effect', () => {
      const mat = makeCellEffectMaterial(effect());
      expect(mat.transparent).toBe(true);
      expect(mat.depthWrite).toBe(false);
      expect(mat.toneMapped).toBe(false);
      expect(mat.userData.cellEffect).toBe(true);
      expect(mat.opacity).toBeLessThanOrEqual(1);
    });

    it('uses the blending, side and opacity of the effect block', () => {
      const mat = makeCellEffectMaterial(effect({ baseColor: [1, 0, 0, 0.6], alphaDstBlend: 1, twoSided: true }));
      expect(mat.blending).toBe(THREE.NormalBlending);
      expect(mat.side).toBe(THREE.DoubleSide);
      expect(mat.opacity).toBeCloseTo(0.6, 9);
      expect(mat.color.r).toBe(1);
    });

    it('defaults to a double-sided additive glow when the effect is missing', () => {
      const mat = makeCellEffectMaterial(undefined);
      expect(mat.blending).toBe(THREE.AdditiveBlending);
      expect(mat.side).toBe(THREE.DoubleSide);
      expect(mat.opacity).toBe(EFFECT_DEFAULT_ALPHA);
    });

    it('keeps the flat-colour shader path when there is no falloff, with its own cache key', () => {
      const mat = makeCellEffectMaterial(effect());
      const shader = compile(mat);
      expect(shader.uniforms.fxVertexAlpha.value).toBe(0);
      expect(shader.uniforms.fxFalloff.value).toEqual(new THREE.Vector4(0, 1, 1, 1));
      expect(shader.fragmentShader).not.toContain('fxNdotV');
      expect(mat.customProgramCacheKey()).toBe('cell-effect');
    });

    it('patches a view-angle falloff into the alpha when falloff is enabled', () => {
      const mat = makeCellEffectMaterial(effect({
        useFalloff: true, falloffStartAngle: 0.2, falloffStopAngle: 0.8, falloffStartOpacity: 0.1, falloffStopOpacity: 0.9,
      }));
      const shader = compile(mat);
      expect(shader.uniforms.fxFalloff.value).toEqual(new THREE.Vector4(0.2, 0.8, 0.1, 0.9));
      expect(shader.vertexShader).toContain('fxViewNormal = normalMatrix * normal;');
      expect(shader.fragmentShader).toContain('diffuseColor.a *= mix(fxFalloff.z, fxFalloff.w, fxT);');
      expect(mat.customProgramCacheKey()).toBe('cell-effect-falloff');
    });

    it('applies vertex alpha only when the effect asks for it', () => {
      expect(compile(makeCellEffectMaterial(effect({ vertexAlpha: true }))).uniforms.fxVertexAlpha.value).toBe(1);
      const shader = compile(makeCellEffectMaterial(effect({ vertexAlpha: false })));
      expect(shader.fragmentShader).toContain('diffuseColor.rgb *= vColor.rgb;');
      expect(shader.fragmentShader).toContain('mix(1.0, vColor.a, fxVertexAlpha)');
    });
  });

  describe('setCellEffectsVisible', () => {
    it('hides and shows only effect materials and leaves the others alone', () => {
      const scene = new THREE.Scene();
      const fx = new THREE.Mesh(new THREE.BufferGeometry(), makeCellEffectMaterial(effect()));
      const plain = new THREE.Mesh(new THREE.BufferGeometry(), new THREE.MeshBasicMaterial());
      scene.add(fx, plain);
      setCellEffectsVisible(scene, false);
      expect((fx.material as THREE.Material).visible).toBe(false);
      expect(plain.material.visible).toBe(true);
      expect(isMeshPickable(fx)).toBe(false);
      expect(isMeshPickable(plain)).toBe(true);
      setCellEffectsVisible(scene, true);
      expect((fx.material as THREE.Material).visible).toBe(true);
      expect(isMeshPickable(fx)).toBe(true);
    });

    // Regression: a box selection takes hidden mist references along, and Delete then removes them.
    it('leaves a hidden effect out of a box selection', () => {
      const scene = new THREE.Scene();
      const fx = new THREE.Mesh(new THREE.BufferGeometry(), makeCellEffectMaterial(effect()));
      scene.add(fx);
      const camera = new THREE.OrthographicCamera(-10, 10, 10, -10, 0, 100);
      camera.position.set(0, 0, 10);
      camera.updateMatrixWorld();
      const stage = { camera, renderer: { domElement: { getBoundingClientRect: () => ({ left: 0, top: 0, width: 100, height: 100 }) } } };
      const content = {
        refByKey: new Map([['a', { position: { x: 0, y: 0, z: 0 } }]]),
        keyToInstances: new Map([['a', [{ mesh: fx }]]]),
        worldCenter: new THREE.Vector3(),
      };
      const points = () => refScreenPointsOf(
        stage as unknown as Parameters<typeof refScreenPointsOf>[0],
        content as unknown as Parameters<typeof refScreenPointsOf>[1], undefined,
      ).map(point => point.key);
      expect(points()).toEqual(['a']);
      setCellEffectsVisible(scene, false);
      expect(points()).toEqual([]);
    });

    // Regression: hiding effects also removes solid surfaces drawn by the effect shader.
    it('keeps an effect surface that does not blend when effects are hidden', () => {
      const scene = new THREE.Scene();
      const solid = new THREE.Mesh(
        new THREE.BufferGeometry(), makeCellEffectMaterial({ ...effect(), alphaBlend: false }),
      );
      scene.add(solid);
      setCellEffectsVisible(scene, false);
      expect((solid.material as THREE.Material).visible).toBe(true);
      expect(isMeshPickable(solid)).toBe(true);
    });

    // Regression: glass floors and windows disappear along with the mist when effects are hidden.
    it('hides soft and palette effects but keeps a plain blended surface such as glass', () => {
      const scene = new THREE.Scene();
      const add = (overrides: Partial<NifEffectParams>) => {
        const material = makeCellEffectMaterial(effect({ alphaDstBlend: 7, ...overrides }));
        scene.add(new THREE.Mesh(new THREE.BufferGeometry(), material));
        return material;
      };
      const glass = add({});
      const soft = add({ softEffect: true });
      const palette = add({ paletteColor: true });
      const stain = add({ paletteAlpha: true });
      setCellEffectsVisible(scene, false);
      expect([glass, soft, palette, stain].map(material => material.visible)).toEqual([true, false, false, false]);
      setCellEffectsVisible(scene, true);
      expect([soft, palette, stain].every(material => material.visible)).toBe(true);
    });

    it('does not pick a mesh that is hidden by its own visibility flag', () => {
      const mesh = new THREE.Mesh(new THREE.BufferGeometry(), new THREE.MeshBasicMaterial());
      mesh.visible = false;
      expect(isMeshPickable(mesh)).toBe(false);
    });

    it('tracks pending texture state independently of the user effects toggle', () => {
      const scene = new THREE.Scene();
      const mat = makeCellEffectMaterial(effect());
      mat.userData[EFFECT_PENDING_FLAG] = true;
      syncEffectMaterialVisibility(mat);
      const fx = new THREE.Mesh(new THREE.BufferGeometry(), mat);
      scene.add(fx);

      setCellEffectsVisible(scene, true);
      expect(mat.visible).toBe(false);

      setCellEffectsVisible(scene, false);
      mat.userData[EFFECT_PENDING_FLAG] = false;
      syncEffectMaterialVisibility(mat);
      expect(mat.visible).toBe(false);

      setCellEffectsVisible(scene, true);
      expect(mat.visible).toBe(true);
    });
  });
});
