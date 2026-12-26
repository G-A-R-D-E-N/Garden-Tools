import { useState } from 'react';
import { SlidersHorizontal, X } from 'lucide-react';
import StudioBatchTab from './StudioBatchTab';
import StudioBodyFiles from './StudioBodyFiles';
import StudioOutfitTab from './StudioOutfitTab';
import StudioPreviewView from './StudioPreviewView';
import StudioSlidersTab from './StudioSlidersTab';
import { useStudio } from './useStudio';
import '../papyrus/PapyrusPanel.css';
import './NifPanel.css';
import './SliderStudioPanel.css';

type Tab = 'sliders' | 'outfit' | 'batch';

export default function SliderStudioPanel({ onClose }: { onClose: () => void }) {
  const studio = useStudio();
  const { nif } = studio;
  const { error, notice } = studio.status;
  const [tab, setTab] = useState<Tab>('sliders');

  return (
    <div className="papyrus-overlay">
      <div className="papyrus-modal glass-panel slider-studio">
        <div className="papyrus-header">
          <span className="papyrus-title"><SlidersHorizontal size={16} /> Slider Studio</span>
          <div className="papyrus-modes" role="tablist" aria-label="Slider Studio parts">
            {([['sliders', 'Body sliders'], ['outfit', 'Outfit conform'], ['batch', 'Batch build']] as const).map(([id, label]) => (
              <button key={id} role="tab" aria-selected={tab === id} className={`papyrus-mode${tab === id ? ' active' : ''}`}
                      onClick={() => setTab(id)}>{label}</button>
            ))}
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!nif ? <div className="papyrus-warn">NIF bridge not available -- run the desktop app (not the browser dev server).</div> : null}
        <StudioBodyFiles studio={studio} />
        <div className="slider-studio-body">
          <div className="slider-studio-main">
            {tab === 'sliders' ? <StudioSlidersTab studio={studio} />
              : tab === 'outfit' ? <StudioOutfitTab studio={studio} /> : <StudioBatchTab studio={studio} />}
          </div>
          <StudioPreviewView studio={studio} />
        </div>
        <div className="slider-studio-status">
          {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
          {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
        </div>
      </div>
    </div>
  );
}
