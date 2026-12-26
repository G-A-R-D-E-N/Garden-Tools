import { cleanup, render } from '@testing-library/react';
import * as THREE from 'three';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { CellPlacedReference } from '../../../core/backend';
import type { NifGeo } from '../../nif/nifGeo';
import { DEFAULT_LIGHTING_SETTINGS } from './cellLighting';
import CellViewport from './CellViewport';

type Spy = ReturnType<typeof vi.fn>;

const renderers = vi.hoisted(() => [] as { domElement: HTMLCanvasElement; renderLists: { dispose: Spy }; render: Spy; dispose: Spy }[]);

vi.mock('three', async importOriginal => {
  const actual = await importOriginal<typeof import('three')>();
  class FakeRenderer {
    domElement = document.createElement('canvas');
    outputColorSpace = '';
    toneMapping = 0;
    toneMappingExposure = 1;
    renderLists = { dispose: vi.fn() };
    setSize = vi.fn();
    setPixelRatio = vi.fn();
    render = vi.fn();
    dispose = vi.fn();
    constructor() { renderers.push(this); }
  }
  return { ...actual, WebGLRenderer: FakeRenderer };
});

const REFERENCE: CellPlacedReference = {
  formKey: '000001:Fallout4.esm',
  recordType: 'PlacedObject',
  baseType: 'STAT',
  baseFormKey: '000002:Fallout4.esm',
  modelPath: 'tri.nif',
  position: { x: 0, y: 0, z: 0 },
  rotation: { x: 0, y: 0, z: 0 },
  scale: 1,
};

const GEO: NifGeo = {
  fo4: true,
  shapes: [{ name: 'Tri', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [] }],
};

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('CellViewport scene lifetime', () => {
  it('mounts the canvas with the placed reference and releases the renderer and frame loop on unmount', () => {
    const cancelFrame = vi.fn();
    const disconnect = vi.fn();
    vi.stubGlobal('requestAnimationFrame', () => 7);
    vi.stubGlobal('cancelAnimationFrame', cancelFrame);
    vi.stubGlobal('ResizeObserver', class { observe() {} disconnect = disconnect; });

    const { container, unmount } = render(
      <CellViewport references={[REFERENCE]} geometry={{ 'tri.nif': GEO }} lightSettings={DEFAULT_LIGHTING_SETTINGS} />,
    );

    expect(renderers).toHaveLength(1);
    const [renderer] = renderers;
    expect(renderer.domElement.parentElement).toBe(container.querySelector('.cell-viewport'));
    const scene = renderer.render.mock.calls[0][0] as THREE.Scene;
    expect(scene.children.filter(child => child instanceof THREE.InstancedMesh)).toHaveLength(1);
    expect(renderer.dispose).not.toHaveBeenCalled();

    unmount();

    expect(renderer.dispose).toHaveBeenCalledOnce();
    expect(renderer.renderLists.dispose).toHaveBeenCalledOnce();
    expect(renderer.domElement.parentElement).toBeNull();
    expect(cancelFrame).toHaveBeenCalledWith(7);
    expect(disconnect).toHaveBeenCalledOnce();
  });
});
