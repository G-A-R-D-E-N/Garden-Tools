import { describe, expect, it } from 'vitest';
import { formatCellTimings, logSeverity, raiseSeverity } from './cellLog';

describe('logSeverity', () => {
  it('marks real failures as errors', () => {
    expect(logSeverity('[10:00:00] ✗ save: boom')).toBe('error');
    expect(logSeverity('✗ edit failed')).toBe('error');
  });

  it('marks missing textures and materials as warnings, not errors', () => {
    expect(logSeverity('[10:00:00] ⚠ Textures: 5 loaded, 1 not found, 0 failed to decode, 0 shapes with no texture path')).toBe('warn');
    expect(logSeverity('    2 materials not found (bgsm path set, no material resolved)')).toBe('warn');
  });

  it('marks blocked actions and partial geometry as warnings', () => {
    expect(logSeverity('[10:00:00] x create cancelled -- no target plugin chosen.')).toBe('warn');
    expect(logSeverity('• geometry: 8/10 mesh(es) resolved, 2 failed')).toBe('warn');
  });

  it('keeps informational and clean lines green', () => {
    expect(logSeverity('ℹ Textures: 5 loaded, 0 not found, 0 failed to decode, 3 shapes with no texture path')).toBe('ok');
    expect(logSeverity('• geometry: 10/10 mesh(es) resolved, 0 failed')).toBe('ok');
    expect(logSeverity('• loaded CELL -- 12 reference(s), 12 with a model')).toBe('ok');
  });
});

describe('raiseSeverity', () => {
  it('keeps the most severe unseen level', () => {
    expect(raiseSeverity(null, 'warn')).toBe('warn');
    expect(raiseSeverity('warn', 'error')).toBe('error');
    expect(raiseSeverity('error', 'warn')).toBe('error');
  });

  it('ignores ok lines', () => {
    expect(raiseSeverity(null, 'ok')).toBeNull();
    expect(raiseSeverity('warn', 'ok')).toBe('warn');
  });
});

describe('formatCellTimings', () => {
  it('reports index and mesh timings in seconds', () => {
    const line = formatCellTimings({
      indexMs: 1500,
      wallMs: 2250,
      resolveMs: 500,
      extractMs: 1000,
      convertMs: 250,
    });
    expect(line).toBe('Timing: index 1.50s, meshes 2.25s (resolve 0.50s/extract 1.00s/convert 0.25s), textures -');
  });

  it('treats missing batch fields as zero', () => {
    expect(formatCellTimings(null)).toBe(
      'Timing: index 0.00s, meshes 0.00s (resolve 0.00s/extract 0.00s/convert 0.00s), textures -',
    );
    expect(formatCellTimings(undefined, null)).toContain('textures -');
  });

  it('sums texture decode, png write and base64 time into the texture segment', () => {
    const line = formatCellTimings({ wallMs: 1000 }, {
      textureCalls: 3,
      decodeMs: 400,
      pngWriteMs: 100,
      base64Ms: 500,
    });
    expect(line).toMatch(/textures 3 calls 1\.00s$/);
  });

  it('counts zero texture calls when the texture block omits them', () => {
    const line = formatCellTimings({}, { decodeMs: 10 });
    expect(line).toMatch(/textures 0 calls 0\.01s$/);
  });
});
