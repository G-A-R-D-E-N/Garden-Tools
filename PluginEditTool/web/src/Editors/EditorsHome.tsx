import { useState } from 'react';
import { Activity, Armchair, BookOpen, Box, Clapperboard, Layers3, FilePlus2, Flag, MessageSquare, Network, Droplets, PersonStanding, Volume2, Footprints, MapPin, X } from 'lucide-react';
import QuestEditor from './QuestEditor';
import DialogueEditor from './DialogueEditor';
import SceneEditor from './SceneEditor';
import StoryManagerEditor from './StoryManagerEditor';
import EnvironmentEditor from './EnvironmentEditor';
import RaceEditor from './RaceEditor';
import SoundEditor from './SoundEditor';
import PackageEditor from './PackageEditor';
import MessageEditor from './MessageEditor';
import AnimationsEditor from './AnimationsEditor';
import FurnitureEditor from './FurnitureEditor';
import MaterialSwapEditor from './MaterialSwapEditor';
import LocationEditor from './LocationEditor';
import ObjectsEditor from './ObjectsEditor';
import { setSpellCheckEnabled, useSpellCheck } from './spellCheck';
import HelpPage from './help/HelpPage';
import { useTour } from './help/useTour';
import NewQuestWizard from './wizard/NewQuestWizard';
import type { PickedRecord } from '../panels/record/RecordPicker';
import './Editors.css';

type EditorKind = 'quest' | 'dialogue' | 'scene' | 'wizard' | 'story' | 'environment' | 'race' | 'sound' | 'package' | 'text' | 'animation' | 'material' | 'location' | 'objects' | 'furniture';

const CARDS = [
  { kind: 'quest', title: 'Quest', text: 'Stages, objectives and aliases for one quest.', icon: <Flag size={24} strokeWidth={1.5} /> },
  { kind: 'dialogue', title: 'Dialogue', text: 'Topics and the responses an NPC gives, for one quest.', icon: <MessageSquare size={24} strokeWidth={1.5} /> },
  { kind: 'scene', title: 'Scene', text: 'Phases, actors and actions of one scripted scene.', icon: <Clapperboard size={24} strokeWidth={1.5} /> },
  { kind: 'story', title: 'Story Manager', text: 'The tree of nodes that decides when quests start.', icon: <Network size={24} strokeWidth={1.5} /> },
  { kind: 'environment', title: 'Water, image spaces and climate', text: 'Water, image spaces, image space modifiers, lighting templates and climates.', icon: <Droplets size={24} strokeWidth={1.5} /> },
  { kind: 'race', title: 'Races', text: 'Skeleton, body and head parts, skin tints, movement and attacks for a race.', icon: <PersonStanding size={24} strokeWidth={1.5} /> },
  { kind: 'sound', title: 'Sounds and music', text: 'Sound descriptors and markers, music types and music tracks, with a check of the audio files they use.', icon: <Volume2 size={24} strokeWidth={1.5} /> },
  { kind: 'package', title: 'AI packages', text: 'Schedule, location, conditions and the step tree of an actor package.', icon: <Footprints size={24} strokeWidth={1.5} /> },
  { kind: 'text', title: 'Messages, books and holotapes', text: 'Message boxes and their buttons, book pages with a preview, and what a holotape plays.', icon: <BookOpen size={24} strokeWidth={1.5} /> },
  { kind: 'animation', title: 'Idle animations', text: 'The tree of idles under each action, with their files, timing and conditions, and moves that keep the order.', icon: <Activity size={24} strokeWidth={1.5} /> },
  { kind: 'furniture', title: 'Furniture', text: 'Seats, beds and workbenches: where actors use them, from which sides, and a plan of the markers.', icon: <Armchair size={24} strokeWidth={1.5} /> },
  { kind: 'material', title: 'Material swaps', text: 'Swap the materials a model shows, with an optional colour remap, without copying the model.', icon: <Layers3 size={24} strokeWidth={1.5} /> },
  { kind: 'location', title: 'Locations', text: 'Name, parent and map marker of a location, and its lists of references, unique actors and enable parents.', icon: <MapPin size={24} strokeWidth={1.5} /> },
  { kind: 'objects', title: 'Base objects', text: 'Activators, containers and their items, doors, lights with a preview, statics, items, ammunition, form lists, globals, game settings, shaders, texture sets, encounter zones, classes and combat styles.', icon: <Box size={24} strokeWidth={1.5} /> },
  { kind: 'wizard', title: 'New quest from template', text: 'Answer a few plain questions and get a quest draft to finish in the editor.', icon: <FilePlus2 size={24} strokeWidth={1.5} /> },
] as const;

export default function EditorsHome({ onClose }: { onClose: () => void }) {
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
          {screen === null && (
            <div className="editors-cards">
              {CARDS.map(card => (
                <button key={card.kind} type="button" className="editors-card" onClick={() => setScreen(card.kind)}>
                  {card.icon}
                  <span className="editors-card-title">{card.title}</span>
                  <span className="editors-card-text">{card.text}</span>
                </button>
              ))}
            </div>
          )}
          {screen === 'wizard' && (
            <NewQuestWizard onBack={back} onCreated={quest => { setCreatedQuest(quest); setScreen('quest'); }} />
          )}
          {screen === 'quest' && <QuestEditor onBack={back} initialQuest={createdQuest} />}
          {screen === 'dialogue' && <DialogueEditor onBack={back} />}
          {screen === 'scene' && <SceneEditor onBack={back} />}
          {screen === 'story' && <StoryManagerEditor onBack={back} />}
          {screen === 'environment' && <EnvironmentEditor onBack={back} />}
          {screen === 'race' && <RaceEditor onBack={back} />}
          {screen === 'sound' && <SoundEditor onBack={back} />}
          {screen === 'package' && <PackageEditor onBack={back} />}
          {screen === 'text' && <MessageEditor onBack={back} />}
          {screen === 'animation' && <AnimationsEditor onBack={back} />}
          {screen === 'furniture' && <FurnitureEditor onBack={back} />}
          {screen === 'material' && <MaterialSwapEditor onBack={back} />}
          {screen === 'location' && <LocationEditor onBack={back} />}
          {screen === 'objects' && <ObjectsEditor onBack={back} />}
        </div>
      </div>
      {helpOpen && <HelpPage onClose={() => setHelpOpen(false)} />}
    </>
  );
}
