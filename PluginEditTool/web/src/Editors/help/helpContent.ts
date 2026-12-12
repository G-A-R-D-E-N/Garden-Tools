import { QUEST_HELP_TOPICS } from '../quest/questModel';
import { DIALOGUE_HELP_TOPICS } from '../dialogue/dialogueHelpTopics';
import { SCENE_HELP_TOPICS } from '../scene/sceneHelpTopics';
import { WIZARD_HELP_TOPICS } from '../wizard/wizardDomain';
import { STORY_HELP_TOPICS } from '../storymanager/storyModel';
import { ENV_HELP_TOPICS } from '../environment/environmentData';
import { RACE_HELP_TOPICS } from '../race/raceData';
import { SOUND_HELP_TOPICS } from '../sound/soundData';
import { PACKAGE_HELP_TOPICS } from '../package/packageData';
import { TEXT_HELP_TOPICS } from '../text/textData';
import { ANIMATION_HELP_TOPICS } from '../animation/animationData';
import { FURNITURE_HELP_TOPICS } from '../furniture/furnitureData';
import { MATERIAL_HELP_TOPICS } from '../material/materialSwapData';
import { LOCATION_HELP_TOPICS } from '../location/locationData';
import { OBJECT_HELP_TOPICS } from '../objects/objectData';
import type { HelpTopic } from './helpTopic';

const FOUNDATION_TOPICS: readonly HelpTopic[] = [
  {
    id: 'quest-stage',
    title: 'Quest stage',
    body: 'A quest stage is a checkpoint in a quest. Each stage has a number and can show a journal entry for the player. Scripts move the quest from one stage to the next.',
    related: ['objective', 'alias'],
  },
  {
    id: 'objective',
    title: 'Objective',
    body: 'An objective is a goal the player sees in the quest list, such as "Find the courier". It has a number and text, and it can point at aliases so the game can show where to go.',
    related: ['quest-stage', 'alias'],
  },
  {
    id: 'alias',
    title: 'Alias',
    body: 'An alias is a named slot that holds one specific thing for the quest to use, such as an NPC, a door or a location. Objectives and scenes refer to an alias by its alias number.',
    related: ['objective'],
  },
  {
    id: 'dialogue-topic',
    title: 'Topic',
    body: 'A topic is a line the player can say, or a question they can ask an NPC. Each topic holds one or more responses that the NPC can say, and conditions decide which response is used.',
    related: ['quest-stage'],
  },
  {
    id: 'scene-phase',
    title: 'Scene phase',
    body: 'A scene phase is one step of a scripted scene, shown as a column on the timeline. Actions such as dialogue or movement run during a phase, and a phase can run a script when it starts or ends, for example to move the quest to a new stage.',
    related: ['quest-stage'],
  },
  {
    id: 'facegen-export',
    title: 'FaceGen export',
    body: 'FaceGen is the pre-built face the game loads for an NPC: a head mesh and face tint textures. Right-click an NPC and choose Export FaceGen to write them into the game Data folder for that NPC and every selected NPC, or choose Export FaceGen for all NPCs in plugin. Check FaceGen status lists NPCs whose files are missing or out of date and writes nothing. Face-bone sliders are applied only where the race has a facial bone region table and each head part has a _facebones mesh (the notes list what was left off), and tint textures are an approximation, so use the Creation Kit export for a final release.',
    related: [],
  },
];

export const HELP_TOPICS: readonly HelpTopic[] = [
  ...FOUNDATION_TOPICS,
  ...QUEST_HELP_TOPICS,
  ...DIALOGUE_HELP_TOPICS,
  ...SCENE_HELP_TOPICS,
  ...WIZARD_HELP_TOPICS,
  ...STORY_HELP_TOPICS,
  ...ENV_HELP_TOPICS,
  ...RACE_HELP_TOPICS,
  ...SOUND_HELP_TOPICS,
  ...PACKAGE_HELP_TOPICS,
  ...TEXT_HELP_TOPICS,
  ...ANIMATION_HELP_TOPICS,
  ...FURNITURE_HELP_TOPICS,
  ...MATERIAL_HELP_TOPICS,
  ...LOCATION_HELP_TOPICS,
  ...OBJECT_HELP_TOPICS,
];

export const GETTING_STARTED: readonly string[] = [
  'Open the Editors icon in the left bar, then pick Quest, Dialogue or Scene.',
  'Hover over a ? to read what a field means, or press Tab to reach it and read it without a mouse.',
  'Make your changes. While an editor screen has focus, Ctrl+Z undoes the last change and Ctrl+Y redoes it.',
  'Nothing is written to disk until you save the plugin. Right-click a record and choose Save "<plugin name>".',
];

export const SCREEN_TOPICS = {
  quest: ['quest-stage', 'objective', 'alias', ...QUEST_HELP_TOPICS.map(topic => topic.id)],
  dialogue: ['dialogue-topic', 'quest-stage', ...DIALOGUE_HELP_TOPICS.map(topic => topic.id)],
  scene: ['scene-phase', 'alias', ...SCENE_HELP_TOPICS.map(topic => topic.id)],
  wizard: WIZARD_HELP_TOPICS.map(topic => topic.id),
  story: STORY_HELP_TOPICS.map(topic => topic.id),
  environment: ENV_HELP_TOPICS.map(topic => topic.id),
  race: RACE_HELP_TOPICS.map(topic => topic.id),
  sound: SOUND_HELP_TOPICS.map(topic => topic.id),
  package: PACKAGE_HELP_TOPICS.map(topic => topic.id),
  text: TEXT_HELP_TOPICS.map(topic => topic.id),
  animation: ANIMATION_HELP_TOPICS.map(topic => topic.id),
  furniture: FURNITURE_HELP_TOPICS.map(topic => topic.id),
  material: MATERIAL_HELP_TOPICS.map(topic => topic.id),
  location: LOCATION_HELP_TOPICS.map(topic => topic.id),
  objects: OBJECT_HELP_TOPICS.map(topic => topic.id),
};

export const getHelpTopic = (id: string): HelpTopic | undefined =>
  HELP_TOPICS.find(topic => topic.id === id);
