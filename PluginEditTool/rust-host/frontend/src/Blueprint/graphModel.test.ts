import { describe, expect, it } from 'vitest';
import { canConnect, type BpPinDef } from './graphModel';

const pin = (dir: 'in' | 'out', dataType: string): BpPinDef =>
  ({ id: dir, name: dir, kind: 'data', dir, dataType, optional: false });
const wires = (from: string, to: string) => canConnect(pin('out', from), pin('in', to));

describe('canConnect data types', () => {
  it('refuses primitive, object and array mismatches without a subtype table', () => {
    expect(wires('Int', 'ObjectReference')).toBe(false);
    expect(wires('Float', 'Int')).toBe(false);
    expect(wires('ObjectReference', 'Int')).toBe(false);
    expect(wires('Int[]', 'Int')).toBe(false);
    expect(wires('Int', 'Int[]')).toBe(false);
    expect(wires('Int', 'String[]')).toBe(false);
    expect(wires('Int', 'T[]')).toBe(false);
    expect(wires('Int[]', 'Float[]')).toBe(false);
    expect(wires('Actor[]', 'ObjectReference[]')).toBe(false);
    expect(wires('Int[]', 'elementof T')).toBe(false);
  });

  it('keeps implicit conversions, generic pins and object links', () => {
    expect(wires('Int', 'Float')).toBe(true);
    expect(wires('ObjectReference', 'Bool')).toBe(true);
    expect(wires('Int[]', 'String')).toBe(true);
    expect(wires('None', 'Actor')).toBe(true);
    expect(wires('Actor', 'ObjectReference')).toBe(true);
    expect(wires('Int[]', 'T[]')).toBe(true);
    expect(wires('elementof T', 'Int')).toBe(true);
    expect(wires('Int[]', 'T')).toBe(true);
    expect(wires('Int[]', 'var')).toBe(true);
    expect(wires('None', 'Int[]')).toBe(true);
  });
});
