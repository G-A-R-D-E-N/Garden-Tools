import type { CellEditChanges, CellFieldSub } from '../core/backend';
import type { ReferenceDetails, ReferenceLink } from '../panels/cell/references/referenceDetails';
import { parseByte, parseFiniteNumber } from './referenceEdits';

export type FieldGroups = Record<string, CellFieldSub[]>;
type Details = ReferenceDetails;

const key = (link: ReferenceLink | null | undefined): string | null => link?.formKey ?? null;

export function fieldsChange(stored: FieldGroups, next: FieldGroups): CellEditChanges | undefined {
  const fields: NonNullable<CellEditChanges['fields']> = {};
  for (const group of Object.keys(next)) {
    if (JSON.stringify(stored[group] ?? []) !== JSON.stringify(next[group])) fields[group] = next[group].length === 0 ? null : next[group];
  }
  return Object.keys(fields).length === 0 ? undefined : { fields };
}

export function parseInteger(text: string, low: number, high: number): number | null {
  const value = parseFiniteNumber(text);
  return value !== null && Number.isInteger(value) && value >= low && value <= high ? value : null;
}

export type ScalarKind = 'int' | 'uint' | 'float';

export function parseScalar(text: string, kind: ScalarKind): number | null {
  if (kind === 'float') return parseFiniteNumber(text);
  return kind === 'int' ? parseInteger(text, -2147483648, 2147483647) : parseInteger(text, 0, 4294967295);
}

export function scalarGroup(signature: string, text: string, kind: ScalarKind): CellFieldSub[] | null {
  if (text.trim() === '') return [];
  const value = parseScalar(text, kind);
  return value === null ? null : [[signature, value]];
}

export function linkGroup(signature: string, formKey: string | null): CellFieldSub[] {
  return formKey === null ? [] : [[signature, formKey]];
}

export const ACTION_FLAG_BITS = [
  { bit: 0, name: 'Use default' },
  { bit: 1, name: 'Activate' },
  { bit: 2, name: 'Open' },
  { bit: 3, name: 'Open by default' },
];

export interface ExtraDataDraft {
  count: string;
  health: string;
  headTracking: string;
  actionFlags: number | null;
}

export function storedExtraData(d: Details): ExtraDataDraft {
  return {
    count: d.count === null || d.count === undefined ? '' : String(d.count),
    health: d.health === null || d.health === undefined ? '' : String(d.health),
    headTracking: d.headTrackingWeight === null || d.headTrackingWeight === undefined ? '' : String(d.headTrackingWeight),
    actionFlags: d.actionFlags ?? null,
  };
}

export function extraDataGroups(draft: ExtraDataDraft): FieldGroups | null {
  const count = scalarGroup('XCNT', draft.count, 'int');
  const health = scalarGroup('XHLT', draft.health, 'uint');
  const headTracking = scalarGroup('XHTW', draft.headTracking, 'float');
  if (count === null || health === null || headTracking === null) return null;
  return {
    count, health, headTracking,
    actionFlags: draft.actionFlags === null ? [] : [['XACT', draft.actionFlags]],
  };
}

export interface ZoneDraft {
  levelModifier: string;
  encounterZone: string | null;
}

export function zoneGroups(draft: ZoneDraft): FieldGroups | null {
  const level = scalarGroup('XLCM', draft.levelModifier, 'int');
  return level === null ? null : { levelModifier: level, encounterZone: linkGroup('XEZN', draft.encounterZone) };
}

export function storedZone(d: Details): ZoneDraft {
  return { levelModifier: d.levelModifier === null || d.levelModifier === undefined ? '' : String(d.levelModifier), encounterZone: key(d.encounterZone) };
}

export interface PlacementDraft {
  emittance: string | null;
  locationTypes: (string | null)[];
}

export function placementGroups(draft: PlacementDraft): FieldGroups | null {
  if (draft.locationTypes.some(type => type === null)) return null;
  const types = draft.locationTypes as string[];
  return { emittance: linkGroup('XEMI', draft.emittance), locationRefTypes: types.length === 0 ? [] : [['XLRT', ...types]] };
}

export function storedPlacement(d: Details): PlacementDraft {
  return { emittance: key(d.emittance), locationTypes: (d.locationReferenceTypes ?? []).map(key) };
}

