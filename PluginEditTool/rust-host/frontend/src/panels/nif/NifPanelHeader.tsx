import { Box, X, FileInput, ScanSearch, CheckCircle2, Wrench, Eye, SlidersHorizontal, Palette, Link2, Layers, Shapes, Crosshair, Brush } from 'lucide-react';
import type { NifMode } from './NifPanelOutput';

const TABS = [
  ['view', Eye, 'View'], ['edit', SlidersHorizontal, 'Edit'], ['uv', Crosshair, 'UV'], ['materials', Palette, 'Materials'],
  ['link', Link2, 'Material link'], ['import', FileInput, 'Import'], ['inspect', ScanSearch, 'Inspect'],
  ['verify', CheckCircle2, 'Verify'], ['fix', Wrench, 'Fix'], ['segments', Layers, 'Segments'], ['collision', Shapes, 'Collision'],
  ['weights', Brush, 'Weight paint'],
] as const;

export default function NifPanelHeader({ mode, onMode, onClose }: {
  mode: NifMode;
  onMode: (next: NifMode) => void;
  onClose: () => void;
}) {
  return (
    <div className="papyrus-header">
      <span className="papyrus-title"><Box size={16} /> NIF</span>
      <div className="papyrus-modes">
        {TABS.map(([id, Icon, label]) => (
          <button key={id} className={`papyrus-mode ${mode === id ? 'active' : ''}`} onClick={() => onMode(id)}><Icon size={14} /> {label}</button>
        ))}
      </div>
      <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
    </div>
  );
}
