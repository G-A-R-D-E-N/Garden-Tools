import type { NifGeo } from '../nif/nifGeo';

export type Vec3 = [number, number, number];
export type Box = [number, number, number, number, number, number];

export const VEHICLE_TYPES = ['car', 'motorcycle', 'truck', 'boat', 'plane', 'helicopter', 'tank'] as const;
export const PART_KINDS = ['general', 'wheel', 'hidden_wheel', 'steering_wheel', 'turret', 'gun', 'boat_screw', 'propeller',
  'rotor', 'flap', 'aileron', 'elevator', 'rudder', 'track_link', 'lens', 'brake_lens', 'lean'] as const;

export type VehicleType = typeof VEHICLE_TYPES[number];
export type PartKind = typeof PART_KINDS[number];

export type Region =
  | { kind: 'wheel'; centre: Vec3; radius: number; width: number; fused: boolean }
  | { kind: 'box'; boxes: Box[] }
  | { kind: 'rear_glass'; boxes: Box[] }
  | { kind: 'slice'; planes: [number, number, number, number][]; limits?: Box[] };

export interface Part {
  name: string;
  kind: PartKind;
  parent?: string;
  pivot?: Vec3;
  axis?: Vec3;
  muzzle?: Vec3;
  left_hand?: Vec3;
  right_hand?: Vec3;
  radius?: number;
  width?: number;
  grip_radius?: number;
  deg?: number;
  hinged?: boolean;
  flip?: boolean;
  selection?: { middles: Vec3[] };
  region?: Region;
}

export interface VehicleInfo {
  name: string;
  id: string;
  plugin: string;
  form_id: number;
  type: VehicleType;
  catalog_path: string;
  opened: boolean;
  entry: Record<string, unknown>;
}

export interface Project {
  source: string;
  vehicle: VehicleInfo;
  parts: Part[];
  deleted: Box[];
  driver_seat?: Vec3;
  passenger_seats: Vec3[];
  seat_drop?: number;
  lamps: Vec3[];
  lamp_radius?: number;
  collision_shapes: number[];
  mod_points: unknown[];
  centre_offset?: number;
  editor?: Record<string, unknown>;
  up_axis?: string;
  yaw?: number;
  raise?: number;
  scale?: number;
}

export interface Surface { name: string; block: number; positions: number[]; triangles: number[]; }

export interface CutReply {
  surfaces: Surface[];
  owner: number[];
  parts: { node: string; triangles: number; unmatched: number }[];
  warnings: string[];
  project?: { parts: Part[] };
}

export const emptyProject = (): Project => ({
  source: '',
  vehicle: { name: '', id: '', plugin: '', form_id: 0x800, type: 'car', catalog_path: '', opened: false, entry: {} },
  parts: [], deleted: [], passenger_seats: [], lamps: [], collision_shapes: [], mod_points: [],
});

const isRecord = (v: unknown): v is Record<string, unknown> => !!v && typeof v === 'object' && !Array.isArray(v);
const isFiniteNumber = (v: unknown): v is number => typeof v === 'number' && Number.isFinite(v);
const isVec3 = (v: unknown): v is Vec3 => Array.isArray(v) && v.length === 3 && v.every(isFiniteNumber);
const isBox = (v: unknown): v is Box => Array.isArray(v) && v.length === 6 && v.every(isFiniteNumber);

function readVec3Array(value: unknown, field: string): Vec3[] {
  if (value === undefined) return [];
  if (!Array.isArray(value) || !value.every(isVec3)) throw new Error(`Invalid vehicle project: ${field} must be a list of [x, y, z] coordinates`);
  return value;
}

function readParts(value: unknown): Part[] {
  if (value === undefined) return [];
  if (!Array.isArray(value)) throw new Error('Invalid vehicle project: parts must be a list');
  return value.map((item, idx) => {
    if (!isRecord(item)) throw new Error(`Invalid vehicle project: parts[${idx}] must be an object`);
    const kind = item.kind === undefined ? 'general' : item.kind;
    if (typeof kind !== 'string' || !(PART_KINDS as readonly string[]).includes(kind)) {
      throw new Error(`Invalid vehicle project: parts[${idx}].kind is not a valid part kind`);
    }
    if (item.name !== undefined && typeof item.name !== 'string') {
      throw new Error(`Invalid vehicle project: parts[${idx}].name must be a string`);
    }
    return { ...(item as unknown as Part), name: typeof item.name === 'string' ? item.name : '', kind: kind as PartKind };
  });
}

