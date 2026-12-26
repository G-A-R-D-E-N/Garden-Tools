




export type BpPinKind = 'exec' | 'data';
export type BpPinDir = 'in' | 'out';
export type BpSeverity = 'error' | 'warning';

export interface BpPinDef {
  id: string;
  name: string;
  kind: BpPinKind;
  dir: BpPinDir;
  dataType: string;
  optional: boolean;
  defaultLiteral?: string | null;
  description?: string | null;
}

export interface BpNodeDef {
  type: string;
  label: string;
  category: string;
  kind: string;
  summary?: string | null;
  isPure: boolean;
  isGlobal: boolean;
  script?: string | null;
  pins: BpPinDef[];
}

export interface BpPaletteEntry {
  id: string;
  title: string;
  category: string;
  kind: string;
  signature: string;
  isPure: boolean;
}

export interface BpNode {
  id: string;
  def: string;
  kind: string;
  x: number;
  y: number;
  comment?: string | null;
  config?: Record<string, string>;
  pinValues?: Record<string, { type: string; value: string }>;
}

export interface BpWire {
  id: string;
  from: { node: string; pin: string };
  to: { node: string; pin: string };
}

export interface BpVariable {
  name: string;
  type: string;
  isProperty: boolean;
  initial?: string | null;
  flags?: string[];
}




export interface BpHeader {
  scriptName: string;
  extends?: string | null;
  flags: string[];
  imports: string[];
  docComment?: string | null;
  autoState?: string | null;
}

export interface BpDocument {
  schema: number;
  id: string;
  kind: string;
  header: BpHeader;
  variables: BpVariable[];
  structs: unknown[];
  nodes: BpNode[];
  wires: BpWire[];
}

export interface BpDiagnostic {
  code: string;
  severity: BpSeverity;
  message: string;
  nodeId?: string | null;
  pinId?: string | null;
  wireId?: string | null;
  relatedNodes?: string[];
  line?: number;
}

export interface BpViewport {
  x: number;
  y: number;
  k: number;
}

export const emptyDocument = (scriptName = 'MyScript'): BpDocument => ({
  schema: 1,
  id: newId('doc'),
  kind: 'papyrusScript',
  header: { scriptName, extends: null, flags: [], imports: [], docComment: null, autoState: null },
  variables: [],
  structs: [],
  nodes: [],
  wires: [],
});




let sequence = 0;
export function newId(prefix = 'n'): string {
  sequence += 1;
  return `${prefix}${sequence.toString(36)}${Date.now().toString(36)}`;
}

export const pinKey = (nodeId: string, pinId: string): string => `${nodeId}\u0000${pinId}`;



export const NODE_WIDTH = 190;
export const HEADER_H = 26;
export const PIN_ROW_H = 22;
export const PIN_PAD = 6;

export function pinRowIndex(def: BpNodeDef | undefined, pinId: string, dir: BpPinDir): number {
  if (!def) return 0;
  const rows = def.pins.filter((p) => p.dir === dir);
  const index = rows.findIndex((p) => p.id === pinId);
  return index < 0 ? 0 : index;
}

export function pinAnchor(
  node: BpNode,
  def: BpNodeDef | undefined,
  pinId: string,
  dir: BpPinDir,
): { x: number; y: number } {
  const row = pinRowIndex(def, pinId, dir);
  return {
    x: node.x + (dir === 'out' ? NODE_WIDTH : 0),
    y: node.y + HEADER_H + PIN_PAD + row * PIN_ROW_H + PIN_ROW_H / 2,
  };
}

export function nodeHeight(def: BpNodeDef | undefined): number {
  if (!def) return HEADER_H + PIN_ROW_H;
  const ins = def.pins.filter((p) => p.dir === 'in').length;
  const outs = def.pins.filter((p) => p.dir === 'out').length;
  return HEADER_H + PIN_PAD * 2 + Math.max(ins, outs, 1) * PIN_ROW_H;
}

export function nodeBounds(node: BpNode, def: BpNodeDef | undefined) {
  return { x: node.x, y: node.y, w: NODE_WIDTH, h: nodeHeight(def) };
}



export function wirePath(x1: number, y1: number, x2: number, y2: number): string {
  const reach = Math.min(Math.max(Math.abs(x2 - x1) * 0.5, 40), 180);
  return `M ${x1} ${y1} C ${x1 + reach} ${y1}, ${x2 - reach} ${y2}, ${x2} ${y2}`;
}

export interface BpConnectSource {
  node: string;
  pin: string;
  def: BpPinDef;
}




export function canConnect(
  from: BpPinDef,
  to: BpPinDef,
  subtypes?: Record<string, string[]>,
): boolean {
  if (from.kind !== to.kind) return false;
  if (from.dir === to.dir) return false;

  const out = from.dir === 'out' ? from : to;
  const into = from.dir === 'out' ? to : from;
  if (out.kind === 'exec') return true;

  const a = baseType(out.dataType);
  const b = baseType(into.dataType);
  if (b === 'var' || a === 'none' || isUnbound(out.dataType) || isUnbound(into.dataType)) return true;

  const outArray = isArrayType(out.dataType);
  const intoArray = isArrayType(into.dataType);
  const toBoolOrString = b === 'bool' || b === 'string';
  if (outArray !== intoArray) return outArray && toBoolOrString;
  if (a === b || (toBoolOrString && !intoArray)) return true;
  if (isOpenType(a) || isOpenType(b)) return true;
  if (intoArray) return false;
  if (a === 'int' && b === 'float') return true;
  if (PRIMITIVES.has(a) || PRIMITIVES.has(b)) return false;

  return !subtypes || (subtypes[a] ?? []).includes(b);
}

const PRIMITIVES = new Set(['int', 'float', 'bool', 'string']);
const isUnbound = (written: string): boolean => written === 'T' || written === 'var';
const isOpenType = (base: string): boolean => base === 't' || base === 'var' || base.startsWith('elementof ');

const baseType = (written: string): string =>
  (written.endsWith('[]') ? written.slice(0, -2) : written).toLowerCase();

export const isArrayType = (written: string): boolean => written.endsWith('[]');
