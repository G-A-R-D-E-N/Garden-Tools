import type { HelpTopic } from '../help/helpTopic';
import { matching, oneOf, startsWith, type Hints, type Section } from '../record/recordModel';

export const OBJECT_TYPES = [
  'ACTI', 'CONT', 'DOOR', 'LIGH', 'STAT', 'MSTT', 'MISC', 'KEYM', 'ALCH', 'AMMO', 'FLST', 'GLOB', 'GMST',
  'ARTO', 'EFSH', 'TXST', 'ECZN', 'CLAS', 'CSTY', 'PERK',
] as const;
export type ObjectType = (typeof OBJECT_TYPES)[number];

export const OBJECT_NAMES: Record<ObjectType, string> = {
  ACTI: 'Activator', CONT: 'Container', DOOR: 'Door', LIGH: 'Light', MISC: 'Misc item', KEYM: 'Key', ALCH: 'Aid item',
  AMMO: 'Ammunition', FLST: 'Form list', GLOB: 'Global', GMST: 'Game setting', STAT: 'Static', MSTT: 'Moveable static',
  ARTO: 'Art object', EFSH: 'Effect shader', TXST: 'Texture set', ECZN: 'Encounter zone', CLAS: 'Class', CSTY: 'Combat style',
  PERK: 'Perk',
};

export const ITEM_REFS = 'ALCH,AMMO,ARMO,BOOK,CMPO,KEYM,LVLI,MISC,NOTE,OMOD,WEAP';

export const FLICKER_BIT = 1 << 3;
export const PULSE_BIT = 1 << 7;

const MODEL = matching(/^(Model|Bound|MaterialSwap|ColorRemapping|PreviewTransform)/);
const SOUNDS = matching(/Sound$/);
const DESTRUCTION = startsWith('Destruction');
const NAME = { label: 'Name', prose: true };

const model: Section = { id: 'model', title: 'Model', match: MODEL };
const sounds: Section = { id: 'sounds', title: 'Sounds', match: SOUNDS };
const destruction: Section = { id: 'destruction', title: 'Destruction', hint: 'How much damage the object takes before it changes model or breaks, and what it spawns at each stage.', match: DESTRUCTION };
const general = (...extra: string[]): Section =>
  ({ id: 'general', title: 'General', match: oneOf('EDID', 'Full', 'Keywords', 'Value', 'Weight', 'Icon', 'MessageIcon', ...extra) });

