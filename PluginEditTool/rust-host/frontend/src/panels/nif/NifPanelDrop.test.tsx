import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import NifPanel from './NifPanel';

vi.mock('./NifViewport', () => ({ default: () => null }));
vi.mock('./NifEditor', () => ({ default: () => null }));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: vi.fn() }) }));

const stage = vi.fn<(name: string, base64: string) => Promise<string>>();
const geo = vi.fn<(path: string) => Promise<string>>();
const tree = vi.fn<(path: string) => Promise<string>>();
const inspect = vi.fn<(path: string) => Promise<string>>();
const openFolder = vi.fn<(path: string) => Promise<string>>();
const importNif = vi.fn<(objPath: string, outNif: string, material: string, texDiffuse: string,
  texNormal: string, collision: string, fromBlender: boolean, massKg: number, overwrite: boolean) => Promise<string>>();

function stubBridge() {
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: {
        nif: { StageDroppedFile: stage, Geo: geo, Tree: tree, Import: importNif, OpenFolder: openFolder, ConnectPoints: vi.fn(async () => '[]') },
        material: { Inspect: inspect },
      },
    },
  });
}

function dropZone() {
  const zone = document.querySelector('.papyrus-drop');
  if (!zone) throw new Error('no drop zone rendered');
  return zone;
}

function drop(name: string) {
  fireEvent.drop(dropZone(), { dataTransfer: { files: [new File(['payload'], name)] } });
}

function runLabel() {
  return document.querySelector('.papyrus-run')?.textContent ?? '';
}

function fieldValue(pattern: RegExp) {
  return (screen.getByPlaceholderText(pattern) as HTMLInputElement).value;
}

beforeEach(() => {
  vi.clearAllMocks();
  localStorage.clear();
  stage.mockImplementation(async (name: string) => 'C:\\staged\\' + name);
  geo.mockResolvedValue(JSON.stringify({ shapes: [] }));
  tree.mockResolvedValue(JSON.stringify({ blocks: [] }));
  inspect.mockResolvedValue(JSON.stringify({ fields: [] }));
  importNif.mockResolvedValue('RESULT: import OK');
  stubBridge();
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('NIF drop routing', () => {
  it('loads a mesh handed over by another panel even when the NIF panel is already open', async () => {
    const handled = vi.fn();
    const { rerender } = render(<NifPanel onClose={() => {}} onOpenRequestHandled={handled} />);
    rerender(<NifPanel onClose={() => {}} openRequest={{ path: 'C:\\cache\\asset_1.nif' }} onOpenRequestHandled={handled} />);
    await waitFor(() => expect(geo).toHaveBeenCalledWith('C:\\cache\\asset_1.nif'));
    expect(handled).toHaveBeenCalledTimes(1);
    expect(fieldValue(/drag a \.nif here/)).toBe('C:\\cache\\asset_1.nif');
  });

  it('loads a dropped .nif through the staged path in view mode', async () => {
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.nif');
    await waitFor(() => expect(geo).toHaveBeenCalledWith('C:\\staged\\mesh.nif'));
    expect(stage).toHaveBeenCalledWith('mesh.nif', expect.any(String));
    expect(fieldValue(/drag a \.nif here/)).toBe('C:\\staged\\mesh.nif');
  });

  it('loads a dropped .nif as a tree in edit mode', async () => {
    localStorage.setItem('nif.mode', 'edit');
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.nif');
    await waitFor(() => expect(tree).toHaveBeenCalledWith('C:\\staged\\mesh.nif'));
    await waitFor(() => expect(geo).toHaveBeenCalledWith('C:\\staged\\mesh.nif'));
  });

  it('sends a dropped .nif in import mode to inspect', async () => {
    localStorage.setItem('nif.mode', 'import');
    render(<NifPanel onClose={() => {}} />);
    expect(runLabel()).toContain('Author NIF');
    drop('mesh.nif');
    await waitFor(() => expect(runLabel()).toContain('Inspect'));
    expect(geo).not.toHaveBeenCalled();
    expect(tree).not.toHaveBeenCalled();
  });

  it('loads a dropped material in materials mode', async () => {
    localStorage.setItem('nif.mode', 'materials');
    render(<NifPanel onClose={() => {}} />);
    drop('skin.bgsm');
    await waitFor(() => expect(inspect).toHaveBeenCalledWith('C:\\staged\\skin.bgsm'));
    expect(fieldValue(/drag a \.bgsm/)).toBe('C:\\staged\\skin.bgsm');
  });

  it('routes a dropped .obj to the import path', async () => {
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.obj');
    await waitFor(() => expect(runLabel()).toContain('Author NIF'));
    expect(fieldValue(/drag a \.obj here/)).toBe('C:\\staged\\mesh.obj');
    expect(geo).not.toHaveBeenCalled();
  });

  it('loads the staged path, not the path typed before the drop', async () => {
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/drag a \.nif here/), { target: { value: 'typed.nif' } });
    drop('dropped.nif');
    await waitFor(() => expect(geo).toHaveBeenCalledWith('C:\\staged\\dropped.nif'));
    expect(geo).not.toHaveBeenCalledWith('typed.nif');
    expect(fieldValue(/drag a \.nif here/)).toBe('C:\\staged\\dropped.nif');
  });
});

