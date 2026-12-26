import { afterEach, describe, expect, it, vi } from 'vitest';
import editorSchemas from '../../../../../Radicle/schema/fallout4/editor_schemas.json';
import {
  fo4SchemaTables,
  getFo4SchemaLoadError,
  isCellFlagsSchemaLoaded,
  isFo4SchemasLoaded,
  loadFo4Schemas,
  resetFo4Schemas,
  setFo4Schemas,
  type Fo4SchemaTables,
} from './fo4Schema';
import { REPLY_FLAGS } from '../Editors/dialogue/dialogueModel';
import {
  ALIAS_KINDS,
  LOG_ENTRY_FLAG_OPTIONS,
  OBJECTIVE_FLAG_OPTIONS,
  STAGE_FLAG_OPTIONS,
} from '../Editors/quest/questModel';
import {
  ACTION_FLAGS,
  ACTION_TYPES,
  ACTOR_BEHAVIOR_FLAGS,
  ACTOR_FLAGS,
  PHASE_FLAGS,
  SCENE_FLAGS,
} from '../Editors/scene/sceneModel';
import { PARENT_FLAGS, WORLD_FLAGS } from '../panels/cell/edit/worldspaceFlags';
import { OBJECT_FLAGS, REGION_ENTRY_TYPES, SOUND_FLAGS } from '../panels/cell/regions/regionModel';
import {
  CELL_FLAGS,
  LIGHTING_INHERIT_FLAGS,
  RECORD_FLAGS,
  unknownFlagBits,
  withUnknownBits,
} from '../util/cellPropertyValues';

describe('fo4Schema RPC hydration', () => {
  afterEach(() => {
    setFo4Schemas(editorSchemas as Fo4SchemaTables);
  });

  it('starts empty when reset and hydrates all six frontend modules from GetSchemaTables once', async () => {
    resetFo4Schemas();
    expect(REPLY_FLAGS).toHaveLength(0);
    expect(STAGE_FLAG_OPTIONS).toHaveLength(0);
    expect(ACTION_TYPES).toHaveLength(0);
    expect(WORLD_FLAGS).toHaveLength(0);
    expect(REGION_ENTRY_TYPES).toHaveLength(0);
    expect(CELL_FLAGS).toHaveLength(0);
    expect(isFo4SchemasLoaded()).toBe(false);
    expect(isCellFlagsSchemaLoaded()).toBe(false);
    expect(unknownFlagBits(0x0002)).toBe(0);
    expect(withUnknownBits(0x0002, 0)).toBe(0x0002);

    const getSchemaTables = vi.fn(async () => JSON.stringify(editorSchemas));
    await loadFo4Schemas({ GetSchemaTables: getSchemaTables });
    await loadFo4Schemas({ GetSchemaTables: getSchemaTables });

    expect(getSchemaTables).toHaveBeenCalledTimes(1);
    expect(REPLY_FLAGS).toHaveLength(6);
    expect(STAGE_FLAG_OPTIONS).toHaveLength(3);
    expect(LOG_ENTRY_FLAG_OPTIONS).toHaveLength(2);
    expect(OBJECTIVE_FLAG_OPTIONS).toHaveLength(2);
    expect(ALIAS_KINDS).toEqual(['reference', 'location', 'collection']);
    expect(ACTION_TYPES).toHaveLength(7);
    expect(ACTION_FLAGS).toHaveLength(17);
    expect(PHASE_FLAGS).toHaveLength(3);
    expect(ACTOR_FLAGS).toHaveLength(4);
    expect(ACTOR_BEHAVIOR_FLAGS).toHaveLength(8);
    expect(SCENE_FLAGS).toHaveLength(10);
    expect(WORLD_FLAGS).toHaveLength(7);
    expect(PARENT_FLAGS).toHaveLength(6);
    expect(REGION_ENTRY_TYPES).toHaveLength(6);
    expect(SOUND_FLAGS).toHaveLength(4);
    expect(OBJECT_FLAGS).toHaveLength(8);
    expect(CELL_FLAGS).toHaveLength(12);
    expect(RECORD_FLAGS).toHaveLength(4);
    expect(LIGHTING_INHERIT_FLAGS).toHaveLength(11);
    expect(isFo4SchemasLoaded()).toBe(true);
    expect(isCellFlagsSchemaLoaded()).toBe(true);
    expect(unknownFlagBits(0x0002)).toBe(0);
    expect(fo4SchemaTables.cellFlags[0]).toEqual({ bit: 1, label: 'Interior', locked: true });
    expect(getFo4SchemaLoadError()).toBeNull();
  });

  it('logs and records load errors, then recovers cleanly on retry', async () => {
    resetFo4Schemas();
    const errorSpy = vi.spyOn(console, 'error').mockImplementation(() => {});
    try {
      const failingHost = vi.fn(async () => {
        throw new Error('host offline');
      });
      await loadFo4Schemas({ GetSchemaTables: failingHost });

      expect(errorSpy).toHaveBeenCalled();
      expect(getFo4SchemaLoadError()).toContain('host offline');
      expect(isFo4SchemasLoaded()).toBe(false);
      expect(isCellFlagsSchemaLoaded()).toBe(false);
      expect(CELL_FLAGS).toHaveLength(0);
      expect(unknownFlagBits(0x0002)).toBe(0);
      expect(withUnknownBits(0x0002, 0)).toBe(0x0002);

      const recoveringHost = vi.fn(async () => JSON.stringify(editorSchemas));
      await loadFo4Schemas({ GetSchemaTables: recoveringHost });

      expect(recoveringHost).toHaveBeenCalledTimes(1);
      expect(getFo4SchemaLoadError()).toBeNull();
      expect(isFo4SchemasLoaded()).toBe(true);
      expect(isCellFlagsSchemaLoaded()).toBe(true);
      expect(CELL_FLAGS).toHaveLength(12);
    } finally {
      errorSpy.mockRestore();
    }
  });

  it('keeps cell flag schema unready and preserves named flags when cellFlags is empty', () => {
    setFo4Schemas({ ...(editorSchemas as Fo4SchemaTables), cellFlags: [] });
    expect(isFo4SchemasLoaded()).toBe(true);
    expect(isCellFlagsSchemaLoaded()).toBe(false);
    expect(unknownFlagBits(0x0002)).toBe(0);
    expect(withUnknownBits(0x0002, 0)).toBe(0x0002);
  });
});
