import type { HelpTopic } from '../help/helpTopic';
import { matching, oneOf, startsWith, type FieldHint, type Hints, type Section } from '../record/recordModel';

const opts = (names: string[], first = 0): { value: string; name: string }[] =>
  names.map((name, i) => ({ value: String(first + i), name }));
const range = (from: number, to: number, step = 1) =>
  Array.from({ length: Math.floor((to - from) / step) + 1 }, (_, i) => from + i * step);
const numbered = (values: number[], any: string): { value: string; name: string }[] =>
  values.map(v => ({ value: String(v), name: v === -1 ? any : String(v) }));

export const PACKAGE_TYPES = [{ value: '18', name: 'Package' }, { value: '19', name: 'Package Template' }];

export const GENERAL_FLAGS = [
  [0, 'Offers Services'], [2, 'Must Complete'], [3, 'Maintain Speed At Goal'], [4, 'Treat As Player Follower'],
  [6, 'Unlock Doors At Package Start'], [7, 'Unlock Doors At Package End'], [8, 'Request Block Idles'],
  [9, 'Continue If PC Near'], [10, 'Once Per Day'], [12, 'Skip Load Into Furniture'], [13, 'Preferred Speed'],
  [17, 'Always Sneak'], [18, 'Allow Swimming'], [20, 'Ignore Combat'], [21, 'Weapons Unequipped'], [23, 'Weapon Drawn'],
  [27, 'No Combat Alert'], [29, 'Wear Sleep Outfit'],
].map(([bit, name]) => ({ bit: bit as number, name: name as string }));

export const INTERRUPT_FLAGS = [
  [0, 'Hellos to player'], [1, 'Random conversations'], [2, 'Observe combat behavior'], [3, 'Greet corpse behavior'],
  [4, 'Reaction to player actions'], [5, 'Friendly fire comments'], [6, 'Aggro Radius Behavior'], [7, 'Allow Idle Chatter'],
  [9, 'World Interactions'], [10, 'Off For Important Scene'],
].map(([bit, name]) => ({ bit: bit as number, name: name as string }));

export const INTERRUPT_OVERRIDES = opts(['None', 'Spectator', 'ObserveDead', 'GuardWarn', 'Combat', 'Command Travel', 'Command Activate', 'Leave Workstation']);
export const PREFERRED_SPEEDS = opts(['Walk', 'Jog', 'Run', 'Fast Walk']);

export const MONTHS = [
  { value: '0', name: 'Any' },
  ...opts(['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December',
    'Spring', 'Summer', 'Autumn', 'Winter'], 1),
];
export const WEEKDAYS = [
  { value: '-1', name: 'Any' },
  ...opts(['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday', 'Weekdays (Mon to Fri)', 'Weekends (Sat and Sun)',
    'Monday, Wednesday, Friday', 'Tuesday, Thursday']),
];
export const DATES = [{ value: '0', name: 'Any' }, ...numbered(range(1, 31), 'Any')];
export const HOURS = numbered([-1, ...range(0, 23)], 'Any');
export const MINUTES = numbered([-1, ...range(0, 55, 5)], 'Any');

export const OBJECT_TYPES = opts([
  ' NONE', 'Activators', 'Armor', 'Books', 'Containers', 'Doors', 'Ingredients', 'Lights', 'Miscellaneous', 'Flora', 'Furniture',
  'Weapons: Any', 'Ammo', 'Keys', 'Alchemy', 'Food', 'Clothing', 'All: Wearable', 'Weapons: NONE', 'Weapons: Melee', 'Weapons: Ranged',
  'Spells: Any', 'Spells: Range Target', 'Spells: Range Touch', 'Spells: Range Self', 'Actors: Any', 'Furniture: Beds',
  'Furniture: Chairs', 'Shouts', 'Headtrack Markers',
]);

export const BRANCH_TYPES = ['Procedure', 'Sequence', 'Stacked', 'Simultaneous', 'Random', 'Random percent'];

export const BRANCH_KINDS = ['Sequence', 'Stacked', 'Simultaneous', 'Random', 'RandomPercent'];

export const PROCEDURES = [
  'Travel', 'Sandbox', 'Sit', 'Sleep', 'Follow', 'FollowTo', 'Patrol', 'UseWeapon', 'Headtrack', 'ForceGreet', 'Activate',
  'HoldPosition', 'UnlockDoors', 'LockDoors', 'Range', 'Escort', 'Eat', 'Find', 'Flee', 'Guard', 'GuardArea', 'Hover', 'Orbit',
  'KeepAnEyeOn', 'Acquire', 'UseIdleMarker', 'UseMagic', 'Wander', 'Wait', 'Say', 'UseItemAt', 'Dialogue',
];

