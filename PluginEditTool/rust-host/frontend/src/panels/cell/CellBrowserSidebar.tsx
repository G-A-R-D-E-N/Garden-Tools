import type { ComponentProps } from 'react';
import CellBrowserPane from './CellBrowserPane';
import CellSidebarResizer from './CellSidebarResizer';

export interface CellBrowserSidebarProps extends ComponentProps<typeof CellBrowserPane> {
  sidebarWidth: number;
  viewportWidth: number;
  onResize: (width: number) => void;
  onCommitWidth: (width: number) => void;
}

export function CellBrowserSidebar({
  sidebarWidth,
  viewportWidth,
  onResize,
  onCommitWidth,
  ...browserProps
}: CellBrowserSidebarProps) {
  return (
    <>
      <div className="papyrus-form cell-sidebar cell-browser-sidebar">
        <CellBrowserPane {...browserProps} />
      </div>
      <CellSidebarResizer
        width={sidebarWidth}
        viewportWidth={viewportWidth}
        onResize={onResize}
        onCommit={onCommitWidth}
      />
    </>
  );
}
