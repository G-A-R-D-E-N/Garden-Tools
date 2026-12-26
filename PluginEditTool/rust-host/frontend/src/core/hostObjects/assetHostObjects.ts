import type { AudioHost } from '../hosts/audio';
import type { VoiceHost } from '../hosts/voice';
import type { CellHost } from '../hosts/cell';
import type { DebugChecksHost, DebugToolsHost } from '../hosts/debug';
import type { DiagnosticsHost } from '../hosts/diagnostics';
import type { GraphHost } from '../hosts/graph';
import type { HkxHost } from '../hosts/hkx';
import type { ImageToolsHost } from '../hosts/imageTools';
import type { LodHost } from '../hosts/lod';
import type { MaterialHost } from '../hosts/material';
import type { NifHost } from '../hosts/nif';
import type { PrevisHost } from '../hosts/previs';
import type { SaveHost } from '../hosts/save';
import type { SettingsHost, UpdaterHost } from '../hosts/settings';
import type { SwfHost } from '../hosts/swf';
import type { AssetPipelineHost } from '../hosts/assetPipeline';

export interface AssetHostObjects {
  settings?: SettingsHost;
  nif?: NifHost;
  hkx?: HkxHost;
  material?: MaterialHost;
  imageTools?: ImageToolsHost;
  audio?: AudioHost;
  voice?: VoiceHost;
  cell?: CellHost;
  graph?: GraphHost;
  lod?: LodHost;
  assetPipeline?: AssetPipelineHost;
  diagnostics?: DiagnosticsHost;
  previs?: PrevisHost;
  swf?: SwfHost;
  save?: SaveHost;
  debugChecks?: DebugChecksHost;
  debugTools?: DebugToolsHost;
  updater?: UpdaterHost;
}

export const getNif = (): NifHost | undefined =>
  window.chrome?.webview?.hostObjects?.nif;

export const getHkx = (): HkxHost | undefined =>
  window.chrome?.webview?.hostObjects?.hkx;

export const getMaterial = (): MaterialHost | undefined =>
  window.chrome?.webview?.hostObjects?.material;

export const getImageTools = (): ImageToolsHost | undefined =>
  window.chrome?.webview?.hostObjects?.imageTools;

export const getAudio = (): AudioHost | undefined =>
  window.chrome?.webview?.hostObjects?.audio;

export const getVoice = (): VoiceHost | undefined =>
  window.chrome?.webview?.hostObjects?.voice;

export const getCell = (): CellHost | undefined =>
  window.chrome?.webview?.hostObjects?.cell;

export const getGraph = (): GraphHost | undefined =>
  window.chrome?.webview?.hostObjects?.graph;

export const getLod = (): LodHost | undefined =>
  window.chrome?.webview?.hostObjects?.lod;

export const getDebugChecks = (): DebugChecksHost | undefined =>
  window.chrome?.webview?.hostObjects?.debugChecks;

export const getDebugTools = (): DebugToolsHost | undefined =>
  window.chrome?.webview?.hostObjects?.debugTools;

export const getAssetPipeline = (): AssetPipelineHost | undefined =>
  window.chrome?.webview?.hostObjects?.assetPipeline;

export const getDiagnostics = (): DiagnosticsHost | undefined =>
  window.chrome?.webview?.hostObjects?.diagnostics;

export const getPrevis = (): PrevisHost | undefined =>
  window.chrome?.webview?.hostObjects?.previs;

export const getSwf = (): SwfHost | undefined =>
  window.chrome?.webview?.hostObjects?.swf;

export const getSave = (): SaveHost | undefined =>
  window.chrome?.webview?.hostObjects?.save;

export const getUpdater = (): UpdaterHost | undefined =>
  window.chrome?.webview?.hostObjects?.updater;