export interface RoomDraft {
  multibound: string | null;
  multiboundPrimitive: boolean;
  hasRoom: boolean;
  roomFlags: number;
  lightingTemplate: string | null;
  imageSpace: string | null;
  linkedRooms: (string | null)[];
  portals: { origin: string | null; destination: string | null }[];
}

export function storedRoom(d: Details): RoomDraft {
  return {
    multibound: key(d.multibound),
    multiboundPrimitive: d.multiboundPrimitive === true,
    hasRoom: d.room !== null && d.room !== undefined,
    roomFlags: (d.room?.flags ?? 0) & 0x3F,
    lightingTemplate: key(d.room?.lightingTemplate),
    imageSpace: key(d.room?.imageSpace),
    linkedRooms: (d.room?.linkedRooms ?? []).map(key),
    portals: (d.portals ?? []).map(portal => ({ origin: key(portal.origin), destination: key(portal.destination) })),
  };
}

export function roomGroups(draft: RoomDraft): FieldGroups | null {
  if (draft.linkedRooms.some(room => room === null)) return null;
  if (draft.portals.some(portal => portal.origin === null || portal.destination === null)) return null;
  const portalKeys: string[] = [];
  for (const portal of draft.portals) portalKeys.push(portal.origin as string, portal.destination as string);
  const room: CellFieldSub[] = [];
  if (draft.hasRoom) {
    room.push(['XRMR', 0, draft.roomFlags]);
    if (draft.lightingTemplate !== null) room.push(['LNAM', draft.lightingTemplate]);
    if (draft.imageSpace !== null) room.push(['INAM', draft.imageSpace]);
    for (const linked of draft.linkedRooms) room.push(['XLRM', linked]);
  }
  return {
    multibound: linkGroup('XMBR', draft.multibound),
    multiboundPrimitive: draft.multiboundPrimitive ? [['XMBP']] : [],
    room,
    portals: portalKeys.length === 0 ? [] : [['XPOD', ...portalKeys]],
  };
}

export interface LightDraft {
  radius: string;
  hasLight: boolean;
  light: string[];
  hasAlpha: boolean;
  alpha: string[];
}

export const LIGHT_LABELS = ['FOV', 'Fade', 'End distance cap', 'Shadow depth bias', 'Near clip', 'Volumetric intensity'];

export function storedLight(d: Details): LightDraft {
  const light = d.lightData;
  return {
    radius: d.radius === null || d.radius === undefined ? '' : String(d.radius),
    hasLight: light !== null && light !== undefined,
    light: light
      ? [light.fov, light.fade, light.endDistanceCap, light.shadowDepthBias, light.nearClip, light.volumetricIntensity].map(v => (v === null ? '' : String(v)))
      : ['', '', '', '', '', ''],
    hasAlpha: d.alpha !== null && d.alpha !== undefined,
    alpha: d.alpha ? [String(d.alpha.cutoff), String(d.alpha.base)] : ['', ''],
  };
}

export function lightGroups(draft: LightDraft): FieldGroups | null {
  const radius = scalarGroup('XRDS', draft.radius, 'float');
  if (radius === null) return null;
  let lightData: CellFieldSub[] = [];
  if (draft.hasLight) {
    const values = draft.light.map(text => parseFiniteNumber(text));
    const required = values.slice(0, 4);
    if (required.some(value => value === null)) return null;
    if (values[4] === null && values[5] !== null) return null;
    lightData = [['XLIG', ...values.filter((value): value is number => value !== null)]];
  }
  let alpha: CellFieldSub[] = [];
  if (draft.hasAlpha) {
    const bytes = draft.alpha.map(parseByte);
    if (bytes.some(value => value === null)) return null;
    alpha = [['XALP', ...(bytes as number[])]];
  }
  return { radius, lightData, alpha };
}

export interface PatrolDraft {
  idleTime: string;
  idle: string | null;
  topic: string | null;
  topics: { type: 0 | 1; topic: string | null; subtype: string }[];
}

export function storedPatrols(d: Details): PatrolDraft[] {
  return (d.patrols ?? []).map(patrol => ({
    idleTime: String(patrol.idleTime),
    idle: key(patrol.idle),
    topic: key(patrol.topic),
    topics: (patrol.topics ?? []).map(topic => ({
      type: (topic.type === 1 ? 1 : 0) as 0 | 1,
      topic: key(topic.topic),
      subtype: topic.subtype === null || topic.subtype === undefined ? '' : fourCharacters(topic.subtype),
    })).filter(topic => topic.type !== 0 || topic.topic !== null),
  }));
}

