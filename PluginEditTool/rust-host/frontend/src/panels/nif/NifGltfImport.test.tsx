import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { NifCollisionShape, NifFbxUpAxis } from '../../core/backend';
import { DialogProvider } from '../../core/dialogs';
import NifFbxImport from './NifFbxImport';
import NifGltfImport from './NifGltfImport';
import NifTurn from './NifTurn';

const importGltf = vi.fn<(gltf: string, out: string, material: string, texD: string, texN: string,
  collision: NifCollisionShape, skeleton: string, overwrite: boolean) => Promise<string>>();

const GLTF = 'C:\\in\\thing.glb';
const OUT = 'C:\\out\\thing.nif';

function renderImport() {
  const onResult = vi.fn();
  const appendLog = vi.fn();
  render(<NifGltfImport gltfPath={GLTF} outNif={OUT} skeleton={''} material={''} texDiffuse={''} texNormal={''}
    collision={'none'} onResult={onResult} appendLog={appendLog} />, { wrapper: DialogProvider });
  return { onResult, appendLog };
}

beforeEach(() => {
  vi.clearAllMocks();
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: { nif: { ImportGltf: importGltf } },
    },
  });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('NifGltfImport', () => {
  it('imports the glTF to the chosen output path', async () => {
    importGltf.mockResolvedValue('RESULT: import glTF OK (in-process)\nSaved: C:\\out\\thing.nif');
    const { onResult, appendLog } = renderImport();

    fireEvent.click(screen.getByRole('button', { name: 'Import glTF' }));

    await waitFor(() => expect(onResult).toHaveBeenCalledWith('RESULT: import glTF OK (in-process)\nSaved: C:\\out\\thing.nif'));
    expect(importGltf).toHaveBeenCalledWith(GLTF, OUT, '', '', '', 'none', '', false);
    expect(appendLog).toHaveBeenCalledWith(expect.stringContaining('import thing.glb'));
  });

  it('replaces an existing NIF only after the user confirms the overwrite', async () => {
    importGltf
      .mockResolvedValueOnce('EXISTS: Refusing to replace an existing file without overwrite: C:\\out\\thing.nif')
      .mockResolvedValueOnce('RESULT: import glTF OK (in-process)');
    const { onResult } = renderImport();

    fireEvent.click(screen.getByRole('button', { name: 'Import glTF' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Overwrite' }));

    await waitFor(() => expect(onResult).toHaveBeenCalledWith('RESULT: import glTF OK (in-process)'));
    expect(importGltf).toHaveBeenNthCalledWith(1, GLTF, OUT, '', '', '', 'none', '', false);
    expect(importGltf).toHaveBeenNthCalledWith(2, GLTF, OUT, '', '', '', 'none', '', true);
  });

  it('leaves an existing NIF alone when the overwrite is cancelled', async () => {
    importGltf.mockResolvedValue('EXISTS: Refusing to replace an existing file without overwrite: C:\\out\\thing.nif');
    const { onResult } = renderImport();

    fireEvent.click(screen.getByRole('button', { name: 'Import glTF' }));
    fireEvent.click(await screen.findByRole('button', { name: 'Cancel' }));

    await waitFor(() => expect(onResult).toHaveBeenCalledWith('Import cancelled -- thing.nif was left unchanged.'));
    expect(importGltf).toHaveBeenCalledTimes(1);
  });

  it('refuses hull collision without calling the host', async () => {
    const onResult = vi.fn();
    const appendLog = vi.fn();
    render(<NifGltfImport gltfPath={GLTF} outNif={OUT} skeleton={''} material={''} texDiffuse={''} texNormal={''}
      collision={'hull'} onResult={onResult} appendLog={appendLog} />, { wrapper: DialogProvider });

    fireEvent.click(screen.getByRole('button', { name: 'Import glTF' }));

    await waitFor(() => expect(onResult).toHaveBeenCalledWith(expect.stringContaining('does not support hull')));
    expect(importGltf).not.toHaveBeenCalled();
  });

  it('shows a host refusal in the output instead of the previous result', async () => {
    importGltf.mockRejectedValue(new Error('glTF primitive Body is skinned, but no skeleton NIF was chosen'));
    const { onResult } = renderImport();

    fireEvent.click(screen.getByRole('button', { name: 'Import glTF' }));

    await waitFor(() => expect(onResult).toHaveBeenCalledWith('Error: glTF primitive Body is skinned, but no skeleton NIF was chosen'));
  });
});

describe('NifFbxImport', () => {
  const importFbx = vi.fn<(fbx: string, out: string, material: string, texD: string, texN: string, collision: NifCollisionShape,
    skeleton: string, overwrite: boolean, upAxis: NifFbxUpAxis, yaw: number, drop: boolean) => Promise<string>>();

  const FBX = 'C:\\in\\thing.fbx';

  function renderFbxImport() {
    const onResult = vi.fn();
    render(<NifFbxImport fbxPath={FBX} outNif={OUT} skeleton={''} material={''} texDiffuse={''} texNormal={''}
      collision={'box'} onResult={onResult} appendLog={vi.fn()} />, { wrapper: DialogProvider });
    return { onResult };
  }

  beforeEach(() => {
    vi.clearAllMocks();
    vi.stubGlobal('chrome', {
      webview: {
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
        hostObjects: { nif: { ImportFbx: importFbx } },
      },
    });
  });

  // Regression: a chosen axis, turn or ground option that never reaches the host, or reaches it as a string.
  it('sends the axis, turn and ground choices to the host', async () => {
    importFbx.mockResolvedValue('RESULT: import FBX OK (in-process)');
    const { onResult } = renderFbxImport();

    fireEvent.change(screen.getByLabelText('FBX up axis'), { target: { value: 'y' } });
    fireEvent.change(screen.getByLabelText('FBX turn about the up axis'), { target: { value: '90' } });
    fireEvent.click(screen.getByLabelText(/Rest the FBX model on the ground/));
    fireEvent.click(screen.getByRole('button', { name: 'Import FBX' }));

    await waitFor(() => expect(onResult).toHaveBeenCalledWith('RESULT: import FBX OK (in-process)'));
    expect(importFbx).toHaveBeenCalledWith(FBX, OUT, '', '', '', 'box', '', false, 'y', 90, true);
  });

  // Regression: an existing NIF replaced without the user's confirmation.
  it('replaces an existing NIF only after the user confirms the overwrite', async () => {
    importFbx
      .mockResolvedValueOnce('EXISTS: Refusing to replace an existing file without overwrite: C:\\out\\thing.nif')
      .mockResolvedValueOnce('RESULT: import FBX OK (in-process)');
    renderFbxImport();

    fireEvent.click(screen.getByRole('button', { name: 'Import FBX' }));
    expect(importFbx).toHaveBeenCalledTimes(1);
    fireEvent.click(await screen.findByRole('button', { name: 'Overwrite' }));

    await waitFor(() => expect(importFbx).toHaveBeenNthCalledWith(2, FBX, OUT, '', '', '', 'box', '', true, 'file', 0, false));
  });
});

describe('NifTurn', () => {
  const turnModel = vi.fn<(nif: string, out: string, overwrite: boolean, yaw: number, yUp: boolean, drop: boolean) => Promise<string>>();
  const browseForSave = vi.fn<(title: string, filter: string) => Promise<string>>();

  const SOURCE_NIF = 'C:\\in\\thing.nif';
  const TURNED = 'C:\\out\\turned.nif';

  beforeEach(() => {
    vi.clearAllMocks();
    vi.stubGlobal('chrome', {
      webview: {
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
        hostObjects: { nif: { TurnModel: turnModel, BrowseForSave: browseForSave } },
      },
    });
  });

  // Regression: a turn or ground choice that never reaches the host, or reaches it as a string.
  it('sends the turn, up axis and ground choices to the host', async () => {
    browseForSave.mockResolvedValue(TURNED);
    turnModel.mockResolvedValue('RESULT: turn model OK (in-process)');
    const onResult = vi.fn();
    render(<NifTurn nifPath={SOURCE_NIF} onResult={onResult} appendLog={vi.fn()} />, { wrapper: DialogProvider });
    const save = screen.getByRole('button', { name: 'Save turned model…' });
    expect((save as HTMLButtonElement).disabled).toBe(true);

    fireEvent.change(screen.getByLabelText('Turn about the up axis'), { target: { value: '90' } });
    fireEvent.click(screen.getByLabelText(/Rest the model on the ground/));
    fireEvent.click(save);

    await waitFor(() => expect(onResult).toHaveBeenCalled());
    expect(turnModel).toHaveBeenCalledWith(SOURCE_NIF, TURNED, false, 90, false, true);
  });
});
