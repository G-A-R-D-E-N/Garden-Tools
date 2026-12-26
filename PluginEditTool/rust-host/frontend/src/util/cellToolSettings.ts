import { useState } from 'react';
import {
  ANGLE_STEP_DEFAULT, ANGLE_STEP_MAX, ANGLE_STEP_MIN, GRID_SIZE_DEFAULT, GRID_SIZE_MAX, GRID_SIZE_MIN, type GizmoSpace,
} from './cellSnap';

export interface CellToolSettings {
  snapGrid: boolean;
  gridSize: number;
  snapAngle: boolean;
  angleStep: number;
  space: GizmoSpace;
  collision: boolean;
  lightRadius: boolean;
  water: boolean;
  borders: boolean;
  worldRange: number;
  distantLand: boolean;
  navmesh: boolean;
}

export type CellToolFlag = 'snapGrid' | 'snapAngle' | 'collision' | 'lightRadius' | 'water' | 'borders' | 'distantLand' | 'navmesh';

export const WORLD_RANGE_MIN = 0;
export const WORLD_RANGE_MAX = 4;
export const WORLD_RANGE_DEFAULT = 1;

export const CELL_TOOL_STORAGE_KEY = 'fo4ide.cell.tools.v1';

export const DEFAULT_CELL_TOOLS: CellToolSettings = {
  snapGrid: false,
  gridSize: GRID_SIZE_DEFAULT,
  snapAngle: false,
  angleStep: ANGLE_STEP_DEFAULT,
  space: 'world',
  collision: false,
  lightRadius: false,
  water: true,
  borders: true,
  worldRange: WORLD_RANGE_DEFAULT,
  distantLand: true,
  navmesh: true,
};

const clampNumber = (value: unknown, min: number, max: number, fallback: number): number =>
  typeof value === 'number' && Number.isFinite(value) ? Math.min(max, Math.max(min, value)) : fallback;

export function parseCellToolSettings(stored: string | null): CellToolSettings {
  let raw: Record<string, unknown> = {};
  try {
    const parsed: unknown = stored === null ? null : JSON.parse(stored);
    if (typeof parsed === 'object' && parsed !== null) raw = parsed as Record<string, unknown>;
  } catch {
    raw = {};
  }
  const flag = (key: CellToolFlag): boolean => typeof raw[key] === 'boolean' ? raw[key] as boolean : DEFAULT_CELL_TOOLS[key];
  return {
    snapGrid: flag('snapGrid'),
    gridSize: clampNumber(raw.gridSize, GRID_SIZE_MIN, GRID_SIZE_MAX, GRID_SIZE_DEFAULT),
    snapAngle: flag('snapAngle'),
    angleStep: clampNumber(raw.angleStep, ANGLE_STEP_MIN, ANGLE_STEP_MAX, ANGLE_STEP_DEFAULT),
    space: raw.space === 'local' ? 'local' : 'world',
    collision: flag('collision'),
    lightRadius: flag('lightRadius'),
    water: flag('water'),
    borders: flag('borders'),
    worldRange: Math.round(clampNumber(raw.worldRange, WORLD_RANGE_MIN, WORLD_RANGE_MAX, WORLD_RANGE_DEFAULT)),
    distantLand: flag('distantLand'),
    navmesh: flag('navmesh'),
  };
}

export function withToolValue<K extends keyof CellToolSettings>(
  settings: CellToolSettings, key: K, value: CellToolSettings[K],
): CellToolSettings {
  return parseCellToolSettings(JSON.stringify({ ...settings, [key]: value }));
}

function readStored(): CellToolSettings {
  try {
    return parseCellToolSettings(localStorage.getItem(CELL_TOOL_STORAGE_KEY));
  } catch {
    return parseCellToolSettings(null);
  }
}

export function useCellToolSettings(): [CellToolSettings, (next: CellToolSettings) => void] {
  const [settings, setSettings] = useState<CellToolSettings>(readStored);
  const update = (next: CellToolSettings) => {
    setSettings(next);
    try {
      localStorage.setItem(CELL_TOOL_STORAGE_KEY, JSON.stringify(next));
    } catch {
      return;
    }
  };
  return [settings, update];
}
