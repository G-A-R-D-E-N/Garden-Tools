import type { HelpTopic } from '../help/helpTopic';
import { matching, oneOf, type Hints, type Section } from '../record/recordModel';

const COUNT_NOTE = 'A count of entries stored elsewhere in the record. The game keeps it in step, so it is not edited here.';

export const RACE_SECTIONS: Section[] = [
  { id: 'general', title: 'General', match: oneOf(
    'EDID', 'Name', 'Description', 'Flags', 'Flags2', 'Size', 'XPValue', 'Skin', 'ArmorRace', 'AttackRace', 'MorphRace',
    'DialogueQuest', 'SpellCount', 'AnimationSound', 'PropertyActorValue', 'Properties',
    'SoundOpenCorpse', 'SoundCloseCorpse', 'IdleChatterTimeMin', 'IdleChatterTimeMax') },
  { id: 'effects', title: 'Actor effects', hint: 'Spells and abilities that every member of the race has.', custom: true,
    match: oneOf('Spells', 'ActorEffects') },
  { id: 'skeleton', title: 'Skeleton and behaviour', hint: 'Skeleton, behaviour graphs, equipment slots and bone scaling.',
    match: matching(/^(SkeletalModelPath|ModelPath|Subgraph|BodyPartData|BipedObject|EquipSlot|EquipmentFlags|FirstPersonFlags|ShieldBipedObject|BeardBipedObject|BodyBipedObject|PipboyBipedObject|AttachParentSlots|Bone|MorphBoneMarker|Orientation|(Male|Female)ModelInfo)/) },
  { id: 'body', title: 'Body', hint: 'Height, weight, impact data and what happens when limbs are hurt.',
    match: matching(/^((Male|Female)(Height|Weight)|NeckFat|Impact|Dismember|MeatCap|CollarTexture|Severable|Explodable|OnCripple|AimAngle|FlightRadius|Angular|InjuredHealth|Unknown)/) },
  { id: 'tints', title: 'Tint templates', hint: 'The skin tint layers a character can choose from, and the hair colour lookup textures.',
    match: matching(/^(Tint|TotalTint|HairColor(Extended)?LookupTexture)/) },
  { id: 'head', title: 'Head and face', hint: 'Head parts, face presets, hair colours, face details, morphs and voices.',
    match: matching(/^(Head|(Male|Female)(Presets|HairColors|FaceDetails|DefaultFace)|HairColor(Male|Female)$|FaceMorph|FaceGen|Morph|Phoneme|WrinkleMap|VoiceType)/) },
  { id: 'movement', title: 'Movement', hint: 'Which movement type is used for each way of moving, and how fast the race speeds up and slows down.',
    match: matching(/^(MovementType|BaseMovementDefaults|AccelerationRate|DecelerationRate)/) },
  { id: 'overrides', title: 'Movement overrides', hint: 'Speed values that replace the movement type values for this race.',
    match: matching(/^MovementOverride/) },
  { id: 'combat', title: 'Attacks', match: matching(/^(Attack(?!Race)|StrikeAngle|UnarmedWeapon)/) },
];

export const RACE_HINTS: Hints = {
  HeadParts: { list: true, label: 'Head parts' },
  MalePresets: { list: true, label: 'Male presets' },
  MaleHairColors: { list: true, label: 'Male hair colours' },
  MaleFaceDetails: { list: true, label: 'Male face details' },
  FemalePresets: { list: true, label: 'Female presets' },
  FemaleHairColors: { list: true, label: 'Female hair colours' },
  FemaleFaceDetails: { list: true, label: 'Female face details' },
  AttachParentSlots: { list: true, label: 'Attach parent slots' },
  HeadPartNumber: { readonly: true, note: COUNT_NOTE },
  TotalTintCount: { readonly: true, note: COUNT_NOTE },
  SpellCount: { readonly: true, note: COUNT_NOTE },
  MorphPresetCount: { readonly: true, note: COUNT_NOTE },
  MorphLastIndex: { readonly: true, note: COUNT_NOTE },
};

export const RACE_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'race-overview',
    title: 'Races',
    body: 'A race is the shared template for every character of one kind. It sets the skeleton, body size, head parts, skin tints, movement and attacks. Change a race only in your own plugin. Races are shared by many characters, so a change here reaches all of them.',
    related: ['race-tints'],
  },
  {
    id: 'race-tints',
    title: 'Tint templates',
    body: 'Tint layers are the skin colour choices in the character creator. Each layer has a name, a texture, a blend operation and a default strength. Layers are grouped by category. Colour choices come from the colour form list set on the layer.',
    related: ['race-overview'],
  },
  {
    id: 'race-movement',
    title: 'Movement types',
    body: 'A race names one movement type for each way of moving: default, swimming, flying and sneaking. A movement type sets the speeds. The movement override rows replace single speeds for this race only.',
    related: ['race-overview'],
  },
];