const COUNT_NOTE = 'Set by the game when the procedure tree changes.';
const scheduleHint = (options: { value: string; name: string }[], label?: string): FieldHint => ({ options, label });

export const PACKAGE_SECTIONS: Section[] = [
  { id: 'general', title: 'General', match: oneOf('EDID', 'Type', 'Template', 'OwnerQuest', 'CombatStyle', 'Idles', 'IdleFlags', 'IdleAnimationCount', 'IdleTimer', 'IdleAnimations') },
  { id: 'behaviour', title: 'Behaviour', hint: 'How the actor acts while this package runs, and what can interrupt it.',
    match: oneOf('Flags', 'InterruptOverride', 'PreferredSpeed', 'InterruptFlags') },
  { id: 'schedule', title: 'Schedule', hint: 'When the package runs. Any means every time.',
    match: oneOf('Month', 'Weekday', 'Date', 'Hour', 'Minute', 'DurationMinutes') },
  { id: 'place', title: 'Location and target', hint: 'Where the actor goes and what it acts on. Change the kind first. The value rows shown depend on the kind.',
    match: matching(/^(Location|Target)/) },
  { id: 'procedure', title: 'Procedure', hint: 'The steps the actor runs, as a tree.', match: oneOf('Version') },
  { id: 'flags', title: 'Procedure flags', match: startsWith('Procedure') },
  { id: 'fragments', title: 'Fragments', hint: 'Papyrus code that runs when the package begins, ends or changes.', match: oneOf() },
];

export const PACKAGE_HINTS: Hints = {
  Type: { options: PACKAGE_TYPES, label: 'Package type' },
  Template: { label: 'Template package' },
  OwnerQuest: { label: 'Owner quest' },
  CombatStyle: { label: 'Combat style' },
  Idles: { label: 'Idles' },
  Flags: { flags: GENERAL_FLAGS, label: 'General flags' },
  InterruptOverride: scheduleHint(INTERRUPT_OVERRIDES, 'Interrupt override'),
  PreferredSpeed: scheduleHint(PREFERRED_SPEEDS, 'Preferred speed'),
  InterruptFlags: { flags: INTERRUPT_FLAGS, label: 'Interrupt flags' },
  Month: scheduleHint(MONTHS),
  Weekday: scheduleHint(WEEKDAYS, 'Day of week'),
  Date: scheduleHint(DATES, 'Day of month'),
  Hour: scheduleHint(HOURS),
  Minute: scheduleHint(MINUTES),
  DurationMinutes: { label: 'Duration (minutes)' },
  Version: { readonly: true, note: COUNT_NOTE, label: 'Version counter' },
  LocationObjectType: scheduleHint(OBJECT_TYPES, 'Location object type'),
  TargetObjectType: scheduleHint(OBJECT_TYPES, 'Target object type'),
  LocationType: { label: 'Location kind' },
  TargetType: { label: 'Target kind' },
  LocationRadius: { label: 'Location radius' },
  TargetCountOrDistance: { label: 'Target count or distance' },
  LocationCollectionIndex: { readonly: true, note: 'Index of the alias collection.', label: 'Location collection index' },
};

export const PACKAGE_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'package-overview',
    title: 'AI packages',
    body: 'An AI package tells an actor what to do: travel, sandbox, sit, sleep, follow and so on. It has a schedule for when it runs, a location and target, conditions that decide whether it can run, and a tree of steps. A package template is a package other packages are built from.',
    related: ['package-schedule', 'package-procedure'],
  },
  {
    id: 'package-schedule',
    title: 'Package schedule',
    body: 'Month, day of week, day of month, hour and minute choose when the package starts. Any means no limit. Duration is how long it runs, in minutes. A package with a schedule only runs when its conditions also hold.',
    related: ['package-overview'],
  },
  {
    id: 'package-procedure',
    title: 'Procedure tree',
    body: 'The procedure tree is the list of steps. A branch runs its steps in order, all at once, or at random. A leaf is one step such as Travel or Sandbox. You can add a step under a branch and remove any step or branch except the top one; a branch goes with every step under it. Save the plugin to keep the change.',
    related: ['package-overview'],
  },
  {
    id: 'package-fragment',
    title: 'Package fragments',
    body: 'Small Papyrus functions that run when the package begins, ends or changes on an actor. All three live in one script that extends Package. Write the code as the body of the function: akActor is the actor running the package. Reach the quest with GetOwningQuest(), or name a quest script type as kmyQuest and use kmyQuest. The editor checks and compiles the script, writes the .psc and .pex files into the output folder and binds the fragment to the package. Save the plugin to keep the change, and save before you write fragments for another record, because one fragment script is staged at a time. Scripts that GardenTools did not write are left alone.',
    related: ['package-overview'],
  },
];
