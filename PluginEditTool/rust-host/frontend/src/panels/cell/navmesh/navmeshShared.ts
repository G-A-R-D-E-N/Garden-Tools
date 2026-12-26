import type { Dispatch, SetStateAction } from 'react';
import type { GenerateSettings, NavmeshEntry, NavmeshProblem } from './navmeshApi';
import type { NavSelection } from './navmeshBuffers';
import type { NavModel } from './navmeshModel';

export type { GenerateSettings } from './navmeshApi';

export type NavTool = 'vertex' | 'edge' | 'triangle' | 'add';

export interface NavmeshController {
  readOnly?: boolean;
  active: boolean;
  tool: NavTool;
  navmeshes: NavmeshEntry[];
  current: string | null;
  master: boolean;
  model: NavModel | null;
  selection: NavSelection;
  dirty: boolean;
  busy: boolean;
  message: string;
  problems: NavmeshProblem[];
  settings: GenerateSettings;
  confirmDelete: boolean;
  canUndo: boolean;
  canRedo: boolean;
  setActive: Dispatch<SetStateAction<boolean>>;
  setTool: Dispatch<SetStateAction<NavTool>>;
  setSettings: Dispatch<SetStateAction<GenerateSettings>>;
  choose: (key: string) => void;
  undo: () => void;
  redo: () => void;
  makeTriangleFromSelection: () => void;
  deleteSelection: () => void;
  flipSelectedEdge: () => void;
  togglePreferredSelection: () => void;
  save: () => Promise<boolean>;
  discard: () => void;
  create: () => void;
  generate: () => void;
  dropToGround: () => void;
  selectedCover: boolean | null;
  toggleCoverSelectedEdge: () => void;
  findCover: () => void;
  finalize: () => void;
  check: () => void;
  audit: () => void;
  removeNavmesh: () => void;
  selectProblem: (p: NavmeshProblem) => void;
}
