import * as THREE from 'three';
import {
  ALPHA_GRID, LAND_GRID, LAND_SPACING, LAND_VERTICES, QUADRANT_SPAN, TEXTURE_TILE, type LandLayer,
} from './landModel';

export interface TerrainPaint {
  layers: readonly LandLayer[];
  colors: readonly number[];
}

export interface TerrainMesh {
  root: THREE.Group;
  mesh: THREE.Mesh;
  update: (
    heights: readonly number[], colors: readonly number[],
    paint?: TerrainPaint | null, textures?: ReadonlyMap<string, THREE.Texture>,
  ) => void;
  dispose: () => void;
}

export function quadrantIndices(quadrant: number): number[] {
  const rowStart = (quadrant >> 1) * QUADRANT_SPAN;
  const columnStart = (quadrant & 1) * QUADRANT_SPAN;
  const out: number[] = [];
  for (let row = rowStart; row < rowStart + QUADRANT_SPAN; row += 1) {
    for (let column = columnStart; column < columnStart + QUADRANT_SPAN; column += 1) {
      const a = row * LAND_GRID + column;
      out.push(a, a + 1, a + LAND_GRID, a + 1, a + LAND_GRID + 1, a + LAND_GRID);
    }
  }
  return out;
}

export function passColors(quadrant: number, vertexColors: readonly number[], alpha: readonly number[] | null): Float32Array {
  const out = new Float32Array(LAND_VERTICES * 4);
  const rowStart = (quadrant >> 1) * QUADRANT_SPAN;
  const columnStart = (quadrant & 1) * QUADRANT_SPAN;
  for (let row = rowStart; row < rowStart + ALPHA_GRID; row += 1) {
    for (let column = columnStart; column < columnStart + ALPHA_GRID; column += 1) {
      const at = row * LAND_GRID + column;
      for (let channel = 0; channel < 3; channel += 1) out[at * 4 + channel] = (vertexColors[at * 3 + channel] ?? 255) / 255;
      out[at * 4 + 3] = alpha === null ? 1 : alpha[(row - rowStart) * ALPHA_GRID + (column - columnStart)] ?? 0;
    }
  }
  return out;
}

