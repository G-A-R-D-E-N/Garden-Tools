import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed } from '../hkxParse';

export interface HkxObjectField {
  name: string;
  offset: number;
  size: number;
  hex: string;
}

export interface HkxObjectReference {
  source: number;
  member: string;
  target_section: number;
  target_offset: number;
  target_object: number;
  target_class: string;
}

export interface HkxObjectDetail {
  index: number;
  offset: number;
  signature: number;
  class_name: string;
  layout_size: number;
  size: number;
  layout_known: boolean;
  fields: HkxObjectField[];
  references: HkxObjectReference[];
}

export interface HkxObjectView {
  object_count: number;
  matched: number;
  classes: string[];
  objects: HkxObjectDetail[];
  diagnostics: string[];
}

export async function readObjects(host: HkxHost, path: string, classPrefix: string, knownLayoutOnly: boolean,
                                 limit: number): Promise<HkxObjectView> {
  if (!host.InspectObjects) throw new Error('this host build cannot inspect HKX objects');
  const view = parsed<HkxObjectView & { error?: string }>(
    await host.InspectObjects(path, classPrefix, knownLayoutOnly, limit));
  if (!Array.isArray(view.objects)) throw new Error('object view has no object list');
  return view;
}

export const describeObjectView = (view: HkxObjectView): string =>
  `${view.matched} of ${view.object_count} objects, ${view.classes.length} class` +
  `${view.classes.length === 1 ? '' : 'es'}` +
  (view.diagnostics.length > 0 ? `, ${view.diagnostics.length} without a generated layout` : '');

export const describeReference = (reference: HkxObjectReference): string => {
  const from = reference.member || `0x${reference.source.toString(16)}`;
  if (reference.target_object < 0) return `${from} -> section ${reference.target_section} 0x${reference.target_offset.toString(16)}`;
  return `${from} -> object ${reference.target_object} ${reference.target_class}`;
};
