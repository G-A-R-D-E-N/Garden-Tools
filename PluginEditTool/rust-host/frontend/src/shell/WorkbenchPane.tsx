import { ASSET_PANE_RENDERERS } from './WorkbenchAssetPanes';
import { RECORD_PANE_RENDERERS } from './WorkbenchRecordPanes';
import { TOOL_PANE_RENDERERS } from './WorkbenchToolPanes';
import type { PaneRenderer, WorkbenchPaneProps } from './WorkbenchPaneTypes';
import type { WorkbenchTabId } from './shellNav';

export type { WorkbenchPaneProps };

const PANE_RENDERERS: Record<WorkbenchTabId, PaneRenderer> = {
  ...ASSET_PANE_RENDERERS,
  ...RECORD_PANE_RENDERERS,
  ...TOOL_PANE_RENDERERS,
};

export default function WorkbenchPane(props: WorkbenchPaneProps) {
  return PANE_RENDERERS[props.id](props);
}
