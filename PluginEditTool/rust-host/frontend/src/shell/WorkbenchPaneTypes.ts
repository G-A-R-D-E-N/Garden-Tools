import type { ReactNode } from 'react';
import type { NifOpenRequest } from '../panels/nif/NifPanel';
import type { ArchiveOpenRequest } from '../panels/archive/ArchivePanel';
import type { HkxClipOpenRequest } from '../panels/hkx/HkxPanel';
import type { McpLiveMsg, RecordsWorkspaceProps } from './RecordsWorkspace';
import type { TopMenuItemId, WorkbenchTabId } from './shellNav';

export interface WorkbenchPaneProps {
  id: WorkbenchTabId;
  recordsProps: RecordsWorkspaceProps;
  envLoads: number;
  debugChecksOn: boolean;
  openTabs: WorkbenchTabId[];
  mcpFeed: McpLiveMsg[];
  mcpActive: boolean;
  nifRequest: NifOpenRequest | null;
  clearNifRequest: () => void;
  setNifRequest: (req: NifOpenRequest | null) => void;
  archiveRequest: ArchiveOpenRequest | null;
  clearArchiveRequest: () => void;
  setArchiveRequest: (req: ArchiveOpenRequest | null) => void;
  clipRequest: HkxClipOpenRequest | null;
  clearClipRequest: () => void;
  lessonRequest: { id: string; n: number } | null;
  onStartShowMe: (targetId: string) => void;
  onOpenByFormKey: (formKey: string, plugin: string) => Promise<unknown>;
  onSelectMenu: (id: TopMenuItemId) => void;
  onCloseTab: (id: WorkbenchTabId) => void;
}

export type PaneRenderer = (p: WorkbenchPaneProps) => ReactNode;
