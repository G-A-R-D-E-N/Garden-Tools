import type { ReferenceDetails, ReferenceLink } from './referenceDetails';
import { primitiveBoxSize } from '../viewport/cellPrimitive';
import type { TeleportLanding } from '../../../util/referenceFieldEdits';

type Vec = { x: number; y: number; z: number };

export function linkText(link: ReferenceLink | null | undefined): string {
  if (!link) return '-';
  return link.editorId ? `${link.editorId} (${link.formKey})` : link.formKey;
}

export function teleportLanding(d: ReferenceDetails): TeleportLanding | undefined {
  const position = d.transform?.position;
  if (!position) return undefined;
  const rotation = d.transform?.rotation ?? { x: 0, y: 0, z: 0 };
  return { position: [position.x, position.y, position.z], rotation: [rotation.x, rotation.y, rotation.z] };
}

export function vecText(v: Vec): string { return `${v.x.toFixed(2)}, ${v.y.toFixed(2)}, ${v.z.toFixed(2)}`; }

export function primitiveSizeText(bounds: Vec): string {
  const size = primitiveBoxSize(bounds);
  return size ? vecText({ x: size[0], y: size[1], z: size[2] }) : '';
}

export function yesNo(value: boolean | null | undefined): string { return value ? 'Yes' : 'No'; }

export function lightRows(light: NonNullable<ReferenceDetails['lightData']>): [string, number][] {
  const entries: [string, number | null][] = [
    ['FOV', light.fov], ['Fade', light.fade], ['End distance cap', light.endDistanceCap],
    ['Shadow depth bias', light.shadowDepthBias], ['Near clip', light.nearClip], ['Volumetric intensity', light.volumetricIntensity],
  ];
  return entries.filter((entry): entry is [string, number] => typeof entry[1] === 'number');
}

export function markerLabel(marker: NonNullable<ReferenceDetails['mapMarker']>): string | number {
  return marker.name || (typeof marker.type === 'number' ? `Type ${marker.type}` : '(unnamed)');
}
