export type ImageFilter = 'nearest' | 'box' | 'bilinear' | 'lanczos';
export type ImageFormat = 'auto' | 'rgba8' | 'bc1' | 'bc3' | 'bc4' | 'bc5' | 'bc7';
export type GradientStyle = 'shaded' | 'banded' | 'smooth';

export interface ImageConvertOptions {
  no_upscale?: boolean;
  filter?: ImageFilter;
  format?: ImageFormat;
  mips?: boolean;
  colours?: number;
}

export interface ImageProcessRequest extends ImageConvertOptions {
  input: string;
  archive?: string;
  output: string;
  overwrite?: boolean;
  max_side?: number;
  width?: number;
  height?: number;
}

export interface ImageProcessResult {
  source_width: number;
  source_height: number;
  source_format: string;
  width: number;
  height: number;
  format?: string;
  mips?: number;
  skipped: boolean;
  warnings: string[];
  colours_before?: number;
  colours_after?: number;
  outputPath?: string;
  bytes?: number;
}

export interface ImageBatchRequest extends ImageConvertOptions {
  folder: string;
  archive?: string;
  output_folder?: string;
  sizes: number[];
  ignore?: string[];
  recurse?: boolean;
  per_size_folders?: boolean;
  overwrite?: boolean;
}

export interface ImageBatchResult {
  files: number;
  written: number;
  skipped: number;
  failed: { input: string; error: string }[];
}

export interface ImageColourRequest {
  path: string;
  archive?: string;
  recurse?: boolean;
  top?: number;
}

export interface ImageColourReport {
  files: number;
  failed: { path: string; error: string }[];
  pixels: number;
  unique_colours: number;
  transparent_pixels: number;
  translucent_pixels: number;
  average: string;
  top: { colour: string; pixels: number; percent: number }[];
}

export interface PaletteZoneEdit {
  op: 'brush' | 'flood' | 'erase';
  zone: number;
  x: number;
  y: number;
  radius: number;
  tolerance: number;
}

export interface PaletteVariantSpec {
  name: string;
  colours: (string | null)[];
}

export interface PaletteRequest {
  input: string;
  archive?: string;
  write?: boolean;
  output_remap?: string;
  output_gradient?: string;
  overwrite?: boolean;
  manual: boolean;
  zones: number;
  merge: number;
  edits: PaletteZoneEdit[];
  variants: PaletteVariantSpec[];
  gradient_width: number;
  row_height: number;
  gradient_style: GradientStyle;
  remap_format: ImageFormat;
  gradient_format: ImageFormat;
  preview_size: number;
}

export interface PaletteZone {
  id: number;
  colour: string;
  display: string;
  pixels: number;
  first_index: number;
  last_index: number;
}

export interface PaletteResult {
  width: number;
  height: number;
  zones: PaletteZone[];
  variants: { name: string; scale: number }[];
  remap_format: string;
  gradient_format: string;
  previews?: { source: string; zones: string; variants: string[] };
  remapPath?: string;
  gradientPath?: string;
}

export interface ImageUpscaleRequest {
  input: string;
  archive?: string;
  output_folder?: string;
  model?: string;
  scale: number;
  recurse?: boolean;
  overwrite?: boolean;
}

export interface ImageArchiveList {
  entries: string[];
  truncated: boolean;
}

export interface ImageToolsHost {
  Process(request: ImageProcessRequest): Promise<ImageProcessResult>;
  BatchResize(request: ImageBatchRequest): Promise<ImageBatchResult>;
  ColourReport(request: ImageColourRequest): Promise<ImageColourReport>;
  Palette(request: PaletteRequest): Promise<PaletteResult>;
  Upscale(request: ImageUpscaleRequest): Promise<ImageBatchResult>;
  ListArchiveImages(request: { archive: string }): Promise<ImageArchiveList>;
}
