import type { AppInterop } from '../hosts/appInterop';
import type { AssistantHost } from '../hosts/assistant';
import type { ArchiveHost } from '../hosts/archive';
import type { CreationsHost } from '../hosts/creations';
import type { DataFilesHost } from '../hosts/dataFiles';
import type { FomodHost } from '../hosts/fomod';
import type { MastersHost } from '../hosts/masters';
import type { ModProjectHost } from '../hosts/modProject';
import type { ModsHost } from '../hosts/mods';
import type { PapyrusHost } from '../hosts/papyrus';
import type { PapyrusLogHost } from '../hosts/papyrusLog';
import type { PatcherIniHost } from '../hosts/patcherIni';
import type { PluginHost } from '../hosts/plugin';
import type { PluginInnrHost } from '../hosts/pluginInnr';
import type { Backend } from '../hosts/pluginBackend';
import type { RecordsHost } from '../hosts/recordFlags';
import type { ScriptHost } from '../hosts/script';
import type { StringsHost } from '../hosts/strings';

export interface PluginHostObjects {
  backend?: Backend;
  appInterop?: AppInterop;
  papyrus?: PapyrusHost;
  papyrusLog?: PapyrusLogHost;
  patcherini?: PatcherIniHost;
  plugin?: PluginHost & PluginInnrHost;
  records?: RecordsHost;
  masters?: MastersHost;
  mods?: ModsHost;
  strings?: StringsHost;
  archive?: ArchiveHost;
  fomod?: FomodHost;
  modProject?: ModProjectHost;
  dataFiles?: DataFilesHost;
  script?: ScriptHost;
  assistant?: AssistantHost;
  creations?: CreationsHost;
  workspace?: { ListDirtyPlugins(): Promise<unknown> };
}

export const getBackend = (): Backend | undefined =>
  window.chrome?.webview?.hostObjects?.backend;

export const getAppInterop = (): AppInterop | undefined =>
  window.chrome?.webview?.hostObjects?.appInterop;

export const getPapyrus = (): PapyrusHost | undefined =>
  window.chrome?.webview?.hostObjects?.papyrus;

export const getPatcherIni = (): PatcherIniHost | undefined =>
  window.chrome?.webview?.hostObjects?.patcherini;

export const getMasters = (): MastersHost | undefined =>
  window.chrome?.webview?.hostObjects?.masters;

export const getMods = (): ModsHost | undefined =>
  window.chrome?.webview?.hostObjects?.mods;

export const getPluginInnr = (): PluginInnrHost | undefined =>
  window.chrome?.webview?.hostObjects?.plugin;

export const getRecords = (): RecordsHost | undefined =>
  window.chrome?.webview?.hostObjects?.records;

export const getPluginOps = (): PluginHost | undefined =>
  window.chrome?.webview?.hostObjects?.plugin;

export const getArchive = (): ArchiveHost | undefined =>
  window.chrome?.webview?.hostObjects?.archive;

export const getStrings = (): StringsHost | undefined =>
  window.chrome?.webview?.hostObjects?.strings;

export const getPapyrusLog = (): PapyrusLogHost | undefined =>
  window.chrome?.webview?.hostObjects?.papyrusLog;

export const getDataFiles = (): DataFilesHost | undefined =>
  window.chrome?.webview?.hostObjects?.dataFiles;

export const getFomod = (): FomodHost | undefined =>
  window.chrome?.webview?.hostObjects?.fomod;

export const getModProject = (): ModProjectHost | undefined =>
  window.chrome?.webview?.hostObjects?.modProject;

export const getScript = (): ScriptHost | undefined =>
  window.chrome?.webview?.hostObjects?.script;

export const getAssistant = (): AssistantHost | undefined =>
  window.chrome?.webview?.hostObjects?.assistant;

export const getCreations = (): CreationsHost | undefined =>
  window.chrome?.webview?.hostObjects?.creations;
