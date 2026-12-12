import { BUG_REPORT_URL, LOG_PATH_WINDOWS } from '../Shell/HelpModal';
import { HELP_SHORTCUTS } from '../Shell/helpShortcuts';
import { CELL_VIEW_HOTKEYS } from '../util/cellViewKeys';

export interface HelpTopic {
  title: string;
  text: string;
}

export const HELP_TOPICS: HelpTopic[] = [
  {
    title: 'Loading your game or modlist',
    text: 'Click Load Game / Mods and pick either your Mod Organizer 2 instance folder (the one holding mods/ and profiles/) or your Fallout 4 game / Data folder.',
  },
  {
    title: 'Edits are in memory until saved',
    text: "Changing a field marks the plugin dirty; use Save on that plugin (or the Spreadsheet's Save Changes) to write it to disk.",
  },
  {
    title: 'Apply Script',
    text: 'Apply Script (Records & Data) runs a JavaScript script over the records of the plugins you pick. It starts in Dry run, so writes are only logged. Stop ends it at once; real writes go through the normal field edit path and stay in memory until you save the plugin.',
  },
  {
    title: 'Favourites',
    text: 'Star a record in the right-hand rail and it appears under FAVOURITES at the top of the Explorer.',
  },
  { title: 'Search', text: 'Search is Ctrl+K, or the box at the top.' },
  {
    title: 'Find Text',
    text: 'Find Text is Ctrl+Shift+F. It searches EditorIDs, names, descriptions and other strings in every record, plus the Papyrus sources, and you can stop it at any time. The References tab on a record groups every cell, quest, leveled list and script that uses it.',
  },
  {
    title: 'When something looks wrong',
    text: `The log is at ${LOG_PATH_WINDOWS} on Windows. A failed scan says it failed, and an empty References tab means nothing references the record. Report a bug at ${BUG_REPORT_URL} and attach the log file.`,
  },
  {
    title: 'Keyboard shortcuts',
    text: HELP_SHORTCUTS.map(s => `${s.keys}: ${s.action}`).join('. '),
  },
  {
    title: 'Cell viewport hotkeys',
    text: `Cell editor, click the viewport first. ${CELL_VIEW_HOTKEYS.map(s => `${s.keys}: ${s.action}`).join('. ')}`,
  },
];
