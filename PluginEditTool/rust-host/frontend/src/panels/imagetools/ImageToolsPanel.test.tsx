import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import ImageToolsPanel from './ImageToolsPanel';
import { strokeSegment } from './paletteModel';

const paletteResult = {
  width: 200,
  height: 100,
  zones: [{ id: 0, colour: '#102030', display: '#e6194b', pixels: 20000, first_index: 4, last_index: 251 }],
  variants: [{ name: 'Original', scale: 0.5 }],
  remap_format: 'BC1',
  gradient_format: 'RGBA8',
  previews: { source: 'data:,', zones: 'data:,', variants: ['data:,'] },
};

function mountHost() {
  const host = {
    Process: vi.fn().mockResolvedValue({
      source_width: 1024, source_height: 1024, source_format: 'BC7', width: 512, height: 512, format: 'BC3',
      mips: 10, skipped: false, warnings: [], outputPath: 'C:\\out.dds', bytes: 100,
    }),
    BatchResize: vi.fn(),
    ColourReport: vi.fn(),
    Palette: vi.fn().mockResolvedValue(paletteResult),
    Upscale: vi.fn().mockResolvedValue({ files: 2, written: 1, skipped: 1, failed: [] }),
    ListArchiveImages: vi.fn().mockResolvedValue({ entries: ['Textures\\armor_d.dds'], truncated: false }),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { imageTools: host, archive: {} } } } });
  render(<ImageToolsPanel onClose={() => {}} />);
  return host;
}

const panel = (name: string) => within(screen.getByRole('tabpanel', { name }));
const type = (element: HTMLElement, value: string) => fireEvent.change(element, { target: { value } });

afterEach(() => {
  cleanup();
  localStorage.clear();
  vi.restoreAllMocks();
  Reflect.deleteProperty(window, 'chrome');
});

