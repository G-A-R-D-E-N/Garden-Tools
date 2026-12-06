import type { AppInterop } from './hosts/appInterop';
import type { ArchiveHost } from './hosts/archive';
import type { AudioHost } from './hosts/audio';
import type { CellHost } from './hosts/cell';
import type { DebugChecksHost, DebugToolsHost } from './hosts/debug';
import type { GraphHost } from './hosts/graph';
import type { HkxHost } from './hosts/hkx';
import type { LodHost } from './hosts/lod';
import type { MastersHost } from './hosts/masters';
import type { MaterialHost } from './hosts/material';
import type { NifHost } from './hosts/nif';
import type { PapyrusHost } from './hosts/papyrus';
import type { Backend } from './hosts/pluginBackend';
import type { PrevisHost } from './hosts/previs';
import type { SettingsHost } from './hosts/settings';
import type { StringsHost } from './hosts/strings';
import type { SwfHost } from './hosts/swf';

export * from './hosts/records';
export type * from './hosts/conflicts';
export type * from './hosts/pluginBackend';
export type * from './hosts/appInterop';
export type * from './hosts/nif';
export type * from './hosts/hkx';
export type * from './hosts/masters';
export type * from './hosts/strings';
export type * from './hosts/archive';
export type * from './hosts/material';
export type * from './hosts/audio';
export type * from './hosts/settings';
export type * from './hosts/graph';
export type * from './hosts/lod';
export type * from './hosts/debug';
export type * from './hosts/cell';
export type * from './hosts/papyrus';
export type * from './hosts/previs';
export type * from './hosts/swf';

declare global {
  interface Window {
    chrome?: {
      webview?: {
        hostObjects?: {
          backend?: Backend;
          appInterop?: AppInterop;
          settings?: SettingsHost;
          papyrus?: PapyrusHost;
          nif?: NifHost;
          hkx?: HkxHost;
          material?: MaterialHost;
          masters?: MastersHost;
          archive?: ArchiveHost;
          audio?: AudioHost;
          cell?: CellHost;
          graph?: GraphHost;
          previs?: PrevisHost;
          strings?: StringsHost;
          swf?: SwfHost;
          lod?: LodHost;
          debugChecks?: DebugChecksHost;
          debugTools?: DebugToolsHost;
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

export const getNif = (): NifHost | undefined =>
  window.chrome?.webview?.hostObjects?.nif;

export const getHkx = (): HkxHost | undefined =>
  window.chrome?.webview?.hostObjects?.hkx;

export const getMaterial = (): MaterialHost | undefined =>
  window.chrome?.webview?.hostObjects?.material;

export const getMasters = (): MastersHost | undefined =>
  window.chrome?.webview?.hostObjects?.masters;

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

export const getPrevis = (): PrevisHost | undefined =>
  window.chrome?.webview?.hostObjects?.previs;

export const getSwf = (): SwfHost | undefined =>
  window.chrome?.webview?.hostObjects?.swf;
