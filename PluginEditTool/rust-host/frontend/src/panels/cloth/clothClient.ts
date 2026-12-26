import type { NifHost } from '../../core/backend';

declare module '../../core/hosts/nif' {
  interface NifHost {
    ClothView(nifPath: string, block: number, opsJson: string): Promise<string>;
    ClothSimulate(nifPath: string, block: number, opsJson: string, optionsJson: string): Promise<string>;
    ClothGenerate(nifPath: string, donorPath: string, meshPath: string, optionsJson: string, outNif: string,
                  overwrite: boolean, expectedSource?: string): Promise<string>;
    ClothApply(nifPath: string, outNif: string, block: number, opsJson: string, overwrite: boolean,
               expectedSource?: string): Promise<string>;
    ClothAttach(nifPath: string, donorPath: string, outNif: string, overwrite: boolean,
                expectedSource?: string): Promise<string>;
  }
}

export type Point = [number, number, number];

export interface ClothParticle {
  p: Point;
  mass: number;
  radius: number;
  friction: number;
  fixed: boolean;
  maxDistance: number | null;
}

export interface ClothSet {
  index: number;
  class: string;
  name: string;
  count: number;
  stiffness?: number;
  links: number[][];
}

export interface ClothTemplate {
  gravity: Point;
  damping: number;
  collisionTolerance: number;
  subSteps?: number;
  iterations?: number;
  mass?: number;
  radius?: number;
  friction?: number;
  stiffness: Record<string, number>;
}

export interface SimCloth {
  name: string;
  template: ClothTemplate;
  totalMass: number;
  canPin: boolean;
  particles: ClothParticle[];
  sets: ClothSet[];
  collidables: number[];
  triangles: number[];
}

export interface Collidable {
  index: number;
  name: string;
  shape: 'capsule' | 'tapered' | null;
  start?: Point;
  end?: Point;
  radius?: number;
  endRadius?: number;
  worldStart?: Point;
  worldEnd?: Point;
}

export interface ClothView {
  blocks: number;
  source: string;
  cloths: SimCloth[];
  collidables: Collidable[];
}

export interface ClothFrames {
  fps: number;
  frames: number[][];
}

export interface PreviewOptions {
  cloth: number;
  frames: number;
  sway: number;
  swayHz: number;
  wind: Point;
}

export interface GenerateOptions {
  pinFraction: number;
  meshBlock: number;
  renderBlocks?: number[];
  anchor?: string;
  maxDistance?: number;
}

export interface NifShape {
  id: number;
  name: string;
}

export type ClothOp = { op: string } & Record<string, unknown>;

export const parseNumber = (text: string): number | null =>
  text.trim() && Number.isFinite(Number(text)) ? Number(text) : null;

export function parseReply<T>(text: string): T {
  const parsed = JSON.parse(text) as T & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  return parsed;
}

export async function readShapes(nif: NifHost, path: string): Promise<NifShape[]> {
  const tree = parseReply<{ blocks?: (NifShape & { group: string })[] }>(await nif.Tree(path));
  return (tree.blocks ?? []).filter(b => b.group === 'Shapes').map(b => ({ id: b.id, name: b.name }));
}

export const opsJson = (ops: ClothOp[]) => JSON.stringify({ ops });

export async function readCloth(nif: NifHost, path: string, block: number, ops: ClothOp[]): Promise<ClothView> {
  return parseReply<ClothView>(await nif.ClothView(path, block, opsJson(ops)));
}

export function templateOp(cloth: number, template: ClothTemplate): ClothOp {
  return { ...template, op: 'template', cloth };
}

/** Indices of the links whose particles are all selected. */
export function linksWithin(set: ClothSet, selected: ReadonlySet<number>): number[] {
  const ends = set.class === 'hclBendStiffnessConstraintSet' ? 4 : 2;
  return set.links.flatMap((link, index) => link.slice(0, ends).every(p => selected.has(p)) ? [index] : []);
}

export function triangleOf(triangles: number[], corners: ReadonlySet<number>): number {
  if (corners.size !== 3) return -1;
  for (let i = 0; i + 2 < triangles.length; i += 3) {
    if (corners.has(triangles[i]) && corners.has(triangles[i + 1]) && corners.has(triangles[i + 2])) return i / 3;
  }
  return -1;
}

export function describeOp(op: ClothOp): string {
  const count = Array.isArray(op.indices) ? ` (${op.indices.length})` : '';
  switch (op.op) {
    case 'pin':
      return `${op.pinned ? 'Pin' : 'Unpin'} particles${count}`;
    case 'particles':
      return `Particle values${count}`;
    case 'localRange':
      return `Local range ${String(op.maxDistance)}${count}`;
    case 'linkStiffness':
      return `Stiffness ${String(op.stiffness)} on set ${String(op.set)}${count}`;
    case 'removeLinks':
      return `Remove links from set ${String(op.set)}${count}`;
    case 'addLink':
      return `Add link ${String(op.a)}-${String(op.b)} to set ${String(op.set)}`;
    case 'capsule':
      return `Capsule ${String(op.collidable)}`;
    case 'addBend':
      return `Add bend ${String(op.a)}-${String(op.b)} to set ${String(op.set)}`;
    case 'addParticle':
      return `Split triangle ${String(op.triangle)}`;
    case 'removeParticles':
      return `Delete particles${count}`;
    case 'addCapsule':
      return `Copy capsule ${String(op.collidable)}`;
    case 'removeCapsule':
      return `Remove capsule ${String(op.collidable)}`;
    case 'template':
      return 'Apply template';
    default:
      return 'Simulation settings';
  }
}
