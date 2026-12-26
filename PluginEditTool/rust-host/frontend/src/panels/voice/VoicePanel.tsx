import { useState } from 'react';
import { Library, Mic, Smile, SlidersHorizontal, X, Zap } from 'lucide-react';
import { getVoice } from '../../core/backend';
import '../audio/AudioPanel.css';
import './VoicePanel.css';
import BrowserTab from './BrowserTab';
import EffectsTab from './EffectsTab';
import LipTab from './LipTab';
import RecorderTab from './RecorderTab';
import type { Take } from './recorder';
import WeaponTab from './WeaponTab';
import { useStored } from './voiceHooks';

const TABS = [
  { id: 'recorder', label: 'Recorder', Icon: Mic },
  { id: 'effects', label: 'Effects', Icon: SlidersHorizontal },
  { id: 'browser', label: 'Voice Browser', Icon: Library },
  { id: 'lip', label: 'Lip Sync', Icon: Smile },
  { id: 'weapons', label: 'Weapon Sounds', Icon: Zap },
] as const;

export default function VoicePanel({ onClose }: { onClose: () => void }) {
  const voice = getVoice();
  const [tab, setTab] = useStored('tab', 'recorder');
  const [, setEffectsSource] = useStored('effectsSource', '');
  const [take, setTake] = useState<Take | null>(null);
  const [lipText, setLipText] = useState('');

  return (
    <div className="audio-overlay" onClick={onClose}>
      <div className="audio-modal glass-panel" onClick={e => e.stopPropagation()}>
        <div className="audio-header">
          <span className="audio-title"><Mic size={16} /> Voice Studio</span>
          <div className="audio-modes">
            {TABS.map(({ id, label, Icon }) => (
              <button key={id} type="button" className={`audio-mode ${tab === id ? 'active' : ''}`} onClick={() => setTab(id)}>
                <Icon size={14} /> {label}
              </button>
            ))}
          </div>
          <button type="button" className="audio-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {!voice && <div className="audio-warn">Voice bridge not available -- run the desktop app (not the browser dev server).</div>}
        {voice && tab === 'recorder' && (
          <RecorderTab voice={voice} take={take} setTake={setTake}
                       onEdit={path => { setEffectsSource(path); setTab('effects'); }} />
        )}
        {voice && tab === 'effects' && <EffectsTab voice={voice} />}
        {voice && tab === 'browser' && <BrowserTab voice={voice} />}
        {voice && tab === 'lip' && <LipTab voice={voice} text={lipText} setText={setLipText} />}
        {voice && tab === 'weapons' && <WeaponTab voice={voice} />}
      </div>
    </div>
  );
}