export const OBJECT_LAYOUTS: Record<ObjectType, { sections: Section[]; hints: Hints; purpose: string }> = {
  ACTI: {
    purpose: 'Something the player activates in the world, such as a switch, a radio or a workbench that is not furniture.',
    sections: [
      general('ActivateText', 'Flags', 'InteractionKeyword', 'NativeTerminal', 'WaterType', 'ForcedLocRefType'),
      { id: 'marker', title: 'Editor marker', hint: 'The colour of the marker the editor draws for this activator.', match: startsWith('MarkerColor') },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      ActivateText: { label: 'Activate prompt', prose: true, note: 'The verb shown when the player looks at it, such as Open or Search. Leave it empty for the default.' },
      NativeTerminal: { label: 'Terminal', note: 'The terminal menu this activator opens, when it works as a terminal.' },
      WaterType: { label: 'Water type', note: 'The water an activator such as a pump or a puddle gives.' },
    },
  },
  CONT: {
    purpose: 'A container and what is in it when the game first loads it.',
    sections: [
      general('Flags', 'FilterList', 'NativeTerminal', 'ForcedLocRefType'),
      { id: 'items', title: 'Items', hint: 'What the container holds. A leveled list gives a different roll each time the container resets.',
        match: oneOf('ItemTotal', 'Items', 'ItemObject', 'ItemCount'), custom: true },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      FilterList: { label: 'Filter list', note: 'A form list of the items the player may put in, for a container that takes only some items.' },
      Weight: { note: 'How much the container weighs when picked up. A container in the world is not picked up, so this is rarely used.' },
    },
  },
  DOOR: {
    purpose: 'A door. Linking two doors so they lead somewhere is done on the placed door, not here.',
    sections: [
      general('Flags', 'NativeTerminal'),
      { id: 'teleport', title: 'Random destinations', hint: 'For a door with no fixed link, the cells or worldspaces it can lead to at random.',
        match: oneOf('RandomTeleportDestinations') },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      RandomTeleportDestinations: { list: true, label: 'Destinations' },
    },
  },
  LIGH: {
    purpose: 'A light source. The preview shows its colour, and how it flickers or pulses when that is turned on.',
    sections: [
      general('Flags'),
      { id: 'light', title: 'Light', hint: 'Colour, reach and fall-off of the light, and its flicker.',
        match: oneOf('Radius', 'ColorRed', 'ColorGreen', 'ColorBlue', 'FalloffExponent', 'FOV', 'NearClip', 'FadeValue',
          'FlickerPeriod', 'FlickerIntensityAmplitude', 'FlickerMovementAmplitude', 'Time', 'Constant', 'Scalar', 'Exponent',
          'Gobo', 'Lens', 'GodRays', 'GodRaysNearClip') },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      Radius: { label: 'Radius (units)' },
      FOV: { label: 'Spotlight field of view (degrees)' },
      FlickerPeriod: { label: 'Flicker period (seconds)' },
      FlickerIntensityAmplitude: { label: 'Flicker brightness change' },
      FlickerMovementAmplitude: { label: 'Flicker movement' },
      Time: { label: 'Lifetime (seconds)', note: 'How long a light that burns out lasts. -1 means it never goes out.' },
      Gobo: { label: 'Gobo texture', note: 'A texture that shapes the light, such as the slats of a blind.' },
    },
  },
  MISC: {
    purpose: 'A misc item, such as junk. Its components are what the player gets when scrapping it.',
    sections: [
      general('FeaturedItemMessage'),
      { id: 'components', title: 'Components', hint: 'The components the item breaks down into at a workbench, and how many of each.',
        match: oneOf('Components', 'ComponentObject', 'ComponentCount'), custom: true },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      FeaturedItemMessage: { label: 'Featured item message' },
    },
  },
  KEYM: {
    purpose: 'A key, which unlocks the doors and containers whose lock names it.',
    sections: [general(), model, sounds, destruction],
    hints: { Full: NAME },
  },
  ALCH: {
    purpose: 'An aid item such as food, a drink or a chem, and the effects it applies when consumed.',
    sections: [
      general('Flags', 'AddictionChance', 'Addiction', 'EquipmentType'),
      { id: 'effects', title: 'Effects', hint: 'What the item does when used. Magnitude, area and duration apply to the magic effect in the same row.',
        match: oneOf('Effects', 'EffectBaseEffect', 'EffectMagnitude', 'EffectArea', 'EffectDuration'), custom: true },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      AddictionChance: { label: 'Addiction chance' },
      Addiction: { label: 'Addiction', note: 'The spell given when the player becomes addicted.' },
      EquipmentType: { label: 'Equip slot' },
    },
  },
  AMMO: {
    purpose: 'Ammunition, the projectile it fires and the casing it drops.',
    sections: [
      general('Flags', 'Damage', 'Health', 'Projectile'),
      { id: 'casing', title: 'Casing', hint: 'The model of the spent casing a weapon ejects.', match: startsWith('CasingModel') },
      model, sounds, destruction,
    ],
    hints: {
      Full: NAME,
      Health: { label: 'Charge (fusion cores)', note: 'How much charge one unit holds, for ammunition such as fusion cores.' },
    },
  },
  FLST: {
    purpose: 'A form list, a plain list of records that scripts, conditions and recipes check against.',
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID') },
      { id: 'items', title: 'Entries', hint: 'The records in the list, in order. A script reads them by their position, counting from 0.', match: oneOf('Items') },
    ],
    hints: { Items: { list: true, label: 'Entries' } },
  },
  GLOB: {
    purpose: 'A global value that scripts and conditions read and set.',
    sections: [{ id: 'general', title: 'General', match: oneOf('EDID', 'Type', 'Value', 'Flags') }],
    hints: {
      Type: { note: 'Short and long keep whole numbers, float keeps decimals. The game stores every global as a decimal.' },
      Flags: { note: 'A constant global cannot be changed by a script.' },
    },
  },
  GMST: {
    purpose: 'A game setting. The first letter of the editor ID sets its kind: f for a decimal, i for a whole number, b for yes or no and s for text.',
    sections: [{ id: 'general', title: 'General', match: oneOf('EDID', 'FloatValue', 'IntegerValue', 'BooleanValue', 'StringValue') }],
    hints: { StringValue: { label: 'Text value', prose: true } },
  },
  STAT: {
    purpose: 'A static object, such as a wall or a rock, and how it shows from far away.',
    sections: [
      general('MaxAngle', 'Material', 'ForcedLocRefType'),
      { id: 'lod', title: 'Distant LOD', hint: 'The simpler models shown at each distance level. An empty level shows nothing that far away.',
        match: startsWith('DistantLod') },
      { id: 'leaves', title: 'Leaves', hint: 'How leaves on the model sway, for a static that has them.', match: startsWith('Leaf') },
      model,
    ],
    hints: {
      MaxAngle: { label: 'Max snow angle', note: 'The steepest slope, in degrees, that a directional material covers.' },
      Material: { label: 'Directional material', note: 'A material such as snow laid over the top of the model.' },
    },
  },
  MSTT: {
    purpose: 'A moveable static: a static that can animate, such as a flag or a fan.',
    sections: [general('OnLocalMap'), model, sounds],
    hints: { Full: NAME, OnLocalMap: { label: 'Show on local map' } },
  },
  ARTO: {
    purpose: 'An art object, a model the game attaches to an actor or a placed object for an effect.',
    sections: [general('ArtType'), model],
    hints: { ArtType: { label: 'Art type', note: 'Whether it attaches to a magic casting, a hit or an enchantment.' } },
  },
  EFSH: {
    purpose: 'An effect shader, the glow, fill and particle look laid over an actor or object by a spell or a script.',
    sections: [
      general('Flags'),
      { id: 'fill', title: 'Fill', hint: 'The colour and texture that cover the surface, and how they fade and pulse.', match: matching(/^(Fill|HolesTexture|Holes)/) },
      { id: 'edge', title: 'Edge', hint: 'The glow along the edges seen side-on.', match: startsWith('Edge') },
      { id: 'membrane', title: 'Membrane and particles', match: matching(/^(Membrane|Particle)/) },
      model,
    ],
    hints: {},
  },
  TXST: {
    purpose: 'A texture set, used by models and as a decal such as blood or a scorch mark.',
    sections: [
      general('Flags'),
      { id: 'textures', title: 'Textures', hint: 'The texture files under Textures for each map.',
        match: oneOf('Diffuse', 'NormalGloss', 'Wrinkles', 'Glow', 'Height', 'Environment', 'Multilayer', 'SmoothSpec', 'Material') },
      { id: 'decal', title: 'Decal', hint: 'Size and look when the set is used as a decal.',
        match: matching(/^(MinWidth|MaxWidth|MinHeight|MaxHeight|Depth|Shininess|Parallax|Decal)/) },
      model,
    ],
    hints: {
      Diffuse: { label: 'Diffuse (colour)' },
      NormalGloss: { label: 'Normal and gloss' },
      SmoothSpec: { label: 'Smoothness and specular' },
      Material: { label: 'Material file (.bgsm)' },
    },
  },
  ECZN: {
    purpose: 'An encounter zone, which sets the level of the actors and leveled items in the locations that use it.',
    sections: [general('Owner', 'Location', 'Rank', 'MinLevel', 'MaxLevel')],
    hints: {
      MinLevel: { label: 'Minimum level' },
      MaxLevel: { label: 'Maximum level', note: '0 means no upper limit.' },
      Rank: { note: 'The faction rank that counts as owning the zone, when the owner is a faction.' },
    },
  },
  CLAS: {
    purpose: 'An actor class, which sets an actor\'s bleedout default and its properties.',
    sections: [general('BleedoutDefault', 'InventoryImage', 'Properties', 'PropertyActorValue')],
    hints: { Full: NAME, BleedoutDefault: { label: 'Bleedout default' } },
  },
  CSTY: {
    purpose: 'A combat style, the weights an actor uses to choose between melee, ranged, cover and flanking.',
    sections: [
      general('Flags'),
      { id: 'weights', title: 'Weights', hint: 'Higher numbers make the actor favour that choice.', match: matching(/(Mult|Chance|Probability)$/) },
      { id: 'movement', title: 'Movement', match: matching(/^(Flank|Stalk|Charge|Hover|Ground|Perch|Flying|Cover|Throw|Ranged)/) },
    ],
    hints: {},
  },
  PERK: {
    purpose: 'A perk, its ranks and the entry points it changes, and the Papyrus fragments its entry points run.',
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'Full', 'Description', 'Image', 'SWF', 'Sound', 'Trait', 'Level', 'NumRanks', 'NextPerk', 'Playable', 'Hidden') },
      { id: 'effects', title: 'Effects', hint: 'What each rank of the perk does: a quest stage, an ability, or an entry point with its function and value.',
        match: matching(/^(Effect|Tab|Parameter)/) },
      { id: 'fragments', title: 'Fragments', hint: 'Papyrus code that an entry point runs, bound by the entry ID of the entry point.', match: () => false, custom: true },
    ],
    hints: {
      Full: NAME,
      Description: { label: 'Description', prose: true, long: true },
      NumRanks: { label: 'Ranks' },
      Level: { label: 'Required level' },
      SWF: { label: 'Animation file (.swf)' },
      NextPerk: { label: 'Next perk' },
    },
  },
};