export const readProject = (raw: unknown): Project => {
  if (!isRecord(raw)) throw new Error('Invalid vehicle project: expected a JSON object');
  const base = emptyProject();
  if (raw.source !== undefined && typeof raw.source !== 'string') {
    throw new Error('Invalid vehicle project: source must be a string');
  }
  if (raw.vehicle !== undefined && !isRecord(raw.vehicle)) {
    throw new Error('Invalid vehicle project: vehicle must be an object');
  }
  const vehicleRaw = (raw.vehicle ?? {}) as Record<string, unknown>;
  const type = vehicleRaw.type === undefined ? base.vehicle.type : vehicleRaw.type;
  if (typeof type !== 'string' || !(VEHICLE_TYPES as readonly string[]).includes(type)) {
    throw new Error('Invalid vehicle project: vehicle.type is not valid');
  }
  if (vehicleRaw.entry !== undefined && !isRecord(vehicleRaw.entry)) {
    throw new Error('Invalid vehicle project: vehicle.entry must be an object');
  }
  const deleted = raw.deleted === undefined ? [] : raw.deleted;
  if (!Array.isArray(deleted) || !deleted.every(isBox)) {
    throw new Error('Invalid vehicle project: deleted must be a list of boxes');
  }
  if (raw.driver_seat !== undefined && !isVec3(raw.driver_seat)) {
    throw new Error('Invalid vehicle project: driver_seat must be [x, y, z]');
  }
  const collisionShapes = raw.collision_shapes === undefined ? [] : raw.collision_shapes;
  if (!Array.isArray(collisionShapes) || !collisionShapes.every(isFiniteNumber)) {
    throw new Error('Invalid vehicle project: collision_shapes must be a list of numbers');
  }
  const modPoints = raw.mod_points === undefined ? [] : raw.mod_points;
  if (!Array.isArray(modPoints)) {
    throw new Error('Invalid vehicle project: mod_points must be a list');
  }
  if (raw.up_axis !== undefined && typeof raw.up_axis !== 'string') {
    throw new Error('Invalid vehicle project: up_axis must be a string');
  }
  if (raw.editor !== undefined && !isRecord(raw.editor)) {
    throw new Error('Invalid vehicle project: editor must be an object');
  }
  for (const key of ['centre_offset', 'yaw', 'raise', 'scale'] as const) {
    if (raw[key] !== undefined && !isFiniteNumber(raw[key])) {
      throw new Error(`Invalid vehicle project: ${key} must be a finite number`);
    }
  }
  return {
    ...base,
    source: typeof raw.source === 'string' ? raw.source : base.source,
    vehicle: {
      ...base.vehicle,
      ...(vehicleRaw as Partial<VehicleInfo>),
      type: type as VehicleType,
      entry: (vehicleRaw.entry as Record<string, unknown> | undefined) ?? base.vehicle.entry,
    },
    parts: readParts(raw.parts),
    deleted,
    driver_seat: raw.driver_seat,
    passenger_seats: readVec3Array(raw.passenger_seats, 'passenger_seats'),
    seat_drop: isFiniteNumber(raw.seat_drop) ? raw.seat_drop : undefined,
    lamps: readVec3Array(raw.lamps, 'lamps'),
    lamp_radius: isFiniteNumber(raw.lamp_radius) ? raw.lamp_radius : undefined,
    collision_shapes: collisionShapes,
    mod_points: modPoints,
    ...(isFiniteNumber(raw.centre_offset) ? { centre_offset: raw.centre_offset } : {}),
    ...(isRecord(raw.editor) ? { editor: raw.editor } : {}),
    ...(typeof raw.up_axis === 'string' ? { up_axis: raw.up_axis } : {}),
    ...(isFiniteNumber(raw.yaw) ? { yaw: raw.yaw } : {}),
    ...(isFiniteNumber(raw.raise) ? { raise: raw.raise } : {}),
    ...(isFiniteNumber(raw.scale) ? { scale: raw.scale } : {}),
  };
};

export const PART_COLOURS: Vec3[] = [
  [0.25, 0.65, 1], [0.45, 0.9, 0.35], [1, 0.4, 0.55], [0.75, 0.5, 1], [0.2, 0.9, 0.85], [1, 0.9, 0.3],
];
const BODY: Vec3 = [1, 1, 1];
const SELECTED: Vec3 = [1, 0.55, 0];

// Invariant: a triangle index counts through the surfaces in order, as Radicle's cut and select answers do.
export function globalTriangle(surfaces: Surface[], surface: number, vertex: number): number {
  let before = 0;
  for (let i = 0; i < surface; i++) before += surfaces[i].triangles.length / 3;
  return before + Math.floor(vertex / 3);
}

export function cutGeometry(cut: CutReply, selected: ReadonlySet<number>): NifGeo {
  let triangle = 0;
  const shapes = cut.surfaces.map((surface, index) => {
    const verts: number[] = [];
    const vertexColors: number[] = [];
    for (let t = 0; t + 2 < surface.triangles.length; t += 3, triangle++) {
      const owner = cut.owner[triangle] ?? -1;
      const colour = selected.has(triangle) ? SELECTED : owner < 0 ? BODY : PART_COLOURS[owner % PART_COLOURS.length];
      for (let corner = 0; corner < 3; corner++) {
        const at = surface.triangles[t + corner] * 3;
        verts.push(surface.positions[at], surface.positions[at + 1], surface.positions[at + 2]);
        vertexColors.push(...colour, 1);
      }
    }
    const tris = Array.from({ length: verts.length / 3 }, (_, i) => i);
    return { name: surface.name, block: index, verts, tris, normals: [], uvs: [], vertexColors };
  });
  return { fo4: true, shapes };
}

export function slicePlane(axis: 0 | 1 | 2, keepAbove: boolean, offset: number): [number, number, number, number] {
  const sign = keepAbove ? -1 : 1;
  const plane: [number, number, number, number] = [0, 0, 0, sign * offset];
  plane[axis] = sign;
  return plane;
}
