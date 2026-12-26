import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed, fixed } from '../hkxParse';

export interface HkxRagdollFinding {
  severity: string;
  message: string;
  hint: string;
}

export interface HkxRagdollBody {
  id: number;
  name: string;
  shape_id: number;
  bone_index: number;
  mass: number | null;
  center_of_mass: number[];
  position: number[];
  rotation: number[];
}

export interface HkxRagdollShape {
  id: number;
  kind: string;
  radius: number;
  half_extents: number[];
  children: number[];
  vertex_count: number;
  face_count: number;
}

export interface HkxRagdollConstraint {
  id: number;
  kind: string;
  body_a: number;
  body_b: number;
  min_angle: number | null;
  max_angle: number | null;
  twist_min_angle: number | null;
  twist_max_angle: number | null;
  cone_max_angle: number | null;
  has_preview_limits: boolean;
}

export interface HkxRagdoll {
  loaded: boolean;
  status: string;
  status_label: string;
  headline: string;
  hint: string;
  findings: HkxRagdollFinding[];
  body_count: number;
  usable_bodies: number;
  shape_count: number;
  constraint_count: number;
  mappings: number;
  shapes?: HkxRagdollShape[];
  bodies?: HkxRagdollBody[];
  constraints?: HkxRagdollConstraint[];
  body_total?: number;
  constraint_total?: number;
  skeleton?: { name: string; bone_count: number } | null;
  animation_skeleton?: { name: string; bone_count: number } | null;
  validation?: { level: string; where: string; message: string }[];
}

export async function readRagdoll(host: HkxHost, path: string, limit: number): Promise<HkxRagdoll> {
  if (!host.ReadRagdoll) throw new Error('this host build cannot read a ragdoll');
  const ragdoll = parsed<HkxRagdoll & { error?: string }>(await host.ReadRagdoll(path, limit));
  if (typeof ragdoll.loaded !== 'boolean') throw new Error('ragdoll reply has no load verdict');
  return ragdoll;
}

export const describeRagdoll = (ragdoll: HkxRagdoll): string =>
  ragdoll.loaded
    ? `${ragdoll.bodies?.length ?? 0} of ${ragdoll.body_total ?? 0} bodies, ` +
      `${ragdoll.constraints?.length ?? 0} of ${ragdoll.constraint_total ?? 0} constraints, ` +
      `${ragdoll.shape_count} shapes, ${ragdoll.mappings} mapper rows`
    : `${ragdoll.status_label}: ${ragdoll.headline}${ragdoll.hint ? ` ${ragdoll.hint}` : ''}`;

export const describeConstraint = (constraint: HkxRagdollConstraint): string =>
  `${constraint.id}: ${constraint.kind} bodies ${constraint.body_a} and ${constraint.body_b}` +
  (constraint.kind === 'ragdoll'
    ? `, twist ${fixed(constraint.twist_min_angle)} to ${fixed(constraint.twist_max_angle)}, cone ${fixed(constraint.cone_max_angle)}`
    : `, angle ${fixed(constraint.min_angle)} to ${fixed(constraint.max_angle)}`);
