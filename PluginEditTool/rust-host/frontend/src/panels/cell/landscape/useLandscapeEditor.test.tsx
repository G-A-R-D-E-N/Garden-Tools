import * as THREE from 'three';
import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import useLandscapeEditor, { type LandscapeAttach } from './useLandscapeEditor';
import { ALPHA_CELLS, LAND_VERTICES } from './landModel';
import type { CellHost, CellLandResult } from '../../../core/backend';

const land: CellLandResult = {
  cellFormKey: '000901:Base.esm', landFormKey: '000980:Base.esm', width: 33, height: 33, offset: 0,
  heights: new Array<number>(LAND_VERTICES).fill(0),
};

const paintReply = (layers: object[] = [{ base: true, quadrant: 0, layer: 65535, texture: '000810:Base.esm', textureName: 'TexA', alpha: null }]) =>
  JSON.stringify({ cellFormKey: land.cellFormKey, landFormKey: land.landFormKey, hasColors: false, colors: [], layers });

const fixture = (reply: () => Promise<string>) => {
  const cell = {
    GetCellLandPaint: vi.fn<CellHost['GetCellLandPaint']>(reply),
    SetCellLand: vi.fn<CellHost['SetCellLand']>(async () => '{}'),
    SetCellLandPaint: vi.fn<CellHost['SetCellLandPaint']>(async () => '{}'),
  };
  const onActivate = vi.fn();
  const attachRef: { current: LandscapeAttach | null } = { current: null };
  const section = {
    cell: cell as unknown as CellHost,
    appendLog: vi.fn(),
    ensurePatch: async () => 'Patch.esp' as string | null,
    exclusive: (run: () => Promise<boolean>) => run(),
    mutate: async (_label: string, _patch: string, _from: string | null, act: (c: CellHost, sessionId: number | null) => Promise<string | null>) =>
      act(cell as unknown as CellHost, 7),
  };
  function Harness({ terrain = land }: { terrain?: CellLandResult }) {
    const editor = useLandscapeEditor({ section, land: terrain, gridX: 0, gridY: 0, onActivate });
    attachRef.current = editor.attach;
    return <>{editor.element}</>;
  }
  return { cell, onActivate, attachRef, Harness };
};

const sceneHost = () => {
  const mount = document.createElement('div');
  const canvas = document.createElement('canvas');
  mount.appendChild(canvas);
  document.body.appendChild(mount);
  canvas.getBoundingClientRect = () => ({ left: 0, top: 0, width: 800, height: 600, right: 800, bottom: 600, x: 0, y: 0, toJSON: () => ({}) });
  const camera = new THREE.PerspectiveCamera(55, 800 / 600, 1, 100000);
  camera.up.set(0, 1, 0);
  camera.position.set(2048, 2048, 6000);
  camera.lookAt(2048, 2048, 0);
  camera.updateMatrixWorld();
  return { canvas, host: { scene: new THREE.Scene(), camera, canvas, controls: { enabled: true }, worldCenter: new THREE.Vector3(), paneActive: () => true } };
};

afterEach(() => {
  cleanup();
  document.body.innerHTML = '';
});

