import type { CellEditChanges } from '../../../core/backend';

export interface ReferenceLink {
  formKey: string;
  editorId: string | null;
  signature: string | null;
}

export interface ReferenceVec {
  x: number;
  y: number;
  z: number;
}

export interface ReferenceScriptValue {
  object: ReferenceLink | null;
  alias: number;
}

export interface ReferenceScriptMember {
  name: string;
  type: number;
  typeName: string;
  flags: number;
  value: unknown;
}

export interface ReferenceScriptNode {
  name: string;
  type: number;
  typeName: string;
  flags: number;
  value: unknown;
  children: ReferenceScriptNode[];
}

export interface ReferenceScriptElement {
  object: ReferenceLink | null;
  alias: number;
}

export interface ReferenceScriptProperty {
  name: string;
  type: number;
  typeName: string;
  flags: number;
  elementCount: number | null;
  value: unknown;
  elements: unknown;
  tree?: ReferenceScriptNode | null;
  undecoded: boolean;
}

export interface ReferenceDeclaredProperty {
  name: string;
  type: string;
  auto: boolean;
  conditional: boolean;
  readOnly: boolean;
  default: unknown;
  status: 'stored' | 'default';
  declaredBy: string;
  structMembers?: ReferenceStructMember[] | null;
}

export interface ReferenceStructMember {
  name: string;
  type: string;
}

export interface ReferenceScript {
  name: string;
  flags: number;
  properties: ReferenceScriptProperty[];
  parent: string | null;
  declared: ReferenceDeclaredProperty[];
  declaredError: string | null;
}

export interface ReferenceScriptSet {
  version: number;
  objectFormat: number;
  unsupported: boolean;
  fragmentBytes: number;
  scripts: ReferenceScript[];
}

export interface ReferenceError {
  error: string;
}

export interface ReferenceFlags {
  raw: number;
  deleted: boolean;
  persistent: boolean;
  initiallyDisabled: boolean;
  respawns: boolean | null;
  names: { name: string; bit: number }[];
  options?: { name: string; bit: number; editable: boolean }[];
}

export interface ReferenceBase extends ReferenceLink {
  type: string | null;
  model: string | null;
  missing: boolean;
  name?: string | null;
}

export interface ReferenceDetails {
  formKey: string;
  detailsToken?: string;
  editorId: string | null;
  signature: string;
  winningPlugin: string;
  pluginsWithRecord: string[];
  cell: ReferenceLink | null;
  flags: ReferenceFlags;
  base: ReferenceBase | null;
  baseScripts: ReferenceScriptSet | ReferenceError | null;
  transform: {
    position: ReferenceVec | null;
    rotation: ReferenceVec | null;
    scale: number | null;
  };
  layer: ReferenceLink | null;
  encounterZone: ReferenceLink | null;
  emittance: ReferenceLink | null;
  radius: number | null;
  count: number | null;
  levelModifier: number | null;
  health: number | null;
  headTrackingWeight: number | null;
  actionFlags: number | null;
  multibound: ReferenceLink | null;
  multiboundPrimitive: boolean;
  alpha: { cutoff: number; base: number } | null;
  locationReference: ReferenceLink | null;
  locationReferenceTypes: ReferenceLink[];
  attachRef: ReferenceLink | null;
  enableParent: {
    reference: ReferenceLink | null;
    flags: number | null;
    setOppositeToParent: boolean | null;
    popIn: boolean | null;
  } | null;
  ownership: { owner: ReferenceLink | null; noCrime: boolean | null } | null;
  factionRank: number | null;
  linkedReferences: { keyword: ReferenceLink | null; reference: ReferenceLink | null }[];
  activateParents: {
    flags: number | null;
    parents: { reference: ReferenceLink | null; delay: number }[];
  } | null;
  teleport: {
    door: ReferenceLink | null;
    position: ReferenceVec;
    rotation: ReferenceVec;
    flags: number;
    transitionInterior: ReferenceLink | null;
  } | null;
  primitive: {
    bounds: ReferenceVec;
    color: number[];
    type: number;
  } | null;
  spline: {
    slack: number;
    thickness: number;
    halfExtents: ReferenceVec;
    windDetachedEnd: boolean | null;
  } | null;
  roomPortal: {
    width: number;
    height: number;
    position: ReferenceVec;
    rotation: number[];
  } | null;
  room: {
    linkedRoomCount: number;
    flags: number;
    lightingTemplate: ReferenceLink | null;
    imageSpace: ReferenceLink | null;
    linkedRooms: ReferenceLink[];
  } | null;
  portals: { origin: ReferenceLink | null; destination: ReferenceLink | null }[];
  lightData: {
    fov: number;
    fade: number;
    endDistanceCap: number;
    shadowDepthBias: number;
    nearClip: number | null;
    volumetricIntensity: number | null;
  } | null;
  mapMarker: {
    flags: number | null;
    name: string | null;
    nameStringId: number | null;
    type: number | null;
  } | null;
  patrols: {
    idleTime: number;
    idle: ReferenceLink | null;
    topic: ReferenceLink | null;
    topics: { type: number; topic: ReferenceLink | null; subtype: number | null }[];
  }[];
  lock: {
    level: number;
    levelName: string | null;
    key: ReferenceLink | null;
    flags: number;
  } | null;
  comments: string | null;
  openByDefault: boolean;
  ignoredBySandbox: boolean;
  scripts: ReferenceScriptSet | null;
  scriptCount?: number;
}