export function fourCharacters(value: number): string {
  return String.fromCharCode(value & 255, (value >>> 8) & 255, (value >>> 16) & 255, (value >>> 24) & 255);
}

export function patrolGroups(draft: PatrolDraft[], isActor: boolean): FieldGroups | null {
  const subs: CellFieldSub[] = [];
  for (const patrol of draft) {
    const idleTime = parseFiniteNumber(patrol.idleTime);
    if (idleTime === null) return null;
    subs.push(['XPRD', idleTime], ['XPPA']);
    if (patrol.idle !== null) subs.push(['INAM', patrol.idle]);
    for (const topic of patrol.topics) {
      if (topic.type === 0) {
        if (topic.topic === null) return null;
        subs.push(['PDTO', 0, topic.topic]);
      }
      else if (topic.subtype.length === 4) subs.push(['PDTO', 1, topic.subtype]);
      else return null;
    }
    // The game reads past XPPA until it meets PDTO or TNAM.
    if (isActor && patrol.topic !== null) subs.push(['TNAM', patrol.topic]);
    else if (patrol.topics.length === 0) subs.push(['PDTO', 0, null]);
  }
  return { patrol: subs };
}

export interface ActivateParentsDraft {
  flags: number | null;
  parents: { reference: string | null; delay: string }[];
}

export function storedActivateParents(d: Details): ActivateParentsDraft {
  return {
    flags: d.activateParents?.flags ?? null,
    parents: (d.activateParents?.parents ?? []).map(parent => ({ reference: key(parent.reference), delay: String(parent.delay) })),
  };
}

export function activateParentsGroups(draft: ActivateParentsDraft): FieldGroups | null {
  const parents: CellFieldSub[] = [];
  for (const parent of draft.parents) {
    const delay = parseFiniteNumber(parent.delay);
    if (parent.reference === null || delay === null) return null;
    parents.push(['XAPR', parent.reference, delay]);
  }
  return { activateParentFlags: draft.flags === null ? [] : [['XAPD', draft.flags]], activateParents: parents };
}

export interface MapMarkerDraft {
  present: boolean;
  flags: number;
  name: string;
  nameStringId: number | null;
  type: string;
}

export const MAP_MARKER_BITS = [
  { bit: 0, name: 'Visible' },
  { bit: 1, name: 'Can travel to' },
  { bit: 2, name: '"Show all" hidden' },
  { bit: 3, name: 'Use location name' },
];

export function storedMapMarker(d: Details): MapMarkerDraft {
  const marker = d.mapMarker;
  return {
    present: marker !== null && marker !== undefined,
    flags: marker?.flags ?? 0,
    name: marker?.name ?? '',
    nameStringId: marker?.nameStringId ?? null,
    type: marker?.type === null || marker?.type === undefined ? '0' : String(marker.type),
  };
}

export function mapMarkerGroups(draft: MapMarkerDraft): FieldGroups | null {
  if (!draft.present) return { mapMarker: [] };
  const type = parseByte(draft.type);
  if (type === null || draft.flags < 0 || draft.flags > 255) return null;
  return {
    mapMarker: [['XMRK'], ['FNAM', draft.flags], ['FULL', draft.nameStringId ?? draft.name], ['TNAM', type]],
  };
}

export interface SplineDraft {
  present: boolean;
  slack: string;
  thickness: string;
  half: [string, string, string];
  wind: boolean;
}

export function storedSpline(d: Details): SplineDraft {
  const spline = d.spline;
  const half = spline?.halfExtents;
  return {
    present: spline !== null && spline !== undefined,
    slack: String(spline?.slack ?? 0.1),
    thickness: String(spline?.thickness ?? 4),
    half: [String(half?.x ?? 0), String(half?.y ?? 0), String(half?.z ?? 0)],
    wind: spline?.windDetachedEnd === true,
  };
}

export function splineGroups(draft: SplineDraft): FieldGroups | null {
  if (!draft.present) return { spline: [] };
  const slack = parseFiniteNumber(draft.slack);
  const thickness = parseFiniteNumber(draft.thickness);
  const half = draft.half.map(parseFiniteNumber);
  if (slack === null || slack < 0 || thickness === null || thickness <= 0 || half.some(n => n === null)) return null;
  return { spline: [['XBSD', slack, thickness, half[0]!, half[1]!, half[2]!, draft.wind ? 1 : 0]] };
}
