import { ExternalLink, PanelTopClose, XCircle } from 'lucide-react';
import type { ComponentProps } from 'react';
import HkxViewport from './HkxViewport';

type ViewportProps = ComponentProps<typeof HkxViewport>;

export interface HkxOutputPaneProps {
  error: string;
  popError: string;
  popped: boolean;
  dockBack: () => void;
  popOut: () => void;
  modelBones: ViewportProps['bones'];
  ragdollScene: ViewportProps['ragdoll'];
  body: ViewportProps['body'];
  reference: ViewportProps['reference'];
  motion: ViewportProps['motion'];
  viewportFrameKey: ViewportProps['frameKey'];
  unavailable: boolean;
}

export function HkxOutputPane({
  error,
  popError,
  popped,
  dockBack,
  popOut,
  modelBones,
  ragdollScene,
  body,
  reference,
  motion,
  viewportFrameKey,
  unavailable,
}: HkxOutputPaneProps) {
  return (
    <div className="papyrus-output hkx-output">
      {error && (
        <div className="papyrus-banner error">
          <XCircle size={15} />
          <span className="papyrus-banner-text">{error}</span>
        </div>
      )}
      {popError && (
        <div className="papyrus-banner error">
          <XCircle size={15} />
          <span className="papyrus-banner-text">{popError}</span>
        </div>
      )}
      {popped ? (
        <div className="nif-view-empty">
          <span>The animation viewport is open in its own window.</span>
          <button className="papyrus-copy" onClick={dockBack}><PanelTopClose size={13} /> Dock back</button>
        </div>
      ) : (
        <div className="cell-view-stage">
          {modelBones || ragdollScene?.bodies.length
            ? <HkxViewport bones={modelBones} ragdoll={ragdollScene} body={body} reference={reference} motion={motion}
                frameKey={viewportFrameKey} />
            : <div className="nif-view-empty">{unavailable ? 'HKX bridge unavailable.' : 'Click Open HKX File… to auto-fill and preview, or pick a skeleton and animation.'}</div>}
          <button className="papyrus-copy cell-popout-btn" onClick={popOut} title="Open the 3D animation viewport in its own window">
            <ExternalLink size={13} /> Pop out
          </button>
        </div>
      )}
    </div>
  );
}
