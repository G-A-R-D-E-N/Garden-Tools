import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import NavmeshPanel from './NavmeshPanel';

const bridge = vi.hoisted(() => ({
  enabled: true,
  info: vi.fn<(...args: unknown[]) => Promise<string>>(),
  vertices: vi.fn<(...args: unknown[]) => Promise<string>>(),
  triangles: vi.fn<(...args: unknown[]) => Promise<string>>(),
  links: vi.fn<(...args: unknown[]) => Promise<string>>(),
  audit: vi.fn<(...args: unknown[]) => Promise<string>>(),
}));

vi.mock('../../core/backend', () => ({
  getCell: () => (bridge.enabled
    ? {
      GetNavmeshInfo: bridge.info, GetNavmeshVertices: bridge.vertices, GetNavmeshTriangles: bridge.triangles,
      GetNavmeshLinks: bridge.links, GetNavmeshAudit: bridge.audit,
    }
    : undefined),
}));

const page = (items: unknown[]) => JSON.stringify({ total: items.length, offset: 0, returned: items.length, items });

const info = {
  cellFormKey: '000800:Base.esm',
  navmeshes: [
    { formKey: '000801:Base.esm', persistent: false, triangleCount: 2 },
    { formKey: '000802:Base.esm', persistent: false, triangleCount: 1 },
  ],
};

const triangles = [
  { index: 0, vertices: [0, 1, 2], edges: [1, -1, 0], extraEdge: [false, false, true], clearance: 0, traversal: 0, flags: 4 },
  { index: 1, vertices: [1, 3, 2], edges: [-1, -1, -1], extraEdge: [false, false, false], clearance: 0, traversal: 0, flags: 0xA4 },
];

const audit = {
  scope: 'worldspace', target: '000800:Base.esm', navmeshes: 2, triangles: 3, skippedTriangles: 0, components: 2,
  outerEdges: 0, brokenLinks: 0, openBorderEdges: 1, islands: 1, unreadable: [], total: 2, truncated: false,
  items: [
    { kind: 'island', navmesh: '000802:Base.esm', triangle: 1, edge: 0, target: '', size: 1 },
    { kind: 'openBorderEdge', navmesh: '000801:Base.esm', triangle: 0, edge: 1, target: '', size: 0 },
  ],
};

beforeEach(() => {
  vi.resetAllMocks();
  bridge.enabled = true;
  bridge.info.mockResolvedValue(JSON.stringify(info));
  bridge.vertices.mockResolvedValue(page([
    { index: 0, x: 0, y: 0, z: 0 }, { index: 1, x: 100, y: 0, z: 0 },
    { index: 2, x: 0, y: 200, z: 0 }, { index: 3, x: 100, y: 200, z: 0 },
  ]));
  bridge.triangles.mockResolvedValue(page(triangles));
  bridge.links.mockResolvedValue(JSON.stringify({
    edgeLinks: [{ index: 0, type: 0, navmesh: '000802:Base.esm', triangle: 5, edge: 1 }],
    doors: [{ triangle: 1, crc: 7, door: '000811:Base.esm' }],
  }));
  bridge.audit.mockResolvedValue(JSON.stringify(audit));
});

afterEach(cleanup);

async function loadCell() {
  fireEvent.change(screen.getByPlaceholderText(/cell formkey or editorid/i), { target: { value: '000800:Base.esm' } });
  fireEvent.click(screen.getByRole('button', { name: 'Load' }));
  return screen.findByTestId('navmesh-svg');
}