function asReferenceLink(value: unknown): ReferenceLink | null {
  if (typeof value === 'string') {
    const formKey = value.trim();
    return formKey ? { formKey, editorId: null, signature: null } : null;
  }
  if (value && typeof value === 'object') {
    const link = value as Partial<ReferenceLink>;
    if (typeof link.formKey === 'string') return link as ReferenceLink;
  }
  return null;
}

function asVec(value: unknown): ReferenceVec | null {
  if (!value || typeof value !== 'object') return null;
  const vec = value as { x?: unknown; y?: unknown; z?: unknown };
  return typeof vec.x === 'number' && typeof vec.y === 'number' && typeof vec.z === 'number'
    ? { x: vec.x, y: vec.y, z: vec.z }
    : null;
}

function normalizeEnableParent(value: ReferenceDetails['enableParent']): ReferenceDetails['enableParent'] {
  if (!value) return null;
  const raw = value as unknown as Record<string, unknown>;
  const flags = typeof raw.flags === 'number' ? raw.flags : null;
  return {
    reference: asReferenceLink(raw.reference ?? raw.parent),
    flags,
    setOppositeToParent: typeof raw.setOppositeToParent === 'boolean' ? raw.setOppositeToParent : flags !== null && (flags & 1) !== 0,
    popIn: typeof raw.popIn === 'boolean' ? raw.popIn : flags !== null && (flags & 2) !== 0,
  };
}

function normalizedTransform(raw: Record<string, unknown>): ReferenceDetails['transform'] | undefined {
  const declared = raw.transform as ReferenceDetails['transform'] | undefined;
  if (declared) return declared;
  if (raw.position == null && raw.rotation == null) return undefined;
  return {
    position: asVec(raw.position),
    rotation: asVec(raw.rotation),
    scale: typeof raw.scale === 'number' ? raw.scale : null,
  };
}

function normalizedLinkedRefs(raw: Record<string, unknown>): ReferenceDetails['linkedReferences'] {
  const items = (raw.linkedReferences as unknown[] | undefined) ?? raw.linkedRefs;
  if (!Array.isArray(items)) return [];
  return items.map(entry => {
    const item = (entry ?? {}) as { keyword?: unknown; reference?: unknown };
    return { keyword: asReferenceLink(item.keyword), reference: asReferenceLink(item.reference) };
  });
}

function normalizedActivateParents(raw: Record<string, unknown>): ReferenceDetails['activateParents'] {
  const items = raw.activateParents;
  if (!Array.isArray(items)) return (raw.activateParents as ReferenceDetails['activateParents']) ?? null;
  return {
    flags: typeof raw.activateParentFlags === 'number' ? raw.activateParentFlags : null,
    parents: items.map(entry => {
      const item = (entry ?? {}) as { reference?: unknown; delay?: unknown };
      return { reference: asReferenceLink(item.reference), delay: typeof item.delay === 'number' ? item.delay : 0 };
    }),
  };
}

function normalizedFlags(raw: Record<string, unknown>): ReferenceDetails['flags'] {
  const declared = raw.flags as ReferenceDetails['flags'] | undefined;
  if (declared) return declared;
  if (typeof raw.recordFlags !== 'number') {
    return { raw: 0, deleted: false, persistent: false, initiallyDisabled: false, respawns: null, names: [], options: [] };
  }
  return {
    raw: raw.recordFlags,
    deleted: (raw.recordFlags & 0x20) !== 0,
    persistent: (raw.recordFlags & 0x400) !== 0,
    initiallyDisabled: (raw.recordFlags & 0x800) !== 0,
    respawns: null, names: [], options: [],
  };
}

export function withDetailsToken(changes: CellEditChanges, detailsToken: string | undefined): CellEditChanges {
  return detailsToken ? { ...changes, detailsToken } : changes;
}

export function normalizeReferenceDetails(input: ReferenceDetails): ReferenceDetails {
  const raw = input as unknown as Record<string, unknown>;
  const ownership = input.ownership ?? (raw.owner ? { owner: asReferenceLink(raw.owner), noCrime: false } : null);
  const teleport = input.teleport ? {
    ...input.teleport,
    door: asReferenceLink(input.teleport.door),
    transitionInterior: asReferenceLink(input.teleport.transitionInterior),
  } : null;
  const base = input.base ?? (typeof raw.baseFormKey === 'string' ? {
    formKey: raw.baseFormKey,
    editorId: typeof raw.baseEditorId === 'string' ? raw.baseEditorId : null,
    signature: null, type: null, model: null, missing: false,
  } : input.base);
  const locationTypes = Array.isArray(raw.locationReferenceTypes) ? raw.locationReferenceTypes : [];
  return {
    ...input,
    signature: input.signature || (typeof raw.recordType === 'string' ? raw.recordType : ''),
    transform: normalizedTransform(raw) as ReferenceDetails['transform'],
    linkedReferences: normalizedLinkedRefs(raw),
    activateParents: normalizedActivateParents(raw),
    ownership,
    flags: normalizedFlags(raw),
    teleport,
    enableParent: normalizeEnableParent(input.enableParent),
    base,
    cell: asReferenceLink(input.cell),
    layer: asReferenceLink(input.layer),
    encounterZone: asReferenceLink(input.encounterZone),
    emittance: asReferenceLink(input.emittance),
    locationReference: asReferenceLink(input.locationReference),
    attachRef: asReferenceLink(input.attachRef),
    multibound: asReferenceLink(input.multibound),
    locationReferenceTypes: locationTypes
      .map(asReferenceLink)
      .filter((link): link is ReferenceLink => link !== null),
  };
}
