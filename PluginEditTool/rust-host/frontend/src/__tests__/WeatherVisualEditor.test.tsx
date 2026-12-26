import { describe, expect, it } from 'vitest';
import { curvesOf, isCurveBase } from '../Editors/environment/curveModel';
import type { Field, Snapshot } from '../Editors/record/recordModel';

const field = (base: string, index: number | null, value = '1'): Field => ({
  path: index === null ? base : `${base}[${index}]`, base, index, value, editable: true, isRef: false,
});

const snapshot = (fields: Field[]): Snapshot => ({
  formKey: '000A00:Patch.esp', editorId: 'Test', type: 'IMAD', plugin: 'Patch.esp', fields, counts: new Map(),
});

describe('weather and image-space curve model', () => {
  it('recognises curve member field bases', () => {
    expect(isCurveBase('BlurRadiusTime')).toBe(true);
    expect(isCurveBase('TintColorGreen')).toBe(true);
    expect(isCurveBase('TintColor')).toBe(false);
  });

  it('groups indexed time curves, sorts keys, and drops groups without a Time member', () => {
    const snap = snapshot([
      field('BlurRadiusTime', 2), field('BlurRadiusTime', 0), field('BlurRadiusValue', 0),
      field('TintColorTime', 0), field('TintColorRed', 0),
      field('BlurRadiusTime', null), field('Duration', null),
    ]);
    const curves = curvesOf(snap);
    expect(curves.map(curve => curve.prefix)).toEqual(['BlurRadius', 'TintColor']);
    expect(curves[0].keys).toEqual([0, 2]);
    expect(curves[0].members.map(member => member.suffix).sort()).toEqual(['Time', 'Value']);
    expect(curves[1].keys).toEqual([0]);
    expect(curves[1].members.map(member => member.base)).toContain('TintColorRed');
  });
});
