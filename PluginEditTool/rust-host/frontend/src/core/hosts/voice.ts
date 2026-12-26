export interface EffectParamSpec { key: string; label: string; min: number; max: number; default: number }
export interface EffectSpec { type: string; label: string; params: EffectParamSpec[] }
export interface EffectPreset { name: string; effects: Partial<ChainStep>[] }
export interface ChainStep {
  id?: string;
  type: string;
  enabled: boolean;
  params: Record<string, number>;
  plugin?: string;
  classId?: string;
  name?: string;
}

export interface Vst3List { folders: string[]; plugins: { name: string; path: string }[] }
export interface Vst3Param {
  id: string;
  title: string;
  units: string;
  default: number;
  steps: number;
  defaultText: string;
  minText: string;
  maxText: string;
  options: string[];
}
export interface Vst3Plugin {
  plugin: string;
  classId: string;
  name: string;
  vendor: string;
  classes: { classId: string; name: string }[];
  params: Vst3Param[];
  truncated: boolean;
}

export interface SoundPreview { dataUrl: string; seconds: number; sampleRate: number; channels: number }
export interface WrittenFiles { ok: boolean; files: { path: string; bytes: number }[] }
export interface AudioFileList {
  files: { path: string; relative: string; canonicalPath?: string }[];
  truncated: boolean;
  resolvedOutDir?: string;
}

export interface VoiceQuery { plugin: string; voiceType: string; search: string; offset: number; limit: number }
export interface VoiceRow {
  path: string;
  plugin: string;
  voiceType: string;
  language: string;
  formId: string | null;
  response: number | null;
  size: number;
  archive: boolean;
  text?: string | null;
}
export interface VoiceFacet { name: string; count: number }
export interface VoiceListing {
  total: number;
  offset: number;
  rows: VoiceRow[];
  plugins: VoiceFacet[];
  voiceTypes: VoiceFacet[];
  namelessArchives: number;
  subtitles?: 'loaded' | 'selectPlugin' | 'noEnvironment' | 'notLoaded';
}

export interface VoiceHost {
  EffectCatalog(): Promise<{ effects: EffectSpec[]; presets?: EffectPreset[] }>;
  Vst3Scan(): Promise<Vst3List>;
  Vst3Describe(plugin: string, classId: string): Promise<Vst3Plugin>;
  MonitorBlock(pcmBase64: string, sampleRate: number, chain: string, restart: boolean): Promise<{ pcmBase64: string }>;
  ListAudioFiles(folder: string, outDir?: string): Promise<AudioFileList>;
  ProcessSound(source: string, chain: string): Promise<SoundPreview>;
  ProcessFile(source: string, chain: string, output: string, overwrite: boolean): Promise<{ ok: boolean; outputPath: string; lipPath: string | null }>;
  SavePreset(path: string, chain: string, overwrite: boolean): Promise<{ ok: boolean; outputPath: string }>;
  LoadPreset(path: string): Promise<{ effects: Partial<ChainStep>[] }>;
  SaveRecording(pcmBase64: string, sampleRate: number, channels: number, output: string, overwrite: boolean): Promise<{ ok: boolean; outputPath: string; seconds: number }>;
  GestureLip(wav: string, text: string, output: string, female: boolean, overwrite: boolean): Promise<{ ok: boolean; outputPath: string; frameCount: number }>;
  GunFire(source: string, params: string, outDir: string, overwrite: boolean): Promise<WrittenFiles>;
  Laser(source: string, params: string, outDir: string, overwrite: boolean): Promise<WrittenFiles>;
  ListVoiceFiles(query: VoiceQuery): Promise<VoiceListing>;
  PreviewVoiceFile(virtualPath: string): Promise<SoundPreview>;
  ExtractVoiceFile(virtualPath: string, outDir: string, format: 'wav' | 'original', overwrite: boolean): Promise<{ ok: boolean; outputPath: string }>;
}