describe('useLandscapeEditor', () => {
  it('shows the quadrant texture slots as n/6 once the paint data is read and the scene is attached', async () => {
    const { Harness, attachRef, cell } = fixture(async () => paintReply());
    render(<Harness />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalledWith(land.cellFormKey));
    const { host } = sceneHost();
    let detach = () => {};
    await act(async () => { detach = attachRef.current!(host); });
    expect(await screen.findByText('1/6')).toBeTruthy();
    expect(screen.getAllByText(/\/6$/)).toHaveLength(4);
    expect(screen.getByText('TexA (base)')).toBeTruthy();
    act(() => detach());
  });

  it('H mode shows the terrain, a stroke saves heights to the patch and the tab is opened', async () => {
    const { Harness, attachRef, cell, onActivate } = fixture(async () => paintReply());
    render(<Harness />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalled());
    const { host, canvas } = sceneHost();
    await act(async () => { attachRef.current!(host); });
    fireEvent.click(screen.getByRole('button', { name: /Landscape mode off/ }));
    expect(onActivate).toHaveBeenCalledTimes(1);
    expect(screen.getByRole('button', { name: /Landscape mode on/ })).toBeTruthy();
    const press = (type: string) => canvas.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, clientX: 400, clientY: 300, button: 0 }));
    await act(async () => { press('pointerdown'); press('pointerup'); });
    await waitFor(() => expect(cell.SetCellLand).toHaveBeenCalledTimes(1));
    const [cellKey, patch, heights] = cell.SetCellLand.mock.calls[0];
    expect([cellKey, patch]).toEqual([land.cellFormKey, 'Patch.esp']);
    expect((cell.SetCellLand.mock.calls[0] as unknown[])[3]).toBe(7);
    expect(heights).toHaveLength(LAND_VERTICES);
    expect(Math.max(...heights)).toBeGreaterThan(0);
  });

  it('drops its own edit when the terrain reloads, so a stroke after undo starts from the reloaded heights', async () => {
    const { Harness, attachRef, cell } = fixture(async () => paintReply());
    const view = render(<Harness />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalled());
    const { host, canvas } = sceneHost();
    await act(async () => { attachRef.current!(host); });
    fireEvent.click(screen.getByRole('button', { name: /Landscape mode off/ }));
    const press = (type: string) => canvas.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, clientX: 400, clientY: 300, button: 0 }));
    await act(async () => { press('pointerdown'); press('pointerup'); });
    await waitFor(() => expect(cell.SetCellLand).toHaveBeenCalledTimes(1));
    view.rerender(<Harness terrain={{ ...land, heights: new Array<number>(LAND_VERTICES).fill(0) }} />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalledTimes(2));
    await act(async () => { press('pointerdown'); press('pointerup'); });
    await waitFor(() => expect(cell.SetCellLand).toHaveBeenCalledTimes(2));
    expect(Math.max(...cell.SetCellLand.mock.calls[1][2])).toBe(Math.max(...cell.SetCellLand.mock.calls[0][2]));
  });

  it.each([['before', true], ['after', false]])(
    'after a stale refusal strokes build on the reloaded terrain when it arrives %s the reply', async (_, early) => {
      let reads = 0;
      const { Harness, attachRef, cell } = fixture(() => (++reads === 1 ? Promise.resolve(paintReply()) : new Promise<string>(() => {})));
      let refuse = () => {};
      cell.SetCellLand.mockImplementationOnce(() => new Promise<string>((_resolve, reject) => {
        refuse = () => reject(new Error('CellLandStale: this patch already has its own terrain for this cell'));
      }));
      const view = render(<Harness />);
      await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalled());
      const { host, canvas } = sceneHost();
      await act(async () => { attachRef.current!(host); });
      fireEvent.click(screen.getByRole('button', { name: /Landscape mode off/ }));
      const press = (type: string) => canvas.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, clientX: 400, clientY: 300, button: 0 }));
      const stroke = () => act(async () => { press('pointerdown'); press('pointerup'); });
      const reload = () => view.rerender(<Harness terrain={{ ...land, heights: new Array<number>(LAND_VERTICES).fill(800) }} />);
      await stroke();
      await waitFor(() => expect(cell.SetCellLand).toHaveBeenCalledTimes(1));
      if (early) reload();
      await act(async () => { refuse(); });
      if (!early) {
        await stroke();
        expect(cell.SetCellLand).toHaveBeenCalledTimes(1);
        reload();
      }
      await stroke();
      await waitFor(() => expect(cell.SetCellLand).toHaveBeenCalledTimes(2));
      expect(Math.min(...cell.SetCellLand.mock.calls[1][2])).toBe(800);
    });

  it('has no paint until the read for a reloaded terrain returns, so it never edits the previous snapshot paint', async () => {
    let calls = 0;
    const { Harness, attachRef, cell } = fixture(() => (++calls === 1 ? Promise.resolve(paintReply()) : new Promise<string>(() => {})));
    const view = render(<Harness />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalled());
    const { host } = sceneHost();
    await act(async () => { attachRef.current!(host); });
    expect(await screen.findByText('1/6')).toBeTruthy();
    view.rerender(<Harness terrain={{ ...land }} />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalledTimes(2));
    expect(screen.queryByText('1/6')).toBeNull();
  });

  it('a texture stroke on the shared centre vertex sends a layer for every quadrant it touches and updates the slot count', async () => {
    const { Harness, attachRef, cell } = fixture(async () => paintReply());
    render(<Harness />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalled());
    const { host, canvas } = sceneHost();
    await act(async () => { attachRef.current!(host); });
    fireEvent.click(screen.getByRole('button', { name: /Landscape mode off/ }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Paint texture' }) as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(screen.getByRole('button', { name: 'Paint texture' }));
    fireEvent.click(screen.getByRole('button', { name: 'TexA (base)' }));
    const press = (type: string) => canvas.dispatchEvent(new MouseEvent(type, { bubbles: true, cancelable: true, clientX: 400, clientY: 300, button: 0 }));
    await act(async () => { press('pointerdown'); press('pointerup'); });
    await waitFor(() => expect(cell.SetCellLandPaint).toHaveBeenCalledTimes(1));
    expect((cell.SetCellLandPaint.mock.calls[0] as unknown[])[3]).toBe(7);
    const payload = cell.SetCellLandPaint.mock.calls[0][2] as { colors?: number[]; layers: { base: boolean; alpha?: number[] }[] };
    expect(payload.colors).toBeUndefined();
    expect(payload.layers).toHaveLength(4);
    expect(payload.layers.filter(layer => layer.base)).toHaveLength(1);
    const blended = payload.layers.filter(layer => !layer.base);
    expect(blended).toHaveLength(3);
    for (const layer of blended) expect(layer.alpha).toHaveLength(ALPHA_CELLS);
    await waitFor(() => expect(screen.getAllByText('1/6').length).toBe(4));
  });

  it('keeps the height tools when the paint data cannot be read and says so', async () => {
    const { Harness, cell } = fixture(async () => { throw new Error('boom'); });
    render(<Harness />);
    await waitFor(() => expect(cell.GetCellLandPaint).toHaveBeenCalled());
    expect(await screen.findByText(/Texture and colour data could not be read: boom/)).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Paint texture' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByRole('button', { name: 'Raise' }) as HTMLButtonElement).disabled).toBe(false);
  });
});