describe('navmesh panel', () => {
  // Detects: loading a cell must draw one polygon per triangle with the door and flag tints, and clicking one must show its edges, flags and door.
  it('draws the first navmesh of a cell and shows a clicked triangle', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();

    expect(bridge.info).toHaveBeenCalledWith('000800:Base.esm');
    expect(bridge.vertices).toHaveBeenCalledWith('000801:Base.esm', 0, 2000);
    expect(screen.getByTestId('tri-0')).toBeTruthy();
    expect(screen.getByTestId('tri-1').getAttribute('class')).toContain('navmesh-tri-door');
    expect(screen.getByTestId('tri-1').getAttribute('class')).toContain('navmesh-tri-flags');

    fireEvent.click(screen.getByTestId('tri-0'));
    const details = screen.getByTestId('triangle-details');
    expect(details.textContent).toContain('Flags 0x4');
    expect(details.textContent).toContain('neighbour triangle 1');
    expect(details.textContent).toContain('link to 000802:Base.esm triangle 5 edge 1');
    expect(screen.getByTestId('tri-0').getAttribute('class')).toContain('navmesh-tri-selected');

    fireEvent.click(screen.getByTestId('tri-1'));
    expect(screen.getByTestId('triangle-details').textContent).toContain('Door 000811:Base.esm');
    expect(screen.getByTestId('triangle-details').textContent).toContain('Flags: Overlapping, other 0x80');
  });

  // Detects: a failed geometry read must not throw away the cell info, so another navmesh can still be picked.
  it('keeps the cell navmesh list when one navmesh cannot be read', async () => {
    bridge.vertices.mockRejectedValue(new Error('bad mesh'));
    render(<NavmeshPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/cell formkey or editorid/i), { target: { value: '000800:Base.esm' } });
    fireEvent.click(screen.getByRole('button', { name: 'Load' }));

    expect(await screen.findByText('Could not read navmesh: bad mesh')).toBeTruthy();
    expect(screen.getByRole('combobox', { name: 'Navmesh' }).querySelectorAll('option')).toHaveLength(2);
  });

  // Detects: a known NAVM FormKey must open directly, without knowing or loading its cell first.
  it('opens a navmesh straight from its FormKey', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/navmesh formkey/i), { target: { value: ' 000802:Base.esm ' } });
    fireEvent.click(screen.getByRole('button', { name: 'Open navmesh' }));

    expect(await screen.findByTestId('navmesh-svg')).toBeTruthy();
    expect(bridge.vertices).toHaveBeenCalledWith('000802:Base.esm', 0, 2000);
    expect(bridge.info).not.toHaveBeenCalled();
    expect(screen.queryByRole('combobox', { name: 'Navmesh' })).toBeNull();
  });

  // Detects: a direct open that fails must keep the loaded cell, its navmesh list and its audit.
  it('keeps the loaded cell and audit when a direct open fails', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();
    fireEvent.click(screen.getByRole('button', { name: 'Audit' }));
    await screen.findByTestId('audit-result');
    bridge.vertices.mockRejectedValueOnce(new Error('bad mesh'));
    fireEvent.change(screen.getByPlaceholderText(/navmesh formkey/i), { target: { value: '000803:Base.esm' } });
    fireEvent.click(screen.getByRole('button', { name: 'Open navmesh' }));

    expect(await screen.findByText('Could not read navmesh: bad mesh')).toBeTruthy();
    expect(screen.getByTestId('navmesh-svg')).toBeTruthy();
    expect(screen.getByRole('combobox', { name: 'Navmesh' })).toBeTruthy();
    expect(screen.getByTestId('audit-result')).toBeTruthy();
  });

  // Detects: zooming with the wheel must shrink the view box, so pan and zoom keep working on the drawn mesh.
  it('zooms the view with the mouse wheel', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    const svg = await loadCell();
    const before = Number(svg.getAttribute('viewBox')?.split(' ')[2]);

    fireEvent.wheel(svg, { deltaY: -100 });

    expect(Number(svg.getAttribute('viewBox')?.split(' ')[2])).toBeLessThan(before);
  });

  // Detects: an audit finding must tint its triangle and, when clicked, open the navmesh it names with that triangle selected.
  it('runs the audit, tints findings and jumps to a finding in another navmesh', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();

    fireEvent.click(screen.getByRole('button', { name: 'Audit' }));
    expect(await screen.findByTestId('audit-result')).toBeTruthy();
    expect(bridge.audit).toHaveBeenCalledWith('000800:Base.esm', 0, 2000);
    expect(screen.getByText(/1 open seam edges, 1 islands/)).toBeTruthy();
    expect(screen.getByTestId('tri-0').getAttribute('class')).toContain('navmesh-tri-problem');

    fireEvent.click(screen.getByText(/000802:Base.esm triangle 1: island of 1 triangle/));
    await waitFor(() => expect(bridge.vertices).toHaveBeenLastCalledWith('000802:Base.esm', 0, 2000));
    await waitFor(() => expect(screen.getByTestId('tri-1').getAttribute('class')).toContain('navmesh-tri-island'));
    expect(screen.getByTestId('tri-1').getAttribute('class')).toContain('navmesh-tri-selected');
  });

  // Detects: an audit scope typed by the user must be sent instead of the cell, so a whole worldspace can be audited from the cell view.
  it('audits the typed worldspace instead of the cell', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();
    fireEvent.change(screen.getByPlaceholderText(/worldspace or cell/i), { target: { value: 'Commonwealth' } });

    fireEvent.click(screen.getByRole('button', { name: 'Audit' }));

    await waitFor(() => expect(bridge.audit).toHaveBeenCalledWith('Commonwealth', 0, 2000));
  });

  // Detects: loading a second cell must retarget the audit to that cell, not keep auditing the first cell loaded.
  it('audits the cell that is loaded now when no scope was typed', async () => {
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();
    fireEvent.change(screen.getByPlaceholderText(/cell formkey or editorid/i), { target: { value: '000900:Base.esm' } });
    fireEvent.click(screen.getByRole('button', { name: 'Load' }));
    await waitFor(() => expect(bridge.info).toHaveBeenLastCalledWith('000900:Base.esm'));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Load' }) as HTMLButtonElement).disabled).toBe(false));

    fireEvent.click(screen.getByRole('button', { name: 'Audit' }));

    await waitFor(() => expect(bridge.audit).toHaveBeenCalledWith('000900:Base.esm', 0, 2000));
  });

  // Detects: an audit finishing while a mesh read is still in flight must not re-enable Load, which would allow a second overlapping read.
  it('keeps Load disabled until the mesh read ends even if the audit ends first', async () => {
    let finishVertices: (value: string) => void = () => {};
    let finishAudit: (value: string) => void = () => {};
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();
    bridge.audit.mockReturnValueOnce(new Promise<string>(resolve => { finishAudit = resolve; }));
    fireEvent.click(screen.getByRole('button', { name: 'Audit' }));
    await waitFor(() => expect(bridge.audit).toHaveBeenCalledTimes(1));
    bridge.vertices.mockReturnValueOnce(new Promise<string>(resolve => { finishVertices = resolve; }));
    fireEvent.change(screen.getByRole('combobox', { name: 'Navmesh' }), { target: { value: '000802:Base.esm' } });
    await waitFor(() => expect(bridge.vertices).toHaveBeenCalledTimes(2));

    finishAudit(JSON.stringify(audit));
    expect(await screen.findByTestId('audit-result')).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Load' }) as HTMLButtonElement).disabled).toBe(true);

    finishVertices(page([
      { index: 0, x: 0, y: 0, z: 0 }, { index: 1, x: 100, y: 0, z: 0 },
      { index: 2, x: 0, y: 200, z: 0 }, { index: 3, x: 100, y: 200, z: 0 },
    ]));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Load' }) as HTMLButtonElement).disabled).toBe(false));
  });

  it('ignores Enter in either field while a cell load is in flight', async () => {
    let finishInfo: (value: string) => void = () => {};
    bridge.info.mockReturnValueOnce(new Promise<string>(resolve => { finishInfo = resolve; }));
    render(<NavmeshPanel onClose={() => {}} />);
    const cellInput = screen.getByPlaceholderText(/cell formkey or editorid/i);
    const scopeInput = screen.getByPlaceholderText(/worldspace or cell/i);
    fireEvent.change(cellInput, { target: { value: '000800:Base.esm' } });
    fireEvent.change(scopeInput, { target: { value: 'Commonwealth' } });
    fireEvent.keyDown(cellInput, { key: 'Enter' });
    await waitFor(() => expect(bridge.info).toHaveBeenCalledTimes(1));

    fireEvent.change(cellInput, { target: { value: '000900:Base.esm' } });
    fireEvent.keyDown(cellInput, { key: 'Enter' });
    fireEvent.keyDown(scopeInput, { key: 'Enter' });
    expect(bridge.info).toHaveBeenCalledTimes(1);
    expect(bridge.audit).not.toHaveBeenCalled();

    finishInfo(JSON.stringify(info));
    await screen.findByTestId('navmesh-svg');
    expect(bridge.info).toHaveBeenCalledWith('000800:Base.esm');
    expect(bridge.audit).not.toHaveBeenCalled();
  });

  it('ignores Enter in either field while an audit is in flight', async () => {
    let finishAudit: (value: string) => void = () => {};
    render(<NavmeshPanel onClose={() => {}} />);
    await loadCell();
    bridge.audit.mockReturnValueOnce(new Promise<string>(resolve => { finishAudit = resolve; }));
    const scopeInput = screen.getByPlaceholderText(/worldspace or cell/i);
    fireEvent.keyDown(scopeInput, { key: 'Enter' });
    await waitFor(() => expect(bridge.audit).toHaveBeenCalledTimes(1));

    fireEvent.keyDown(scopeInput, { key: 'Enter' });
    const cellInput = screen.getByPlaceholderText(/cell formkey or editorid/i);
    fireEvent.change(cellInput, { target: { value: '000900:Base.esm' } });
    fireEvent.keyDown(cellInput, { key: 'Enter' });
    expect(bridge.audit).toHaveBeenCalledTimes(1);
    expect(bridge.info).toHaveBeenCalledTimes(1);

    finishAudit(JSON.stringify(audit));
    expect(await screen.findByTestId('audit-result')).toBeTruthy();
    expect(screen.getByTestId('tri-0').getAttribute('class')).toContain('navmesh-tri-problem');
  });

  // Detects: a failed read must show the backend message and draw nothing, not leave a stale or blank mesh.
  it('shows the error when the cell cannot be read', async () => {
    bridge.info.mockResolvedValue(JSON.stringify({ error: 'Cell not found: Nowhere' }));
    render(<NavmeshPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/cell formkey or editorid/i), { target: { value: 'Nowhere' } });
    fireEvent.click(screen.getByRole('button', { name: 'Load' }));

    expect(await screen.findByText(/Could not read cell: Cell not found: Nowhere/)).toBeTruthy();
    expect(screen.queryByTestId('navmesh-svg')).toBeNull();
  });

  // Detects: a cell with no navmesh must say so instead of showing the load prompt forever.
  it('says when the cell has no navmesh', async () => {
    bridge.info.mockResolvedValue(JSON.stringify({ cellFormKey: '000800:Base.esm', navmeshes: [] }));
    render(<NavmeshPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/cell formkey or editorid/i), { target: { value: '000800:Base.esm' } });
    fireEvent.click(screen.getByRole('button', { name: 'Load' }));

    expect(await screen.findByText('This cell has no navmesh.')).toBeTruthy();
  });

  // Detects: without the desktop bridge the panel must warn and keep Load disabled instead of throwing.
  it('warns and disables Load when the cell bridge is missing', () => {
    bridge.enabled = false;
    render(<NavmeshPanel onClose={() => {}} />);
    expect(screen.getByText(/Cell bridge not available/)).toBeTruthy();
    expect((screen.getByRole('button', { name: 'Load' }) as HTMLButtonElement).disabled).toBe(true);
  });

  // Detects: before any cell is loaded the panel must say how to start instead of showing a blank stage.
  it('asks for a cell before anything is loaded', () => {
    render(<NavmeshPanel onClose={() => {}} />);
    expect(screen.getByText('Load a cell to draw its navmesh.')).toBeTruthy();
    expect(bridge.info).not.toHaveBeenCalled();
  });
});
