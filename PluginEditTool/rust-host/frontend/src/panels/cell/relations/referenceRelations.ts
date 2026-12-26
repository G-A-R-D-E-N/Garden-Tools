import * as THREE from 'three';

export type RelationKind =
  | 'enableParent' | 'enableChild' | 'linkedRef' | 'linkedFrom'
  | 'activateParent' | 'activateChild' | 'teleportDoor' | 'teleportFrom';

export interface RelationPoint { x: number; y: number; z: number }

export interface ReferenceRelation {
  kind: RelationKind;
  formKey: string;
  editorId: string | null;
  signature: string | null;
  keyword: { formKey: string; editorId: string | null } | null;
  cell: string | null;
  position: RelationPoint | null;
  missing: boolean;
}

export interface ReferenceRelations {
  formKey: string;
  cell: string | null;
  position: RelationPoint | null;
  relations: ReferenceRelation[];
}

export const RELATION_LABELS: Record<RelationKind, string> = {
  enableParent: 'Enable parent',
  enableChild: 'Enable child',
  linkedRef: 'Linked ref',
  linkedFrom: 'Linked from',
  activateParent: 'Activate parent',
  activateChild: 'Activate child',
  teleportDoor: 'Teleport door',
  teleportFrom: 'Teleport from',
};

const RELATION_COLOURS: Record<RelationKind, number> = {
  enableParent: 0x6ee07a,
  enableChild: 0x6ee07a,
  linkedRef: 0x4fc3f7,
  linkedFrom: 0x4fc3f7,
  activateParent: 0xffa64d,
  activateChild: 0xffa64d,
  teleportDoor: 0xd17bff,
  teleportFrom: 0xd17bff,
};

export function relationColour(kind: RelationKind): number {
  return RELATION_COLOURS[kind];
}

function isPoint(value: unknown): value is RelationPoint {
  if (!value || typeof value !== 'object') return false;
  const p = value as Record<string, unknown>;
  return [p.x, p.y, p.z].every(n => typeof n === 'number' && Number.isFinite(n));
}

function isRelation(value: unknown): value is ReferenceRelation {
  if (!value || typeof value !== 'object') return false;
  const r = value as Record<string, unknown>;
  return typeof r.kind === 'string' && r.kind in RELATION_LABELS && typeof r.formKey === 'string';
}

export function parseRelations(raw: string): ReferenceRelations | null {
  let parsed: unknown;
  try {
    parsed = JSON.parse(raw);
  } catch {
    return null;
  }
  if (!parsed || typeof parsed !== 'object') return null;
  const reply = parsed as Record<string, unknown>;
  if (typeof reply.formKey !== 'string' || !Array.isArray(reply.relations)) return null;
  return {
    formKey: reply.formKey,
    cell: typeof reply.cell === 'string' ? reply.cell : null,
    position: isPoint(reply.position) ? reply.position : null,
    relations: reply.relations.filter(isRelation).map(r => ({
      ...r,
      position: isPoint(r.position) ? r.position : null,
      cell: typeof r.cell === 'string' ? r.cell : null,
      missing: r.missing === true,
    })),
  };
}

export function relationName(relation: ReferenceRelation): string {
  return relation.editorId || relation.formKey;
}

export function drawableRelations(
  reply: ReferenceRelations, interior: boolean, inScene: (formKey: string) => boolean,
): ReferenceRelation[] {
  if (!reply.position) return [];
  return reply.relations.filter(r => r.position
    && ((reply.cell !== null && r.cell === reply.cell) || (!interior && inScene(r.formKey))));
}

export function buildRelationLines(
  reply: ReferenceRelations, interior: boolean, worldCenter: THREE.Vector3, inScene: (formKey: string) => boolean,
): THREE.LineSegments | null {
  const from = reply.position;
  const targets = drawableRelations(reply, interior, inScene);
  if (!from || targets.length === 0) return null;
  const points: number[] = [];
  const colours: number[] = [];
  const colour = new THREE.Color();
  for (const target of targets) {
    const to = target.position as RelationPoint;
    points.push(from.x - worldCenter.x, from.y - worldCenter.y, from.z - worldCenter.z);
    points.push(to.x - worldCenter.x, to.y - worldCenter.y, to.z - worldCenter.z);
    colour.setHex(relationColour(target.kind));
    colours.push(colour.r, colour.g, colour.b, colour.r, colour.g, colour.b);
  }
  const geo = new THREE.BufferGeometry();
  geo.setAttribute('position', new THREE.Float32BufferAttribute(points, 3));
  geo.setAttribute('color', new THREE.Float32BufferAttribute(colours, 3));
  const mat = new THREE.LineBasicMaterial({ vertexColors: true, depthTest: false, transparent: true, opacity: 0.9 });
  const lines = new THREE.LineSegments(geo, mat);
  lines.renderOrder = 999;
  lines.userData.dispose = () => { geo.dispose(); mat.dispose(); };
  return lines;
}