export function buildTerrainMesh(
  origin: { x: number; y: number }, worldCenter: THREE.Vector3,
  heights: readonly number[], colors: readonly number[],
): TerrainMesh {
  const geometry = new THREE.BufferGeometry();
  const positions = new Float32Array(LAND_VERTICES * 3);
  const shade = new Float32Array(LAND_VERTICES * 3);
  const indices: number[] = [];
  for (let row = 0; row < LAND_GRID - 1; row += 1) {
    for (let column = 0; column < LAND_GRID - 1; column += 1) {
      const a = row * LAND_GRID + column;
      indices.push(a, a + 1, a + LAND_GRID, a + 1, a + LAND_GRID + 1, a + LAND_GRID);
    }
  }
  geometry.setAttribute('position', new THREE.BufferAttribute(positions, 3));
  geometry.setAttribute('color', new THREE.BufferAttribute(shade, 3));
  geometry.setIndex(indices);
  const uvs = new Float32Array(LAND_VERTICES * 2);
  for (let row = 0; row < LAND_GRID; row += 1) {
    for (let column = 0; column < LAND_GRID; column += 1) {
      uvs[(row * LAND_GRID + column) * 2] = (origin.x + column * LAND_SPACING) / TEXTURE_TILE;
      uvs[(row * LAND_GRID + column) * 2 + 1] = (origin.y + row * LAND_SPACING) / TEXTURE_TILE;
    }
  }
  const uvAttribute = new THREE.BufferAttribute(uvs, 2);
  const root = new THREE.Group();
  let passes: THREE.Mesh[] = [];
  const clearPasses = () => {
    for (const pass of passes) {
      root.remove(pass);
      pass.geometry.dispose();
      (pass.material as THREE.Material).dispose();
    }
    passes = [];
  };
  const addPass = (quadrant: number, texture: THREE.Texture, vertexColors: readonly number[], alpha: readonly number[] | null, order: number) => {
    const pass = new THREE.BufferGeometry();
    pass.setAttribute('position', geometry.attributes.position);
    pass.setAttribute('normal', geometry.attributes.normal);
    pass.setAttribute('uv', uvAttribute);
    pass.setAttribute('color', new THREE.BufferAttribute(passColors(quadrant, vertexColors, alpha), 4));
    pass.setIndex(quadrantIndices(quadrant));
    const layered = alpha !== null;
    const material = new THREE.MeshLambertMaterial({
      map: texture, vertexColors: true, transparent: layered, depthWrite: !layered, side: THREE.DoubleSide,
      polygonOffset: true, polygonOffsetFactor: -1, polygonOffsetUnits: -1,
    });
    const mesh = new THREE.Mesh(pass, material);
    mesh.renderOrder = order;
    mesh.frustumCulled = false;
    root.add(mesh);
    passes.push(mesh);
  };
  const drawPasses = (paint: TerrainPaint | null | undefined, textures: ReadonlyMap<string, THREE.Texture> | undefined) => {
    clearPasses();
    if (!paint || !textures) return;
    for (let quadrant = 0; quadrant < 4; quadrant += 1) {
      const mine = paint.layers.filter(layer => layer.quadrant === quadrant && layer.texture !== null);
      const base = mine.find(layer => layer.base);
      const baseTexture = base?.texture ? textures.get(base.texture) : undefined;
      if (baseTexture) addPass(quadrant, baseTexture, paint.colors, null, 0);
      const stacked = mine.filter(layer => !layer.base && layer.alpha !== null).sort((a, b) => a.layer - b.layer);
      stacked.forEach((layer, index) => {
        const texture = layer.texture ? textures.get(layer.texture) : undefined;
        if (texture && layer.alpha) addPass(quadrant, texture, paint.colors, layer.alpha, 1 + index);
      });
    }
  };
  const update: TerrainMesh['update'] = (nextHeights, nextColors, paint, textures) => {
    for (let row = 0; row < LAND_GRID; row += 1) {
      for (let column = 0; column < LAND_GRID; column += 1) {
        const at = row * LAND_GRID + column;
        positions[at * 3] = origin.x + column * LAND_SPACING - worldCenter.x;
        positions[at * 3 + 1] = origin.y + row * LAND_SPACING - worldCenter.y;
        positions[at * 3 + 2] = nextHeights[at] - worldCenter.z;
      }
    }
    shade.set(nextColors);
    geometry.attributes.position.needsUpdate = true;
    geometry.attributes.color.needsUpdate = true;
    geometry.computeVertexNormals();
    geometry.computeBoundingSphere();
    geometry.computeBoundingBox();
    drawPasses(paint, textures);
  };
  const material = new THREE.MeshLambertMaterial({
    vertexColors: true, side: THREE.DoubleSide, polygonOffset: true, polygonOffsetFactor: 1, polygonOffsetUnits: 1,
  });
  const mesh = new THREE.Mesh(geometry, material);
  mesh.userData.landscape = true;
  root.add(mesh);
  update(heights, colors);
  return { root, mesh, update, dispose: () => { clearPasses(); geometry.dispose(); material.dispose(); } };
}

const BRUSH_RING_COLOUR = 0xffd34d;

export function brushRing(): THREE.LineLoop {
  const points: THREE.Vector3[] = [];
  for (let i = 0; i < 64; i += 1) points.push(new THREE.Vector3(Math.cos((i / 64) * Math.PI * 2), Math.sin((i / 64) * Math.PI * 2), 0));
  const ring = new THREE.LineLoop(
    new THREE.BufferGeometry().setFromPoints(points),
    new THREE.LineBasicMaterial({ color: BRUSH_RING_COLOUR, depthTest: false, transparent: true }),
  );
  ring.renderOrder = 999;
  ring.visible = false;
  return ring;
}
