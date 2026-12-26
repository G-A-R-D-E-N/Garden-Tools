import { useState } from 'react';
import { Images, X } from 'lucide-react';
import { getArchive, getImageTools } from '../../core/backend';
import { onRustHost } from '../../core/unportedMethods';
import '../papyrus/PapyrusPanel.css';
import '../archive/ArchivePanel.css';
import './ImageToolsPanel.css';
import BatchResizeTab from './BatchResizeTab';
import ColourReportTab from './ColourReportTab';
import PaletteTab from './PaletteTab';
import ResizeTab from './ResizeTab';
import UpscaleTab from './UpscaleTab';

const TABS = [
  { id: 'resize', label: 'Resize and convert', Body: ResizeTab },
  { id: 'batch', label: 'Batch resize', Body: BatchResizeTab },
  { id: 'report', label: 'Colour report', Body: ColourReportTab },
  { id: 'palette', label: 'Palette generator', Body: PaletteTab },
  { id: 'upscale', label: 'Upscale', Body: UpscaleTab },
] as const;

export default function ImageToolsPanel({ onClose }: { onClose: () => void }) {
  const host = getImageTools();
  const files = getArchive();
  const [tab, setTab] = useState<(typeof TABS)[number]['id']>('resize');

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel archive-modal image-tools-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Images size={16} /> Image Tools</span>
          <div className="papyrus-modes" role="tablist">
            {TABS.map(({ id, label }) => (
              <button key={id} role="tab" aria-selected={tab === id} className={`papyrus-mode${tab === id ? ' active' : ''}`}
                onClick={() => setTab(id)}>{label}</button>
            ))}
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!host?.Process && <div className="papyrus-warn">{onRustHost()
          ? 'Image tools are not available in this host yet.'
          : 'Image tools bridge not available -- run the desktop app (not the browser dev server).'}</div>}

        {TABS.map(({ id, label, Body }) => (
          <div key={id} role="tabpanel" aria-label={label} hidden={tab !== id} className={tab === id ? 'image-tools-tab' : undefined}>
            <Body host={host} files={files} />
          </div>
        ))}
      </div>
    </div>
  );
}
