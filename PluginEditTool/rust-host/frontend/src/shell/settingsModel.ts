import type { DetectedToolLocations } from '../core/backend';

export interface Settings {
  AiProvider: string;
  hasAnthropicApiKey: boolean;
  Model: string;
  hasGeminiApiKey: boolean;
  GeminiModel: string;
  ClaudeCodePath: string;
  OpenCodePath?: string;
  OpenCodeModel?: string;
  OllamaUrl: string;
  OllamaModel: string;
  OutputFolder: string;
  Fallout4Path?: string;
  DataFolder: string;
  Mo2InstancePath?: string;
  NewPluginFolder?: string;
  PrevisOutputFolder?: string;
  CkWikiPath: string;
  PapyrusCompilerPath: string;
  PapyrusBaseImports: string;
  FfmpegPath: string;
  XwmaEncodePath: string;
  PronunciationDictionaryPath: string;
  Archive2Path: string;
  ImageUpscalerPath: string;
  ReadLargePluginsIntoMemory?: boolean;
  AutoCheckUpdates?: boolean;
  UpdateRepository?: string;
}

export type PathKey = 'Fallout4Path' | 'DataFolder' | 'Mo2InstancePath' | 'NewPluginFolder' | 'PrevisOutputFolder' |
  'CkWikiPath' | 'FfmpegPath' | 'XwmaEncodePath' | 'PronunciationDictionaryPath' | 'PapyrusCompilerPath' | 'Archive2Path' | 'ImageUpscalerPath';

export const LOCATION_KEY: Record<PathKey, keyof DetectedToolLocations> = {
  Fallout4Path: 'fallout4Path',
  DataFolder: 'dataFolder',
  Mo2InstancePath: 'mo2Instance',
  NewPluginFolder: 'newPluginFolder',
  PrevisOutputFolder: 'previsOutputFolder',
  CkWikiPath: 'ckWikiPath',
  FfmpegPath: 'ffmpegPath',
  XwmaEncodePath: 'xwmaEncodePath',
  PronunciationDictionaryPath: 'pronunciationDictionaryPath',
  PapyrusCompilerPath: 'papyrusCompilerPath',
  Archive2Path: 'archive2Path',
  ImageUpscalerPath: 'imageUpscalerPath',
};

export const host = () => window.chrome?.webview?.hostObjects?.settings;

export async function detectLocations(): Promise<DetectedToolLocations | null> {
  const h = host();
  if (!h?.DetectToolLocations) return null;
  try { return JSON.parse(await h.DetectToolLocations()) as DetectedToolLocations; }
  catch { return null; }
}

export type SetSetting = (k: keyof Settings, v: string) => void;

export const SECTIONS = [
  { id: 'language', title: 'Language' },
  { id: 'ai', title: 'AI Provider' },
  { id: 'game', title: 'Game & Mod Organizer' },
  { id: 'output', title: 'Output Folders' },
  { id: 'tools', title: 'External Tools' },
  { id: 'papyrus', title: 'Papyrus & Scripting' },
  { id: 'updates', title: 'Updates' },
];

export const jumpToSection = (id: string) =>
  document.getElementById(`settings-${id}`)?.scrollIntoView?.({ behavior: 'smooth', block: 'start' });
