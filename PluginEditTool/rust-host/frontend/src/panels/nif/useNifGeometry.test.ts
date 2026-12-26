import { act, cleanup, renderHook } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { useNifGeometry } from './useNifGeometry';

const reply = (verts: number) => JSON.stringify({
  fo4: true,
  shapes: [{ name: 'Tri', verts: new Array(verts * 3).fill(0), tris: [0, 1, 2], normals: [], uvs: [] }],
});

function mount(Geo: (path: string) => Promise<string>, GetTexture?: () => Promise<string>) {
  vi.stubGlobal('chrome', { webview: { hostObjects: { nif: { Geo, GetTexture } } } });
  const appendLog = vi.fn();
  const view = renderHook(() => useNifGeometry({ nifPath: '', texRoot: '', setBusy: vi.fn(), appendLog }));
  return { ...view, appendLog };
}

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

describe('useNifGeometry', () => {
  it('discards a reply for a mesh that was replaced before it arrived', async () => {
    let finishSlow: (json: string) => void = () => undefined;
    const { result, appendLog } = mount(path => (path === 'slow.nif'
      ? new Promise<string>(resolve => { finishSlow = resolve; })
      : Promise.resolve(reply(3))));

    let slow: Promise<void> = Promise.resolve();
    act(() => { slow = result.current.loadGeo('slow.nif'); });
    await act(() => result.current.loadGeo('fast.nif'));
    await act(async () => { finishSlow(reply(4)); await slow; });

    expect(result.current.geoPath).toBe('fast.nif');
    expect(result.current.geoInfo).toContain('3 verts');
    expect(appendLog).toHaveBeenCalledTimes(1);
  });

  it('logs a texture the host could not decode and shows the mesh untextured', async () => {
    const { result, appendLog } = mount(async () => reply(3), async () => { throw new Error('TextureDecodeFailed: a.dds'); });
    await act(() => result.current.loadGeo('a.nif'));

    await expect(result.current.loadTexture('a.dds')).resolves.toBe('');

    expect(appendLog).toHaveBeenLastCalledWith(expect.stringContaining('TextureDecodeFailed: a.dds'));
  });

  it('clears the vertex selection when another mesh loads', async () => {
    const { result } = mount(async () => reply(3));
    await act(() => result.current.loadGeo('a.nif'));
    act(() => result.current.onUvSelection(0, [1]));
    expect(result.current.uvSel).toEqual({ block: 0, verts: [1] });

    await act(() => result.current.loadGeo('b.nif'));

    expect(result.current.uvSel).toBeNull();
  });
});