describe('ImageToolsPanel', () => {
  // Must catch: a longest-side resize also sending the width box, or an impossible colour count reaching the host.
  it('sends one size rule and blocks an out-of-range colour count', async () => {
    const host = mountHost();
    const tab = panel('Resize and convert');
    type(tab.getByLabelText('Source image'), 'C:\\in.dds');
    type(tab.getByLabelText('Output image'), 'C:\\out.dds');
    type(tab.getByLabelText('or width'), '128');
    type(tab.getByLabelText('Longest side'), '512');

    type(tab.getByLabelText('Colours'), '1');
    expect((tab.getByRole('button', { name: 'Convert' }) as HTMLButtonElement).disabled).toBe(true);

    type(tab.getByLabelText('Colours'), '16');
    fireEvent.click(tab.getByRole('button', { name: 'Convert' }));
    await tab.findByText('Written to C:\\out.dds');
    expect(host.Process).toHaveBeenCalledWith({
      input: 'C:\\in.dds', output: 'C:\\out.dds', overwrite: false, max_side: 512,
      filter: 'lanczos', format: 'auto', mips: true, no_upscale: false, colours: 16,
    });
  });

  // Must catch: painted zones using pixel coordinates, or Undo leaving the stroke in the next request.
  it('paints a zone in normalised coordinates and undoes it', async () => {
    vi.spyOn(HTMLImageElement.prototype, 'getBoundingClientRect').mockReturnValue(
      { left: 0, top: 0, width: 200, height: 100, right: 200, bottom: 100, x: 0, y: 0, toJSON: () => ({}) },
    );
    const host = mountHost();
    fireEvent.click(screen.getByRole('tab', { name: 'Palette generator' }));
    const tab = panel('Palette generator');
    type(tab.getByLabelText('Source texture'), 'C:\\armor_d.dds');
    fireEvent.click(tab.getByRole('button', { name: 'Preview' }));

    const zones = await tab.findByAltText('Zones');
    fireEvent.mouseDown(zones, { button: 0, clientX: 100, clientY: 25 });
    fireEvent.mouseUp(zones);
    await waitFor(() => expect(host.Palette).toHaveBeenCalledTimes(2));
    expect(host.Palette.mock.calls[1][0].edits).toEqual([
      { op: 'brush', zone: 1, radius: 0.04, tolerance: 0.1, x: 0.5, y: 0.25 },
    ]);

    fireEvent.click(tab.getByRole('button', { name: 'Undo' }));
    await waitFor(() => expect(host.Palette).toHaveBeenCalledTimes(3));
    expect(host.Palette.mock.calls[2][0].edits).toEqual([]);
  });

  // Must catch: Save running without both outputs, or saving without asking the host to write.
  it('saves only once both outputs are named', async () => {
    const host = mountHost();
    fireEvent.click(screen.getByRole('tab', { name: 'Palette generator' }));
    const tab = panel('Palette generator');
    type(tab.getByLabelText('Source texture'), 'C:\\armor_d.dds');
    type(tab.getByLabelText('Remap texture output'), 'C:\\armor_remap_d.dds');
    const save = tab.getByRole('button', { name: 'Save textures' }) as HTMLButtonElement;
    expect(save.disabled).toBe(true);

    type(tab.getByLabelText('Palette texture output'), 'C:\\armor_palette.dds');
    fireEvent.click(save);
    await waitFor(() => expect(host.Palette).toHaveBeenCalledTimes(1));
    expect(host.Palette.mock.calls[0][0]).toMatchObject({
      write: true, overwrite: false, output_remap: 'C:\\armor_remap_d.dds', output_gradient: 'C:\\armor_palette.dds',
      gradient_style: 'shaded', remap_format: 'rgba8', gradient_format: 'rgba8',
    });
  });

  // Must catch: an archive source sent as a loose file, or the chosen shading and format not reaching the host.
  it('reads the palette source from an archive with the chosen shading and format', async () => {
    const host = mountHost();
    fireEvent.click(screen.getByRole('tab', { name: 'Palette generator' }));
    const tab = panel('Palette generator');
    type(tab.getByLabelText('Source archive'), 'C:\\Textures.ba2');
    fireEvent.click(tab.getByRole('button', { name: 'List entries' }));
    await tab.findByText('1 image entries');
    expect(host.ListArchiveImages).toHaveBeenCalledWith({ archive: 'C:\\Textures.ba2' });
    type(tab.getByLabelText('Source texture'), 'Textures\\armor_d.dds');
    type(tab.getByLabelText('Shading'), 'banded');
    type(tab.getByLabelText('Remap format'), 'bc7');
    fireEvent.click(tab.getByRole('button', { name: 'Preview' }));
    await waitFor(() => expect(host.Palette).toHaveBeenCalledTimes(1));
    expect(host.Palette.mock.calls[0][0]).toMatchObject({
      archive: 'C:\\Textures.ba2', input: 'Textures\\armor_d.dds', gradient_style: 'banded', remap_format: 'bc7',
    });
  });

  // Must catch: an upscale running with a scale the program cannot take, or losing the folder and scale.
  it('upscales a folder with the entered scale', async () => {
    const host = mountHost();
    fireEvent.click(screen.getByRole('tab', { name: 'Upscale' }));
    const tab = panel('Upscale');
    type(tab.getByLabelText('Image or folder to upscale'), 'C:\\textures');
    type(tab.getByLabelText('Scale'), '64');
    expect((tab.getByRole('button', { name: 'Upscale' }) as HTMLButtonElement).disabled).toBe(true);

    type(tab.getByLabelText('Scale'), '4');
    fireEvent.click(tab.getByRole('button', { name: 'Upscale' }));
    await tab.findByText(/2 images found/);
    expect(host.Upscale).toHaveBeenCalledWith({
      input: 'C:\\textures', output_folder: '', model: '', scale: 4, recurse: true, overwrite: false,
    });
  });

  // Must catch: a drag on a wide texture leaving gaps because the step ignores the aspect ratio.
  it('spaces a drag by the longest side', () => {
    expect(strokeSegment({ x: 0, y: 0 }, { x: 0, y: 1 }, 0.25, 200, 100)).toEqual([{ x: 0, y: 0.5 }, { x: 0, y: 1 }]);
    expect(strokeSegment({ x: 0, y: 0 }, { x: 0.1, y: 0 }, 0.25, 200, 100)).toEqual([]);
  });
});
