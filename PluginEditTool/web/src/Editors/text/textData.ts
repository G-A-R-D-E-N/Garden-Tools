import type { HelpTopic } from '../help/helpTopic';
import { matching, oneOf, startsWith, type Hints, type Section } from '../record/recordModel';

export const TEXT_TYPES = ['MESG', 'BOOK', 'NOTE', 'TERM'] as const;
export type TextType = (typeof TEXT_TYPES)[number];

export const TEXT_NAMES: Record<TextType, string> = { MESG: 'Message', BOOK: 'Book', NOTE: 'Holotape', TERM: 'Terminal' };

export const MESSAGE_BOX_BIT = 1;

export const buttonConditionsPath = (index: number) => `Menu Buttons[${index}].Conditions`;
export const bodyConditionsPath = (index: number) => `Body Text[${index}].Conditions`;
export const itemConditionsPath = (index: number) => `Menu Items[${index}].Conditions`;

export const TERMINAL_ITEM_TYPES: Record<number, string> = {
  4: 'Submenu: open another terminal',
  5: 'Submenu: return to the top level',
  6: 'Submenu: redraw this menu',
  8: 'Show text',
  16: 'Show image',
};

export const HOLOTAPE_TARGETS: Record<string, { base: string; label: string; note: string }> = {
  '0': { base: 'SoundTarget', label: 'Sound', note: 'The sound descriptor the holotape plays.' },
  '1': { base: 'VoiceTarget', label: 'Scene', note: 'The scene the holotape plays, usually a recorded voice log.' },
  '2': { base: 'ProgramFile', label: 'Program file', note: 'The Flash program the Pip-Boy runs, a .swf file under Interface\\Programs.' },
  '3': { base: 'TerminalTarget', label: 'Terminal', note: 'The terminal menu the Pip-Boy shows.' },
};

const MODEL = matching(/^(Model|Bound|MaterialSwap|ColorRemapping|PreviewTransform)/);
const NAME_HINT = { label: 'Name', prose: true };

export const TEXT_LAYOUTS: Record<TextType, { sections: Section[]; hints: Hints }> = {
  MESG: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'Full', 'Name', 'ShortTitle', 'UnusedIcon', 'OwnerQuest', 'Flags', 'DisplayTime', 'SWF') },
      { id: 'text', title: 'Text', hint: 'What the player reads. The preview shows the message as a box or as a corner notification.',
        match: oneOf('Description'), custom: true },
      { id: 'buttons', title: 'Buttons', hint: 'A message box shows one button for each row. Show() in a script returns the number of the button picked, counting from 0.',
        match: oneOf('ButtonText'), custom: true },
    ],
    hints: {
      Full: { label: 'Title', prose: true },
      Description: { label: 'Message text', prose: true, long: true },
      ButtonText: { label: 'Button text', prose: true },
      OwnerQuest: { label: 'Owner quest' },
      DisplayTime: { label: 'Display time (seconds)', note: 'How long a notification stays on screen. A message box waits for a button instead.' },
      SWF: { label: 'Menu file (.swf)' },
    },
  },
  BOOK: {
    sections: [
      { id: 'general', title: 'General', match: oneOf(
        'EDID', 'Full', 'Name', 'Description', 'Value', 'Weight', 'Flags', 'Teaches', 'Icon', 'MessageIcon', 'InventoryArt',
        'FeaturedItemMessage', 'PickUpSound', 'PutDownSound') },
      { id: 'text', title: 'Book text', hint: 'The pages the player reads. The preview draws the formatting tags the game understands.',
        match: oneOf('BookText', 'TextOffsetX', 'TextOffsetY'), custom: true },
      { id: 'model', title: 'Model', match: MODEL },
      { id: 'destruction', title: 'Destruction', match: startsWith('Destruction') },
    ],
    hints: {
      Full: NAME_HINT,
      Description: { label: 'Description', prose: true, long: true },
      BookText: { label: 'Book text', prose: true, long: true },
      Teaches: { note: 'What reading the book gives, when the matching flag is set: a skill, a spell or a perk.' },
      FeaturedItemMessage: { label: 'Featured item message' },
    },
  },
  NOTE: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'Full', 'Name', 'Value', 'Weight', 'Icon', 'PickUpSound', 'PutDownSound') },
      { id: 'holotape', title: 'Holotape', hint: 'What playing the holotape does, and the record or file it plays.',
        match: oneOf('Type', 'SoundTarget', 'VoiceTarget', 'TerminalTarget', 'ProgramFile'), custom: true },
      { id: 'model', title: 'Model', match: MODEL },
    ],
    hints: {
      Full: NAME_HINT,
      Icon: { label: 'Inventory image' },
    },
  },
  TERM: {
    sections: [
      { id: 'general', title: 'General', match: oneOf('EDID', 'Full', 'Name', 'Flags', 'HeaderText', 'WelcomeText', 'MarkerColor', 'WorkbenchData', 'BodyTextCount', 'MenuItemCount') },
      { id: 'text', title: 'Screen text', hint: 'The header, the welcome line and the body texts. The game shows the first body text whose conditions pass.',
        match: oneOf('BodyText'), custom: true },
      { id: 'menu', title: 'Menu items', hint: 'Each item the player can pick, what it shows or opens, and the conditions that hide it.',
        match: oneOf('ItemText', 'ItemResponseText', 'ItemType', 'ItemId', 'ItemDisplayText', 'ItemImage', 'ItemSubmenu'), custom: true },
      { id: 'fragments', title: 'Fragments', hint: 'Papyrus code that runs when the player picks a menu item.', match: () => false, custom: true },
      { id: 'holotapes', title: 'Holotapes', hint: 'Holotapes the terminal holds for the player to take.', match: oneOf('HolotapeTotal', 'Holotapes', 'Holotape', 'HolotapeCount'), custom: true },
      { id: 'markers', title: 'Markers', match: matching(/^(ActiveMarkers|Marker)/) },
      { id: 'properties', title: 'Properties', match: oneOf('Properties', 'PropertyActorValue') },
      { id: 'model', title: 'Model', match: MODEL },
    ],
    hints: {
      Full: NAME_HINT,
      Flags: { label: 'Flags' },
    },
  },
};

