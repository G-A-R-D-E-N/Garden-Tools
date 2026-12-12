import type { AppInterop } from './hosts/appInterop';
import type { AssistantHost } from './hosts/assistant';
import type { ArchiveHost } from './hosts/archive';
import type { AudioHost } from './hosts/audio';
import type { FomodHost } from './hosts/fomod';
import type { CellHost } from './hosts/cell';
import type { DebugChecksHost, DebugToolsHost } from './hosts/debug';
import type { GraphHost } from './hosts/graph';
import type { HkxHost } from './hosts/hkx';
import type { LodHost } from './hosts/lod';
import type { MastersHost } from './hosts/masters';
import type { RecordsHost } from './hosts/recordFlags';
import type { MaterialHost } from './hosts/material';
import type { NifHost } from './hosts/nif';
import type { PapyrusHost } from './hosts/papyrus';
import type { PluginInnrHost } from './hosts/pluginInnr';
import type { PapyrusLogHost } from './hosts/papyrusLog';
import type { PatcherIniHost } from './hosts/patcherIni';
import type { PluginHost } from './hosts/plugin';
import type { Backend } from './hosts/pluginBackend';
import type { AssetPipelineHost } from './hosts/assetPipeline';
import type { DiagnosticsHost } from './hosts/diagnostics';
import type { PrevisHost } from './hosts/previs';
import type { SaveHost } from './hosts/save';
import type { SettingsHost, UpdaterHost } from './hosts/settings';
import type { ScriptHost } from './hosts/script';
import type { StringsHost } from './hosts/strings';
import type { SwfHost } from './hosts/swf';
import type { DataFilesHost } from './hosts/dataFiles';

export * from './hosts/records';
export type * from './hosts/conflicts';
export type * from './hosts/plugin';
export type * from './hosts/pluginBackend';
export type * from './hosts/appInterop';
export type * from './hosts/nif';
export type * from './hosts/hkx';
export type * from './hosts/masters';
export type * from './hosts/pluginInnr';
export type * from './hosts/recordFlags';
export type * from './hosts/strings';
export type * from './hosts/archive';
export type * from './hosts/material';
export type * from './hosts/audio';
export type * from './hosts/fomod';
export type * from './hosts/settings';
export type * from './hosts/graph';
export type * from './hosts/lod';
export type * from './hosts/debug';
export type * from './hosts/cell';
export type * from './hosts/cellAuthoring';
export type * from './hosts/papyrus';
export type * from './hosts/assetPipeline';
export type * from './hosts/diagnostics';
export type * from './hosts/papyrusLog';
export type * from './hosts/patcherIni';
export type * from './hosts/previs';
export type * from './hosts/save';
export type * from './hosts/swf';
export type * from './hosts/dataFiles';
export type * from './hosts/assistant';

declare global {
  interface Window {
    chrome?: {
      webview?: {
        hostObjects?: {
          backend?: Backend;
          appInterop?: AppInterop;
          settings?: SettingsHost;
          papyrus?: PapyrusHost;
          papyrusLog?: PapyrusLogHost;
          patcherini?: PatcherIniHost;
          nif?: NifHost;
          hkx?: HkxHost;
          material?: MaterialHost;
          masters?: MastersHost;
          plugin?: PluginHost & PluginInnrHost;
          records?: RecordsHost;
          archive?: ArchiveHost;
          audio?: AudioHost;
          fomod?: FomodHost;
          cell?: CellHost;
          graph?: GraphHost;
          assetPipeline?: AssetPipelineHost;
          diagnostics?: DiagnosticsHost;
          previs?: PrevisHost;
          strings?: StringsHost;
          swf?: SwfHost;
          dataFiles?: DataFilesHost;
          lod?: LodHost;
          debugChecks?: DebugChecksHost;
          debugTools?: DebugToolsHost;
          updater?: UpdaterHost;
          save?: SaveHost;
          script?: ScriptHost;
          assistant?: AssistantHost;
        };
        addEventListener(type: string, listener: (event: MessageEvent) => void): void;
        removeEventListener(type: string, listener: (event: MessageEvent) => void): void;
      };
    };
  }
}

export const getBackend = (): Backend | undefined =>
  window.chrome?.webview?.hostObjects?.backend;

export const getAppInterop = (): AppInterop | undefined =>
  window.chrome?.webview?.hostObjects?.appInterop;

export const getPapyrus = (): PapyrusHost | undefined =>
  window.chrome?.webview?.hostObjects?.papyrus;

export const getPatcherIni = (): PatcherIniHost | undefined =>
  window.chrome?.webview?.hostObjects?.patcherini;

export const getNif = (): NifHost | undefined =>
  window.chrome?.webview?.hostObjects?.nif;

export const getHkx = (): HkxHost | undefined =>
  window.chrome?.webview?.hostObjects?.hkx;

export const getMaterial = (): MaterialHost | undefined =>
  window.chrome?.webview?.hostObjects?.material;

export const getMasters = (): MastersHost | undefined =>
  window.chrome?.webview?.hostObjects?.masters;

export const getPluginInnr = (): PluginInnrHost | undefined =>
  window.chrome?.webview?.hostObjects?.plugin;

export const getRecords = (): RecordsHost | undefined =>
  window.chrome?.webview?.hostObjects?.records;

export const getPluginOps = (): PluginHost | undefined =>
  window.chrome?.webview?.hostObjects?.plugin;

export const getArchive = (): ArchiveHost | undefined =>
  window.chrome?.webview?.hostObjects?.archive;

export const getAudio = (): AudioHost | undefined =>
  window.chrome?.webview?.hostObjects?.audio;

export const getCell = (): CellHost | undefined =>
  window.chrome?.webview?.hostObjects?.cell;

export const getStrings = (): StringsHost | undefined =>
  window.chrome?.webview?.hostObjects?.strings;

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
export const getPapyrusLog = (): PapyrusLogHost | undefined =>
  window.chrome?.webview?.hostObjects?.papyrusLog;

export const getPrevis = (): PrevisHost | undefined =>
  window.chrome?.webview?.hostObjects?.previs;

export const getSwf = (): SwfHost | undefined =>
  window.chrome?.webview?.hostObjects?.swf;

export const getDataFiles = (): DataFilesHost | undefined =>
  window.chrome?.webview?.hostObjects?.dataFiles;

export const getUpdater = (): UpdaterHost | undefined =>
  window.chrome?.webview?.hostObjects?.updater;

export const getSave = (): SaveHost | undefined =>
  window.chrome?.webview?.hostObjects?.save;

export const getFomod = (): FomodHost | undefined =>
  window.chrome?.webview?.hostObjects?.fomod;

export const getScript = (): ScriptHost | undefined =>
  window.chrome?.webview?.hostObjects?.script;

export const getAssistant = (): AssistantHost | undefined =>
  window.chrome?.webview?.hostObjects?.assistant;
