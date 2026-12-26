import { describe, expect, it, vi } from 'vitest';
import type { CellHost } from '../core/backend';
import { auditCellNavmesh } from '../panels/cell/navmesh/navmeshApi';

function cellWithAudit(reply: string): CellHost {
  return { GetNavmeshAudit: vi.fn(async () => reply) } as unknown as CellHost;
}

describe('auditCellNavmesh', () => {
  it('reports broken links, open seams and islands as navmesh problems', async () => {
    const cell = cellWithAudit(JSON.stringify({
      brokenLinks: 1, openBorderEdges: 1, islands: 1,
      items: [
        { kind: 'brokenLink', navmesh: '000001:Mod.esp', triangle: 4, target: '000002:Mod.esp' },
        { kind: 'openBorderEdge', navmesh: '000001:Mod.esp', triangle: 7, edge: 2 },
        { kind: 'island', navmesh: '000001:Mod.esp', triangle: 9, size: 3 },
      ],
    }));
    const result = await auditCellNavmesh(cell, '000001:Mod.esp');
    expect(result.summary).toBe('Audit: 1 broken link(s), 1 open border edge(s), 1 island(s).');
    expect(result.problems.map(problem => problem.Code)).toEqual(['BROKEN_LINK', 'OPEN_SEAM', 'ISLAND']);
    expect(result.problems[0]).toMatchObject({ Severity: 'error', triangle: 4 });
    expect(result.problems[1].Description).toBe('000001:Mod.esp tri #7 open border edge #2');
    expect(result.problems[2]).toMatchObject({ Severity: 'warning', count: 1 });
  });

  it('reports a clean audit and rejects a host without navmesh auditing', async () => {
    const clean = cellWithAudit(JSON.stringify({ brokenLinks: 0, openBorderEdges: 0, islands: 0, items: [] }));
    const result = await auditCellNavmesh(clean, '000001:Mod.esp');
    expect(result).toEqual({ summary: 'Seam & island audit clean (0 broken links, 0 open borders, 0 islands).', problems: [] });
    const plain = {} as unknown as CellHost;
    await expect(auditCellNavmesh(plain, '000001:Mod.esp')).rejects.toThrow('not available');
  });
});