export const TEXT_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'text-message',
    title: 'Messages',
    body: 'A message is text a script shows with Show(). With the Message Box flag it opens a box in the middle of the screen and waits for a button. Without it the text shows as a notification in the corner for the display time. Text such as <Alias=Player> is filled in by the game when the message is shown.',
    related: ['text-buttons'],
  },
  {
    id: 'text-buttons',
    title: 'Message buttons',
    body: 'Each button has its text and its own conditions. A button whose conditions fail is hidden. Adding or removing a button writes the whole list again, keeps the conditions of the buttons that stay, and turns on the Message Box flag, because only a message box shows buttons.',
    related: ['text-message'],
  },
  {
    id: 'text-book',
    title: 'Book text',
    body: 'Book text takes a few formatting tags: <p align="center">, <br>, <b>, <i>, <u>, <font size="20" color="#ff0000" face="$HandwrittenFont">, <img src="img://..."> and [pagebreak]. The preview draws them, shows an image as its file name, and lists tags it does not know.',
    related: ['text-holotape'],
  },
  {
    id: 'text-holotape',
    title: 'Holotapes',
    body: 'A holotape plays a sound, a scene, a program or a terminal menu when the player plays it in the Pip-Boy. The type decides which one. Changing the type keeps the old target in the record, so choose a new target after changing it.',
    related: ['text-book', 'text-terminal'],
  },
  {
    id: 'text-terminal',
    title: 'Terminals',
    body: 'A terminal shows its header and welcome line, then the first body text whose conditions pass, then its menu items. An item can show text, show an image, open another terminal or go back. Adding, removing or moving a body text or item writes the whole list again and keeps the conditions of every row with that row.',
    related: ['text-holotape', 'text-terminal-fragment'],
  },
  {
    id: 'text-terminal-fragment',
    title: 'Terminal fragments',
    body: 'A small Papyrus function that runs when the player picks a menu item. Each item can have one, and all of a terminal\'s fragments live in one script that extends Terminal. Write the code as the body of the function: akTerminalRef is the terminal the player is using. Terminals have no owning quest, so there is no kmyQuest. The editor checks and compiles the script, writes the .psc and .pex files into the output folder and binds the fragment to the item ID. Save the plugin to keep the change, and save before you write fragments for another record, because one fragment script is staged at a time. Removing a menu item leaves its fragment in the script.',
    related: ['text-terminal'],
  },
];