describe('NIF drop failures', () => {
  it('reports a staged drop the host rejected', async () => {
    localStorage.setItem('nif.mode', 'inspect');
    stage.mockResolvedValue('ERR: unsupported file');
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.nif');
    await screen.findByText(/drop failed -- ERR: unsupported file/);
    expect(geo).not.toHaveBeenCalled();
    expect(tree).not.toHaveBeenCalled();
  });

  it('reports a rejected drop with the host message', async () => {
    localStorage.setItem('nif.mode', 'inspect');
    stage.mockRejectedValue(new Error('stage exploded'));
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.nif');
    await screen.findByText(/drop failed -- stage exploded/);
  });

  it('logs a successful drop', async () => {
    localStorage.setItem('nif.mode', 'inspect');
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.nif');
    await screen.findByText(/dropped mesh\.nif/);
  });
});

describe('NIF import collision choice', () => {
  function openImport() {
    localStorage.setItem('nif.mode', 'import');
    localStorage.setItem('nif.objPath', 'C:\\mods\\quad.obj');
    localStorage.setItem('nif.outNif', 'C:\\mods\\quad.nif');
    render(<NifPanel onClose={() => {}} />);
  }

  it('leaves collision at none and sends it with a zero mass by default', async () => {
    openImport();
    expect((screen.getByLabelText(/^Collision/) as HTMLSelectElement).value).toBe('none');
    fireEvent.click(screen.getByRole('button', { name: /Author NIF/ }));
    await waitFor(() => expect(importNif).toHaveBeenCalledWith(
      'C:\\mods\\quad.obj', 'C:\\mods\\quad.nif', '', '', '', 'none', false, 0, false));
  });

  it('reports an RPC failure when opening the imported output folder', async () => {
    openFolder.mockRejectedValueOnce(new Error('folder unavailable'));
    openImport();
    fireEvent.click(screen.getByRole('button', { name: /Author NIF/ }));
    fireEvent.click(await screen.findByRole('button', { name: 'Open folder' }));
    expect((await screen.findAllByText(/folder unavailable/)).length).toBeGreaterThan(0);
    expect(openFolder).toHaveBeenCalledWith('C:\\mods\\quad.nif');
  });

  it('sends box when Box is chosen', async () => {
    openImport();
    fireEvent.change(screen.getByLabelText(/^Collision/), { target: { value: 'box' } });
    fireEvent.click(screen.getByRole('button', { name: /Author NIF/ }));
    await waitFor(() => expect(importNif).toHaveBeenCalledWith(
      'C:\\mods\\quad.obj', 'C:\\mods\\quad.nif', '', '', '', 'box', false, 0, false));
  });

  it('sends the hull mass only for a hull', async () => {
    openImport();
    fireEvent.change(screen.getByLabelText(/^Collision/), { target: { value: 'hull' } });
    fireEvent.change(screen.getByPlaceholderText('e.g. 12'), { target: { value: '12' } });
    fireEvent.click(screen.getByRole('button', { name: /Author NIF/ }));
    await waitFor(() => expect(importNif).toHaveBeenCalledWith(
      'C:\\mods\\quad.obj', 'C:\\mods\\quad.nif', '', '', '', 'hull', false, 12, false));
  });

  it('reads the old boolean box preference as Box', async () => {
    localStorage.setItem('nif.collision', '1');
    openImport();
    expect((screen.getByLabelText(/^Collision/) as HTMLSelectElement).value).toBe('box');
  });
});

describe('NIF drop of glTF and staged context (audit 142, 143)', () => {
  it('refuses a dropped .gltf before staging it, because its external buffers are not copied', async () => {
    localStorage.setItem('nif.mode', 'import');
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.gltf');
    await screen.findByText(/drop refused -- a dropped \.gltf/);
    expect(stage).not.toHaveBeenCalled();
    expect(fieldValue(/drag a \.glb or \.gltf here/)).toBe('');
  });

  it('imports a dropped self-contained .glb from its staged path', async () => {
    localStorage.setItem('nif.mode', 'import');
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.glb');
    await waitFor(() => expect(fieldValue(/drag a \.glb or \.gltf here/)).toBe('C:\\staged\\mesh.glb'));
  });

  // Regression: a dropped .fbx that is staged but never reaches the FBX source field.
  it('puts a dropped .fbx in the FBX source field', async () => {
    localStorage.setItem('nif.mode', 'import');
    render(<NifPanel onClose={() => {}} />);
    drop('model.fbx');
    await waitFor(() => expect(fieldValue(/drag a \.fbx here/)).toBe('C:\\staged\\model.fbx'));
  });

  it('states that a dropped NIF resolves textures without its original Data folder', async () => {
    render(<NifPanel onClose={() => {}} />);
    drop('mesh.nif');
    await screen.findByText(/Dropped copy: textures and materials resolve only/);
  });

  it('does not state the dropped-copy limit for a NIF loaded by typed path', async () => {
    render(<NifPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/drag a \.nif here/), { target: { value: 'typed.nif' } });
    fireEvent.click(screen.getByRole('button', { name: 'Load & View' }));
    await waitFor(() => expect(geo).toHaveBeenCalledWith('typed.nif'));
    expect(screen.queryByText(/Dropped copy/)).toBeNull();
  });
});
