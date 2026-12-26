import { describe, expect, it } from 'vitest';
import { adaptQuestFragments, adaptQuestStructureFallback } from './rpcCompatQuest';
import { resolveCompatCall } from './rpcCompatRoutes';

describe('quest replies from the Rust host', () => {
  it('lowercases the alias kind the editor compares against', () => {
    const json = adaptQuestStructureFallback('GetQuestAliases', { aliases: [{ id: 0, kind: 'Reference' }] });
    expect(JSON.parse(json as string).aliases).toEqual([{ id: 0, kind: 'reference' }]);
  });

  it('turns the fragment report into one binding per row', () => {
    const json = adaptQuestFragments({ fragmentScript: 'QF_A', unsupported: [],
      fragments: [{ stage: 10, stageIndex: 0, script: 'QF_A', function: 'Fragment_10' }] });
    expect(JSON.parse(json as string)).toEqual([{ stage: 10, function: 'Fragment_10', fragmentScript: 'QF_A' }]);
  });

  it.each([
    'SetQuestStages', 'SetQuestObjectives', 'SetQuestAliases', 'MoveScenePhase', 'MoveSceneAction',
    'GetConditionsAt', 'SetConditionsAt', 'GetConditionFunctions', 'GetConditionRunOnTypes',
    'GetConditionFunctionParams', 'CheckQuest', 'GetQuestScript',
  ])(
    'routes backend.%s to the quest host', method => {
      const args = ['Mod.esp', '000800:Mod.esp', '[]'];
      expect(resolveCompatCall('backend', method, args)).toEqual({ kind: 'call', target: 'quest', method, args });
    });
});
