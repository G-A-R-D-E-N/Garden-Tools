import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import * as THREE from 'three';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import NifViewport from './NifViewport';
import { attachViewportKeys } from './nifViewportKeys';
import type { NifGeo } from './nifGeo';
import type { CollisionGeo } from '../../util/collisionGeometry';
import { DialogProvider } from '../../core/dialogs';
import { unsavedLabels } from '../../core/unsavedWork';
import VehiclePanel from '../vehicle/VehiclePanel';
import { cutGeometry, globalTriangle, slicePlane, type CutReply } from '../vehicle/vehicleModel';

const rendered = vi.hoisted(() => ({ scene: null as unknown, camera: null as unknown }));

vi.mock('three', async importOriginal => {
  const actual = await importOriginal<typeof import('three')>();
  class FakeRenderer {
    domElement = document.createElement('canvas');
    setSize() {}
    setPixelRatio() {}
    render(scene: unknown, camera: unknown) { rendered.scene = scene; rendered.camera = camera; }
    dispose() {}
  }
  class FakeTextureLoader {
    load(_url: string, onLoad: (tex: import('three').Texture) => void) { onLoad(new actual.Texture()); }
  }
  return { ...actual, WebGLRenderer: FakeRenderer, TextureLoader: FakeTextureLoader };
});

vi.mock('three/addons/controls/OrbitControls.js', async () => {
  const { Vector3 } = await import('three');
  return {
  OrbitControls: class {
    target = new Vector3();
    enabled = true;
    mouseButtons: Record<string, unknown> = {};
    enableDamping = false;
    dampingFactor = 0;
    update() {}
    dispose() {}
  },
  };
});

const GEO: NifGeo = {
  fo4: true,
  shapes: [{ name: 'Tri', verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs: [], block: 7 }],
};

const COLLISION: CollisionGeo = {
  bodies: [{
    node: 'Col', motion: 'static',
    transform: { t: [0, 0, 0], r: [1, 0, 0, 0, 1, 0, 0, 0, 1], s: 1 },
    shapes: [{ vertices: [0, 0, 0, 1, 0, 0, 0, 1, 0], triangles: [0, 1, 2] }],
  }],
  skipped: [],
};

const HIGHLIGHT = { block: 7, verts: [0] };

const scene = () => rendered.scene as THREE.Scene;

it('orbits, zooms, resets and toggles wireframe from the keyboard', () => {
  const onToggleWireframe = vi.fn();
  render(<NifViewport data={GEO} wireframe={false} textured={false} onToggleWireframe={onToggleWireframe} />);
  const view = screen.getByLabelText(/^NIF viewport/);
  const camera = rendered.camera as THREE.PerspectiveCamera;
  const centre = new THREE.Vector3(0.5, 0.5, 0);
  const home = camera.position.clone();
  const distance = () => camera.position.distanceTo(centre);

  fireEvent.keyDown(view, { key: 'ArrowLeft' });
  expect(camera.position.distanceTo(home)).toBeGreaterThan(0.1);
  expect(distance()).toBeCloseTo(home.distanceTo(centre));
  fireEvent.keyDown(view, { key: '+' });
  expect(distance()).toBeCloseTo(home.distanceTo(centre) * 0.87);
  fireEvent.keyDown(view, { key: 'R' });
  expect(camera.position.distanceTo(home)).toBeCloseTo(0);
  fireEvent.keyDown(view, { key: 'w' });
  fireEvent.keyDown(view, { key: 'w', ctrlKey: true });
  expect(onToggleWireframe).toHaveBeenCalledOnce();
});

it('disposes grid and axes resources when the viewport closes', () => {
  const { unmount } = render(<NifViewport data={GEO} wireframe={false} textured={false} />);
  const helpers = scene().children.filter(child => child instanceof THREE.GridHelper || child instanceof THREE.AxesHelper) as (THREE.GridHelper | THREE.AxesHelper)[];
  expect(helpers).toHaveLength(2);
  const disposals = helpers.flatMap(helper => [vi.spyOn(helper.geometry, 'dispose'), vi.spyOn(helper.material, 'dispose')]);
  unmount();
  for (const dispose of disposals) expect(dispose).toHaveBeenCalledOnce();
});

const hasHighlightPoints = () => scene().children.some(child => child instanceof THREE.Points);

const collisionFills = () => {
  const found: THREE.Object3D[] = [];
  scene().traverse(obj => {
    if (obj instanceof THREE.Mesh && obj.material instanceof THREE.MeshBasicMaterial) found.push(obj);
  });
  return found;
};

