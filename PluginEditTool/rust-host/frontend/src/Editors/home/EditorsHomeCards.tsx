import { Activity, Armchair, BookOpen, Box, Clapperboard, Layers3, FilePlus2, Flag, MessageSquare, Network, Droplets, PersonStanding, Volume2, Footprints, MapPin } from 'lucide-react';

export type EditorKind = 'quest' | 'dialogue' | 'scene' | 'wizard' | 'story' | 'environment' | 'race' | 'sound' | 'package' | 'text' | 'animation' | 'material' | 'location' | 'objects' | 'furniture';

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

export default function EditorsHomeCards({ onPick }: { onPick: (kind: EditorKind) => void }) {
  return (
    <div className="editors-cards">
      {CARDS.map(card => (
        <button key={card.kind} type="button" className="editors-card" onClick={() => onPick(card.kind)}>
          {card.icon}
          <span className="editors-card-title">{card.title}</span>
          <span className="editors-card-text">{card.text}</span>
        </button>
      ))}
    </div>
  );
}
