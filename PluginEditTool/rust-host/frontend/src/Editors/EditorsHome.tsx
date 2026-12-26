import { useState } from 'react';
import { X } from 'lucide-react';
import { setSpellCheckEnabled, useSpellCheck } from './spellCheck';
import HelpPage from './help/HelpPage';
import { useTour } from './help/useTour';
import EditorsHomeCards, { type EditorKind } from './home/EditorsHomeCards';
import EditorsHomeScreens from './home/EditorsHomeScreens';
import type { PickedRecord } from '../panels/record/RecordPicker';
import './Editors.css';

export default function EditorsHome({ onClose, envLoads }: { onClose: () => void; envLoads: number }) {
  const [screen, setScreen] = useState<EditorKind | null>(null);
  const [createdQuest, setCreatedQuest] = useState<PickedRecord | null>(null);
  const [helpOpen, setHelpOpen] = useState(false);
  const tour = useTour();
  const spellCheck = useSpellCheck();
  const back = () => {
    setScreen(null);
    setCreatedQuest(null);
  };

  return (
    <>
      <div className="papyrus-overlay" onClick={onClose}>
        <div className="papyrus-modal glass-panel editors-modal" role="dialog" aria-modal="true" aria-labelledby="editors-title"
          onClick={e => e.stopPropagation()}>
          <div className="papyrus-header">
            <h2 id="editors-title" className="papyrus-title">Editors</h2>
            <label className="editors-spell" title="Underline misspelled words in names and text the player reads">
              <input type="checkbox" checked={spellCheck} onChange={e => setSpellCheckEnabled(e.target.checked)} /> Spell check game text
            </label>
            <button type="button" className="sidebar-action-btn" onClick={() => setHelpOpen(true)}>Help page</button>
            <button type="button" className="papyrus-close" onClick={onClose} aria-label="Close editors"><X size={16} /></button>
          </div>
          {tour.active && (
            <div className="editors-tour" role="region" aria-label="Quick tour">
              <p>{tour.text}</p>
              <div className="editors-tour-actions">
                <button type="button" className="sidebar-action-btn" onClick={tour.skip}>Skip tour</button>
                <button type="button" className="sidebar-action-btn" onClick={tour.next}>{tour.last ? 'Done' : 'Next'}</button>
              </div>
            </div>
          )}
          {screen === null && <EditorsHomeCards onPick={setScreen} />}
          <EditorsHomeScreens screen={screen} createdQuest={createdQuest} onBack={back} envLoads={envLoads}
            onCreated={quest => { setCreatedQuest(quest); setScreen('quest'); }} />
        </div>
      </div>
      {helpOpen && <HelpPage onClose={() => setHelpOpen(false)} />}
    </>
  );
}