beforeEach(() => {
  vi.stubGlobal('requestAnimationFrame', () => 0);
  vi.stubGlobal('cancelAnimationFrame', () => {});
  vi.stubGlobal('ResizeObserver', class { observe() {} disconnect() {} });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('NifViewport selection highlight', () => {
  it('keeps the selected vertex points when the texture loader changes and the scene is rebuilt (detects highlight points lost on a texture folder change)', () => {
    const { rerender } = render(
      <NifViewport data={GEO} wireframe={false} textured={false} highlight={HIGHLIGHT} loadTexture={vi.fn(async () => '')} />,
    );
    expect(hasHighlightPoints()).toBe(true);

    rerender(
      <NifViewport data={GEO} wireframe={false} textured={false} highlight={HIGHLIGHT} loadTexture={vi.fn(async () => '')} />,
    );
    expect(hasHighlightPoints()).toBe(true);
  });
});

describe('NifViewport keepView', () => {
  const camera = () => rendered.camera as THREE.PerspectiveCamera;
  const rebuild = (keepView: boolean) => {
    const view = render(<NifViewport data={GEO} wireframe={false} textured={false} keepView={keepView} />);
    camera().position.set(9, 8, 7);
    view.rerender(<NifViewport data={{ ...GEO }} wireframe={false} textured={false} keepView={keepView} />);
    return camera().position.toArray();
  };

  it('keeps the dragged camera position when the geometry is rebuilt (catches a slider drag snapping the view back)', () => {
    expect(rebuild(true)).toEqual([9, 8, 7]);
  });

  it('frames the new geometry afresh without keepView (catches the default framing being lost for the NIF panel)', () => {
    expect(rebuild(false)).not.toEqual([9, 8, 7]);
  });
});

describe('NifViewport wireframe', () => {
  const wireframes = () => {
    const found: boolean[] = [];
    scene().traverse(obj => {
      if (obj instanceof THREE.Mesh) found.push((obj.material as THREE.MeshBasicMaterial).wireframe);
    });
    return found;
  };

  it('switches the shape materials when the wireframe toggle changes', () => {
    const { rerender } = render(<NifViewport data={GEO} wireframe={false} textured={false} />);
    expect(wireframes()).toEqual([false]);
    rerender(<NifViewport data={GEO} wireframe textured={false} />);
    expect(wireframes()).toEqual([true]);
  });
});

describe('NifViewport collision overlay', () => {
  it('refetches the overlay when the geometry object changes and drops it when that refetch fails (detects a previous file collision left drawn after a same-path reload)', async () => {
    const loadCollision = vi.fn(async () => COLLISION);
    const { rerender } = render(
      <NifViewport data={GEO} wireframe={false} textured={false} loadCollision={loadCollision} />,
    );
    fireEvent.click(screen.getByRole('checkbox'));
    await waitFor(() => expect(collisionFills()).toHaveLength(1));
    expect(loadCollision).toHaveBeenCalledTimes(1);

    loadCollision.mockRejectedValueOnce(new Error('collision read failed'));
    rerender(<NifViewport data={{ ...GEO }} wireframe={false} textured={false} loadCollision={loadCollision} />);
    await waitFor(() => expect(loadCollision).toHaveBeenCalledTimes(2));
    expect(await screen.findByText('collision read failed')).toBeTruthy();
    await waitFor(() => expect(collisionFills()).toHaveLength(0));
  });
});

describe('NifViewport texture wrap', () => {
  it('applies the shape texture clamp mode to the loaded diffuse map', async () => {
    const uvs = [0, 0, 1, 0, 0, 1];
    const base = { verts: [0, 0, 0, 1, 0, 0, 0, 1, 0], tris: [0, 1, 2], normals: [], uvs };
    const geo: NifGeo = {
      fo4: true,
      shapes: [
        { ...base, name: 'Lit', textures: [{ slot: 0, path: 'a.dds' }], textureClamp: 1 },
        { ...base, name: 'Fx', textures: [{ slot: 0, path: 'b.dds' }], effectShader: true, textureClamp: 0 },
        { ...base, name: 'Plain', textures: [{ slot: 0, path: 'c.dds' }] },
      ],
    };
    render(<NifViewport data={geo} wireframe={false} textured loadTexture={vi.fn(async path => path)} />);
    const wraps = () => {
      const out: [number, number][] = [];
      scene().traverse(obj => {
        const map = obj instanceof THREE.Mesh ? (obj.material as THREE.MeshBasicMaterial).map : null;
        if (map) out.push([map.wrapS, map.wrapT]);
      });
      return out;
    };
    await waitFor(() => expect(wraps()).toHaveLength(3));
    expect(wraps()).toEqual([
      [THREE.ClampToEdgeWrapping, THREE.RepeatWrapping],
      [THREE.ClampToEdgeWrapping, THREE.ClampToEdgeWrapping],
      [THREE.RepeatWrapping, THREE.RepeatWrapping],
    ]);
  });
});

describe('NifViewport home reset', () => {
  it('drops the drag damping still in flight so R leaves the camera at home (catches the view drifting away after a reset)', () => {
    const camera = new THREE.PerspectiveCamera();
    const home = { position: new THREE.Vector3(0, -10, 0), target: new THREE.Vector3() };
    camera.position.copy(home.position);
    const drift = new THREE.Vector3(3, 0, 0);
    const controls = {
      target: new THREE.Vector3(),
      enableDamping: true,
      update() {
        camera.position.addScaledVector(drift, this.enableDamping ? 0.08 : 1);
        drift.multiplyScalar(this.enableDamping ? 0.92 : 0);
      },
    };
    const mount = document.createElement('div');
    const detach = attachViewportKeys(mount, camera, controls, home, () => {});
    fireEvent.keyDown(mount, { key: 'r' });
    for (let i = 0; i < 240; i++) controls.update();
    detach();
    expect(camera.position.distanceTo(home.position)).toBeCloseTo(0);
  });
});

describe('NifViewport keyboard zoom', () => {
  it('keeps the viewing angle when the camera sits close to a pole (catches a zoom tilting the view)', () => {
    const camera = new THREE.PerspectiveCamera();
    camera.position.set(10 * Math.sin(0.01), 0, 10 * Math.cos(0.01));
    const controls = { target: new THREE.Vector3(), enableDamping: false, update: () => {} };
    const mount = document.createElement('div');
    const detach = attachViewportKeys(mount, camera, controls, { position: camera.position.clone(), target: new THREE.Vector3() }, () => {});
    fireEvent.keyDown(mount, { key: '+' });
    detach();
    expect(Math.acos(camera.position.z / camera.position.length())).toBeCloseTo(0.01);
    expect(camera.position.length()).toBeLessThan(10);
  });
});

describe('NifViewport strokes', () => {
  it('sends a dragged box as normalised device corners and ignores the right button', () => {
    const onArea = vi.fn();
    const { container } = render(
      <NifViewport data={GEO} wireframe={false} textured={false} stroke={{ mode: 'box', onPaint: vi.fn(), onArea }} />,
    );
    const canvas = container.querySelector('canvas')!;
    vi.spyOn(canvas, 'getBoundingClientRect').mockReturnValue({ left: 0, top: 0, width: 200, height: 100 } as DOMRect);
    const drag = (button: number) => {
      fireEvent.pointerDown(canvas, { button, clientX: 20, clientY: 10 });
      fireEvent.pointerMove(window, { clientX: 120, clientY: 60 });
      fireEvent.pointerUp(window, { clientX: 120, clientY: 60 });
    };

    drag(2);
    expect(onArea).not.toHaveBeenCalled();
    drag(0);

    expect(onArea).toHaveBeenCalledOnce();
    const { matrix, points } = onArea.mock.calls[0][0] as { matrix: number[]; points: [number, number][] };
    expect(matrix).toHaveLength(16);
    [[-0.8, 0.8], [0.2, 0.8], [0.2, -0.2], [-0.8, -0.2]].forEach(([x, y], i) => {
      expect(points[i][0]).toBeCloseTo(x);
      expect(points[i][1]).toBeCloseTo(y);
    });
  });
});

const CUT: CutReply = {
  surfaces: [
    { block: 3, name: 'Body', positions: [0, 0, 0, 1, 0, 0, 0, 1, 0], triangles: [0, 1, 2] },
    { block: 5, name: 'Wheel', positions: [0, 0, 1, 1, 0, 1, 0, 1, 1], triangles: [2, 1, 0] },
  ],
  owner: [-1, 0],
  parts: [],
  warnings: [],
};

describe('vehicle maker', () => {
  it('counts triangles through the surfaces and colours owned and picked ones apart from the body', () => {
    expect(globalTriangle(CUT.surfaces, 1, 2)).toBe(1);
    const colours = (selected: number[]) => cutGeometry(CUT, new Set(selected)).shapes.map(shape => shape.vertexColors!.slice(0, 3));
    const [body, part] = colours([]);
    expect(part).not.toEqual(body);
    expect(colours([1])[1]).not.toEqual(part);
    expect(cutGeometry(CUT, new Set()).shapes[1].verts.slice(0, 3)).toEqual([0, 1, 1]);
  });

  it('keeps the asked side of a slice plane', () => {
    expect(slicePlane(2, false, 4)).toEqual([0, 0, 1, 4]);
    expect(slicePlane(0, true, 4)).toEqual([-1, 0, 0, -4]);
  });

  it('cuts the loaded model and holds the project as unsaved once it is edited', async () => {
    const VehicleCut = vi.fn<(path: string, request: string) => Promise<string>>(async () => JSON.stringify(CUT));
    vi.stubGlobal('chrome', {
      webview: {
        addEventListener: vi.fn(),
        removeEventListener: vi.fn(),
        hostObjects: { nif: { BrowseForFile: vi.fn(async () => 'C:\\in\\car.nif'), VehicleCut } },
      },
    });
    const { unmount } = render(<VehiclePanel onClose={vi.fn()} />, { wrapper: DialogProvider });

    fireEvent.click(screen.getByRole('button', { name: 'Load NIF…' }));
    await waitFor(() => expect(VehicleCut).toHaveBeenCalled());
    expect(VehicleCut.mock.calls[0][0]).toBe('C:\\in\\car.nif');
    expect(unsavedLabels('vehicle')).toEqual([]);

    fireEvent.change(screen.getByPlaceholderText('Shown in game'), { target: { value: 'Truck' } });
    await waitFor(() => expect(unsavedLabels('vehicle')).toEqual(['vehicle project']));
    unmount();
    expect(unsavedLabels('vehicle')).toEqual([]);
  });
});