export const OBJECT_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'object-base',
    title: 'Base objects',
    body: 'A base object is the template for everything placed in the world. Changing an activator, door, container or light here changes every copy of it placed in a cell, unless a placed copy overrides that field.',
    related: ['object-container', 'object-light'],
  },
  {
    id: 'object-container',
    title: 'Container items',
    body: 'Each row is an item and how many of it the container starts with. A leveled list as the item gives a new roll each time the container resets, if the Respawns flag is on.',
    related: ['object-base'],
  },
  {
    id: 'object-light',
    title: 'Light preview',
    body: 'The preview shows the colour of the light. With the Flicker or Pulse flag on it changes brightness over the flicker period, as the game does. The real look also depends on the radius, fall-off and the surfaces around it.',
    related: ['object-base'],
  },
  {
    id: 'object-perk-fragment',
    title: 'Perk fragments',
    body: 'A small Papyrus function that a perk entry point runs, such as the choice an Add Activate Choice entry point adds. Each fragment is bound to the entry ID of its entry point, and all of a perk\'s fragments live in one script that extends Perk. Write the code as the body of the function: akTargetRef is the reference the entry point acts on and akActor is the actor with the perk. Perks have no owning quest, so there is no kmyQuest. The editor checks and compiles the script, writes the .psc and .pex files into the output folder and binds the fragment. Save the plugin to keep the change, and save before you write fragments for another record, because one fragment script is staged at a time.',
    related: ['object-base'],
  },
];

export const perkFragmentFunction = (entryId: number) => `Fragment_Entry_${String(entryId).padStart(2, '0')}`;

export interface LightLook { colour: string; radius: number; motion: 'steady' | 'flicker' | 'pulse'; period: number }

export function lightLook(red: string, green: string, blue: string, radius: string, flags: string, period: string): LightLook {
  const channel = (value: string) => Math.max(0, Math.min(255, Math.round(Number(value) || 0)));
  const bits = Number(flags) || 0;
  const seconds = Number(period);
  return {
    colour: `rgb(${channel(red)}, ${channel(green)}, ${channel(blue)})`,
    radius: Math.max(0, Number(radius) || 0),
    motion: (bits & PULSE_BIT) !== 0 ? 'pulse' : (bits & FLICKER_BIT) !== 0 ? 'flicker' : 'steady',
    period: Number.isFinite(seconds) && seconds > 0 ? seconds : 1,
  };
}
