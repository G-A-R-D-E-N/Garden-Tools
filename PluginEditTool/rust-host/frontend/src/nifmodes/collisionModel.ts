export interface CollisionShape { kind: string; class: string; vertices: number; triangles: number; }
export interface CollisionBody {
  index: number; motion: 'static' | 'dynamic'; mass: number; layer: number; layerName: string; materialCrcs: string[]; shape: CollisionShape;
}
export interface CollisionConstraint { kind: string; child: number; parent: number; }
export interface CollisionSystem {
  block: number; owner: number; owned: boolean; bodyId: number; node: string; error?: string;
  bodies: CollisionBody[]; constraints: CollisionConstraint[]; unsupported: { class: string; object: number }[];
}
export interface CollisionInfo { systems: CollisionSystem[]; findings: { issue: string; block: number }[]; source: string; error?: string; }

export type Shape = 'box' | 'hull' | 'mesh';

export const ISSUE_TEXT: Record<string, string> = {
  dangling_object: 'Collision object names a missing node or system',
  system_without_object: 'Physics system that no collision object names',
  body_out_of_range: 'Collision object names a body the system does not have',
  layer_zero: 'Static body on layer 0',
  bsx_mismatch: 'Collision present without the Havok BSX flag',
  one_child_compound: 'Dynamic compound with one child',
  unsupported_shape: 'Shape class the decoder does not read',
  unread_atom: 'Constraint atom the decoder stopped on',
  undecodable_system: 'Physics system the decoder cannot read',
};

export type RawCollisionInfo = Partial<CollisionInfo> & { collisions?: Array<Record<string, unknown>>; error?: string };

export function normalizeCollisionInfo(raw: RawCollisionInfo): CollisionInfo {
  const listed = Array.isArray(raw.systems) ? raw.systems : [];
  const systems: CollisionSystem[] = listed.length > 0 ? listed : (Array.isArray(raw.collisions)
    ? raw.collisions.map((item, index) => {
      const owner = typeof item.ownerBlock === 'number' ? item.ownerBlock : 0;
      const target = item.targetNode;
      return {
        block: typeof item.block === 'number' ? item.block : index,
        owner,
        owned: owner >= 0,
        bodyId: typeof item.bodyId === 'number' ? item.bodyId : 0,
        node: typeof item.node === 'string' ? item.node
          : typeof target === 'string' ? target : typeof target === 'number' ? String(target) : '',
        bodies: [],
        constraints: [],
        unsupported: [],
      };
    })
    : []);
  return {
    systems,
    findings: Array.isArray(raw.findings) ? raw.findings : [],
    source: typeof raw.source === 'string' ? raw.source : '',
  };
}

/** Donor choices in the order the host indexes them: one per owner of each system. */
export function donorRows(raw: RawCollisionInfo): CollisionSystem[] {
  return normalizeCollisionInfo(raw).systems.flatMap((system, index) => {
    const owners = raw.systems?.length ? undefined : raw.collisions?.[index]?.owners;
    if (!Array.isArray(owners)) return system.owned ? [system] : [];
    return (owners as Array<Record<string, unknown>>).map(owner => ({
      ...system,
      owner: Number(owner.ownerBlock),
      owned: true,
      bodyId: Number(owner.bodyId),
      node: String(owner.targetNode ?? ''),
    }));
  });
}

export const NIF_FILTER = 'NIF mesh (*.nif)|*.nif|All files|*.*';
export const errorText = (e: unknown) => (e instanceof Error ? e.message : String(e));
export const baseName = (p: string) => p.split(/[\\/]/).pop() || p;
export const normal = (p: string) => p.trim().replace(/\//g, '\\').toLowerCase();

export const parseMass = (text: string): number | null => {
  if (text.trim() === '') return 0;
  const value = Number(text);
  if (!Number.isFinite(value) || value < 0) return null;
  const single = Math.fround(value);
  return value > 0 && (single === 0 || !Number.isFinite(single)) ? null : value;
};

export const donorBodyText = (index: number, system: CollisionSystem): string => {
  const body = system.bodies.find(b => b.index === system.bodyId);
  return `${index}: node ${system.node || '(not linked)'}${body ? ` · ${body.motion} · ${body.shape.kind}` : ''}`;
};

export const writeRefusal = (node: string, target: string, source: string, donor: string): string => {
  if (!node) return 'Pick a node.';
  if (!target) return 'Pick a Save As path for the new NIF.';
  if (normal(target) === normal(source)) {
    return 'Refused: the Save As path is the source NIF. Choose a new file so the source is not overwritten.';
  }
  if (donor.trim() && normal(target) === normal(donor)) {
    return 'Refused: the Save As path is the donor NIF. Choose a different output file.';
  }
  return '';
};
