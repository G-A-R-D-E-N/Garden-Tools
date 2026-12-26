import type { ReferenceScriptNode, ReferenceScriptProperty, ReferenceStructMember } from '../panels/cell/references/referenceDetails';
import type { CellScriptArrayChange, CellScriptValueChange } from '../core/hosts/cell';

export type ScriptValueKind = CellScriptValueChange['kind'];
export type ScriptValueDraft = string | boolean;

const KINDS: Record<number, ScriptValueKind> = { 1: 'object', 2: 'string', 3: 'int', 4: 'float', 5: 'bool' };

export function scriptValueKind(prop: ReferenceScriptProperty): ScriptValueKind | null {
  if (prop.undecoded || prop.flags === 3) return null;
  return KINDS[prop.type] ?? KINDS[prop.type - 10] ?? null;
}

export function isScriptArray(prop: ReferenceScriptProperty): boolean {
  return prop.type >= 11 && prop.type <= 15 && Array.isArray(prop.elements);
}

function linkKey(value: unknown): string {
  const link = (value as { object?: { formKey?: string } | null } | null)?.object;
  return link?.formKey ?? '';
}

function aliasOf(value: unknown): number | undefined {
  const alias = (value as { alias?: unknown } | null)?.alias;
  return typeof alias === 'number' ? alias : undefined;
}

export function storedScriptValue(kind: ScriptValueKind, value: unknown): ScriptValueDraft {
  if (kind === 'object') return linkKey(value);
  if (kind === 'bool') return value === true;
  return value === null || value === undefined ? '' : String(value);
}

function parsed(kind: ScriptValueKind, draft: ScriptValueDraft): string | number | boolean | null {
  if (kind === 'bool') return draft === true;
  if (typeof draft !== 'string') return null;
  if (kind === 'string' || kind === 'object') return draft;
  const text = draft.trim();
  if (text === '') return null;
  const number = Number(text);
  if (!Number.isFinite(number)) return null;
  if (kind === 'int') return Number.isInteger(number) && number >= -2147483648 && number <= 2147483647 ? number : null;
  return number;
}

function valueChange(
  script: number, property: number, kind: ScriptValueKind, stored: unknown, draft: ScriptValueDraft,
): CellScriptValueChange | null {
  const value = parsed(kind, draft);
  if (value === null) return null;
  const same = kind === 'object' ? value === linkKey(stored)
    : kind === 'string' || kind === 'bool' ? value === stored
      : value === Number(stored);
  if (same) return null;
  const change: CellScriptValueChange = { script, property, kind, value };
  if (kind === 'object') {
    const alias = aliasOf(stored);
    if (alias !== undefined) change.alias = alias;
  }
  return change;
}

export function scriptValueChange(
  script: number, property: number, prop: ReferenceScriptProperty,
  element: number | null, draft: ScriptValueDraft,
): CellScriptValueChange | null {
  const kind = scriptValueKind(prop);
  if (kind === null) return null;
  const change = valueChange(script, property, kind, element === null ? prop.value : (prop.elements as unknown[])[element], draft);
  if (change !== null && element !== null) change.element = element;
  return change;
}

export interface ScriptTreeLeaf {
  path: number[];
  label: string;
  kind: ScriptValueKind;
  node: ReferenceScriptNode;
}

function leafKind(node: ReferenceScriptNode): ScriptValueKind | null {
  return node.flags === 3 ? null : KINDS[node.type] ?? null;
}

function collect(node: ReferenceScriptNode, path: number[], label: string, out: ScriptTreeLeaf[]): void {
  const kind = leafKind(node);
  if (kind !== null) {
    out.push({ path, label, kind, node });
    return;
  }
  node.children.forEach((child, index) => {
    const named = node.type === 7 ? `${label}.${child.name}` : `${label}[${index}]`;
    collect(child, [...path, index], named, out);
  });
}

export function isScriptTree(prop: ReferenceScriptProperty): boolean {
  return (prop.type === 7 || prop.type === 17) && !!prop.tree && prop.flags !== 3;
}

export function scriptTreeLeaves(prop: ReferenceScriptProperty): ScriptTreeLeaf[] {
  const out: ScriptTreeLeaf[] = [];
  if (prop.tree) collect(prop.tree, [], prop.name, out);
  return out;
}

export function scriptLeafChange(
  script: number, property: number, leaf: ScriptTreeLeaf, draft: ScriptValueDraft,
): CellScriptValueChange | null {
  const change = valueChange(script, property, leaf.kind, leaf.node.value, draft);
  if (change !== null) change.path = leaf.path;
  return change;
}

export interface ScriptArrayRef {
  path: number[];
  label: string;
  type: number;
  count: number;
}

function collectArrays(node: ReferenceScriptNode, path: number[], label: string, out: ScriptArrayRef[]): void {
  if (node.flags === 3) return;
  if (node.type === 17 || (node.type >= 11 && node.type <= 15)) out.push({ path, label, type: node.type, count: node.children.length });
  if (node.type !== 7 && node.type !== 17) return;
  node.children.forEach((child, index) => {
    collectArrays(child, [...path, index], node.type === 7 ? `${label}.${child.name}` : `${label}[${index}]`, out);
  });
}

export function scriptArrays(prop: ReferenceScriptProperty): ScriptArrayRef[] {
  if (prop.flags === 3 || (prop.undecoded && !prop.tree)) return [];
  if (prop.tree) {
    const out: ScriptArrayRef[] = [];
    collectArrays(prop.tree, [], prop.name, out);
    return out;
  }
  if (isScriptArray(prop) && scriptValueKind(prop) !== null) {
    return [{ path: [], label: prop.name, type: prop.type, count: (prop.elements as unknown[]).length }];
  }
  return [];
}

export function arrayElementKind(array: ScriptArrayRef): ScriptValueKind | null {
  return KINDS[array.type - 10] ?? null;
}

export function arrayRemoveChange(script: number, property: number, array: ScriptArrayRef, index: number): CellScriptArrayChange | null {
  if (index < 0 || index >= array.count) return null;
  const change: CellScriptArrayChange = { script, property, op: 'remove', index };
  if (array.path.length > 0) change.path = array.path;
  return change;
}

export function arrayAppendChange(script: number, property: number, array: ScriptArrayRef, draft: ScriptValueDraft,
  members?: ReferenceStructMember[] | null): CellScriptArrayChange | null {
  const change: CellScriptArrayChange = { script, property, op: 'append' };
  if (array.path.length > 0) change.path = array.path;
  if (array.type === 17) {
    if (array.count > 0) return change;
    return members && members.length > 0 ? { ...change, members: members.map(({ name, type }) => ({ name, type })) } : null;
  }
  const kind = arrayElementKind(array);
  if (kind === null) return null;
  const value = parsed(kind, draft);
  if (value === null) return null;
  return { ...change, kind, value };
}

export function blankScriptValue(kind: ScriptValueKind): ScriptValueDraft {
  return kind === 'bool' ? false : '';
}
