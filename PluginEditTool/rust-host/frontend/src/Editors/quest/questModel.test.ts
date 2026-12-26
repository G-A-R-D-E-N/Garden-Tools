import { expect, it, vi, describe } from 'vitest';
import type { Backend } from '../../core/backend';
import {
  writeAliases, aliasesJson, parseAliases, parseStages, stagesJson, type QuestStage, afterTextEdit, objectivesJson,
  parseObjectives, renumberObjective, buildFlowChart, type FlowArrow, type FlowChart, parseStageJumps, readFragments,
  type QuestObjective, addStageAfter, nextStageNumber, removeStage, setOutcome, setStageText, readQuestScope,
  type QuestSnapshot, type ScopeKind, localFindings, nativeFindings, parseCheckRows, type CheckFinding,
  type QuestAlias,
} from './questModel';

describe('questModel.aliases', () => {
  it('Detects: a collection alias row that carries entries parses to its entries, so the editor shows the real entry count', () => {
    const [alias] = parseAliases({
      aliases: [{ kind: 'collection', entries: [{ id: 4, maxInitialFillCount: 2 }, { id: 5 }] }],
    });
    expect(alias.kind).toBe('collection');
    expect(alias.id).toBe(4);
    expect(alias.collectionEntries).toEqual([
      { id: 4, maxInitialFillCount: 2 },
      { id: 5, maxInitialFillCount: null },
    ]);
  });

  it('Detects: a collection alias row that still uses the old collectionEntries key parses to its entries', () => {
    const [alias] = parseAliases({
      aliases: [{ kind: 'collection', id: 7, collectionEntries: [{ id: 7, maxInitialFillCount: 1 }] }],
    });
    expect(alias.id).toBe(7);
    expect(alias.collectionEntries).toEqual([{ id: 7, maxInitialFillCount: 1 }]);
  });

  it('Detects: aliasesJson and writeAliases send entries for a collection alias and no id, flags or fill keys', async () => {
    const aliases = parseAliases({
      aliases: [{ kind: 'collection', entries: [{ id: 4, maxInitialFillCount: 2 }, { id: 5 }] }],
    });
    const expected = [{
      kind: 'collection',
      entries: [{ id: 4, maxInitialFillCount: 2 }, { id: 5 }],
      name: null,
    }];
    expect(JSON.parse(aliasesJson(aliases))).toEqual(expected);

    const SetQuestAliases = vi.fn<(...args: string[]) => Promise<string>>(async () => 'ok');
    await writeAliases({ SetQuestAliases } as unknown as Backend, 'Patch.esp', '000800:Patch.esp', aliases);
    expect(SetQuestAliases).toHaveBeenCalledWith('Patch.esp', '000800:Patch.esp', JSON.stringify(expected));
  });

  it('Detects: a reference alias read with the getter-only extra keys sends only kind, id, flags and name, so the native setter can keep the rest', () => {
    const aliases = parseAliases({
      aliases: [{
        kind: 'reference',
        id: 0,
        name: 'Courier',
        flags: 0,
        keywords: ['000100:Patch.esp'],
        items: [{ item: '000200:Patch.esp', count: 1 }],
        conditions: [],
        forceIntoAlias: null,
        closestToAlias: null,
        uniqueActor: '000900:Patch.esp',
      }],
    });
    expect(JSON.parse(aliasesJson(aliases))).toEqual([{ kind: 'reference', id: 0, flags: 0, name: 'Courier', conditions: [] }]);
  });

  it('Detects: a reference alias whose conditions could not be read sends no conditions key, so native carries the previous run', () => {
    const aliases = parseAliases({ aliases: [{ kind: 'reference', id: 0, name: 'Courier', flags: 0 }] });
    expect(aliases[0].conditionsUnreadable).toBe(true);
    expect(JSON.parse(aliasesJson(aliases))).toEqual([{ kind: 'reference', id: 0, flags: 0, name: 'Courier' }]);
  });

  it('Detects: clearing a location alias flags and name sends null, so the native setter clears them instead of keeping the old values', () => {
    const aliases = parseAliases({ aliases: [{ kind: 'location', id: 3, name: '', flags: null }] });
    expect(JSON.parse(aliasesJson(aliases))).toEqual([{ kind: 'location', id: 3, flags: null, name: null }]);
  });
});

describe('questModel.conditions', () => {
  const condition = (value: number) => ({
    function: 'GetIsID',
    operator: '==',
    param1: '000800:Patch.esp',
    value,
    _native: { ctda: Array.from({ length: 32 }, (_, byte) => byte), cis1: null, cis2: null },
  });

  it('Detects: stagesJson sends the loaded conditions unchanged, including each _native object', () => {
    const conditions = [
      condition(1),
      { ...condition(0), _native: { ctda: Array.from({ length: 32 }, () => 0), cis1: 'KeywordOne', cis2: null } },
    ];
    const stages = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [
      { logText: 'Start', note: 'n1', flags: 0, conditions },
    ] }] });
    const sent = JSON.parse(stagesJson(stages));
    expect(sent[0].logEntries[0].conditions).toEqual(conditions);
  });

  it('Detects: a log entry added in the editor sends conditions as an empty array', () => {
    const stages: QuestStage[] = [{ index: 10, flags: 0, logEntries: [
      { logText: 'Old', note: '', flags: 0, conditions: [condition(1)] },
      { logText: 'New', note: '', flags: 0 },
    ] }];
    const sent = JSON.parse(stagesJson(stages));
    expect(sent[0].logEntries[0].conditions).toEqual([condition(1)]);
    expect(sent[0].logEntries[1].conditions).toEqual([]);
  });

  it('Detects: deleting a log entry drops only its conditions, and the entries that stay keep their own', () => {
    const [loaded] = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [
      { logText: 'A', note: '', flags: 0, conditions: [condition(1)] },
      { logText: 'B', note: '', flags: 0, conditions: [condition(2)] },
      { logText: 'C', note: '', flags: 0, conditions: [condition(3)] },
    ] }] });
    const afterDelete = [{ ...loaded, logEntries: loaded.logEntries.filter((_, at) => at !== 1) }];
    const sent = JSON.parse(stagesJson(afterDelete));
    expect(sent[0].logEntries.map((entry: { logText: string }) => entry.logText)).toEqual(['A', 'C']);
    expect(sent[0].logEntries[0].conditions).toEqual([condition(1)]);
    expect(sent[0].logEntries[1].conditions).toEqual([condition(3)]);
  });

  it('Detects: a log entry flagged conditionsUnreadable omits the conditions key, so native keeps its conditions by position', () => {
    const stages = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [
      { logText: 'Hard', note: '', flags: 0, conditionsUnreadable: true },
    ] }] });
    const [entry] = JSON.parse(stagesJson(stages))[0].logEntries;
    expect(entry).toEqual({ logText: 'Hard', flags: 0 });
    expect('conditions' in entry).toBe(false);
  });

  it('Detects: a log entry token or a collection flag being dropped on the way back to the host', () => {
    const stages = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [
      { flags: 0, logText: 'Go', note: '', conditionsUnreadable: true, native: 'token' },
    ] }] });
    expect(JSON.parse(stagesJson(stages))[0].logEntries).toEqual([{ flags: 0, logText: 'Go', native: 'token' }]);
    const aliases = parseAliases({ aliases: [{ kind: 'collection', entries: [{ id: 4 }], flags: 2 }] });
    expect(JSON.parse(aliasesJson(aliases))[0].flags).toBe(2);
  });

  it('Detects: parseStages ignores unknown fields without crashing', () => {
    const stages = parseStages({ stages: [{
      index: 10,
      flags: 2,
      startUp: true,
      flagNames: ['Run when the stage starts'],
      futureField: 1,
      logEntries: [{ logText: 'Go', flags: 1, futureEntryField: { nested: true }, conditions: [] }],
    }] });
    expect(stages).toEqual([{ index: 10, flags: 2, logEntries: [{ logText: 'Go', note: '', flags: 1, conditions: [] }] }]);
    expect(() => stagesJson(stages)).not.toThrow();
  });
});

describe('questModel.textMissing', () => {
  it('Detects: a log entry read with logTextId 0 and empty text is saved with logText and logTextId, so native keeps its CNAM', () => {
    const stages = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [{ logText: '', logTextId: 0, flags: 0, conditions: [] }] }] });
    expect(JSON.parse(stagesJson(stages))[0].logEntries[0]).toEqual({ flags: 0, logText: '', logTextId: 0, conditions: [] });
  });

  it('Detects: a log entry with textMissing is saved with textMissing, an empty logText and its logTextId, so native keeps its existing text ID', () => {
    const stages = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [{ logText: null, logTextId: 999, flags: 0, textMissing: true, conditions: [] }] }] });
    expect(JSON.parse(stagesJson(stages))[0].logEntries[0]).toEqual({ flags: 0, logText: '', logTextId: 999, textMissing: true, conditions: [] });
  });

  it('Detects: a log entry with no text ID and empty text sends no logText, so no CNAM is written', () => {
    const stages = parseStages({ stages: [{ index: 10, flags: 0, logEntries: [{ flags: 0, conditions: [] }] }] });
    expect(JSON.parse(stagesJson(stages))[0].logEntries[0]).toEqual({ flags: 0, conditions: [] });
  });

  it('Detects: an objective read with null text and textMissing parses to empty text and sends textMissing, so native keeps its text ID', () => {
    const objectives = parseObjectives({ objectives: [{ index: 10, flags: 0, displayText: null, textMissing: true, targets: [] }] });
    expect(objectives[0].displayText).toBe('');
    expect(JSON.parse(objectivesJson(objectives))[0]).toEqual({ index: 10, flags: 0, displayText: '', targets: [], textMissing: true });
  });

  it('Detects: an objective read with displayTextId 0 and empty text parses without textMissing and sends no textMissing', () => {
    const objectives = parseObjectives({ objectives: [{ index: 10, flags: 0, displayText: '', displayTextId: 0, targets: [] }] });
    expect(objectives[0]).toEqual({ index: 10, flags: 0, displayText: '', targets: [] });
    expect(JSON.parse(objectivesJson(objectives))[0]).toEqual({ index: 10, flags: 0, displayText: '', targets: [] });
  });

  it('Detects: typing text clears textMissing, but clearing the text to empty keeps it so the existing text ID is still kept', () => {
    expect(afterTextEdit({ logText: '', flags: 0, textMissing: true }, 'Typed').textMissing).toBeUndefined();
    expect(afterTextEdit({ logText: '', flags: 0, textMissing: true }, '').textMissing).toBe(true);
  });

  it('Detects: renumbering an objective clears textMissing because the existing text ID belongs to the old number, and keeps it when the number is unchanged', () => {
    const objective = { index: 10, flags: 0, displayText: '', targets: [], textMissing: true };
    expect(renumberObjective(objective, 11)).toEqual({ index: 11, flags: 0, displayText: '', targets: [] });
    expect(renumberObjective(objective, 11).textMissing).toBeUndefined();
    expect(renumberObjective(objective, 10)).toBe(objective);
  });
});

describe('flowChartModel', () => {
  const stage = (index: number, logText = '', flags = 0): QuestStage =>
    ({ index, flags: 0, logEntries: [{ logText, note: '', flags }] });
  const objective = (index: number): QuestObjective => ({ index, flags: 0, displayText: '', targets: [] });
  const stageBox = (chart: FlowChart, index: number) => chart.boxes.find(box => box.id === `stage:${index}`)!;
  const nextLinks = (chart: FlowChart) => chart.arrows
    .filter((arrow: FlowArrow) => arrow.kind === 'next')
    .map(arrow => [arrow.from, arrow.to]);

  it('Detects: a stage gets the Has objective badge only when an objective has the same number, not the same position', () => {
    const chart = buildFlowChart([stage(10), stage(20)], [objective(20)]);
    expect(stageBox(chart, 10).badges).not.toContain('Has objective');
    expect(stageBox(chart, 20).badges).toContain('Has objective');
  });

  it('Detects: a stage whose log entry completes or fails the quest gets its badge and end box, and no next-in-number arrow', () => {
    const chart = buildFlowChart([stage(10, 'The end', 1), stage(20), stage(30, 'Gone', 2)], []);
    expect(stageBox(chart, 10).badges).toContain('Completes quest');
    expect(stageBox(chart, 30).badges).toContain('Fails quest');
    expect(chart.boxes.find(box => box.kind === 'end' && box.stageIndex === 10)?.text).toBe('Completes the quest');
    expect(chart.boxes.find(box => box.kind === 'end' && box.stageIndex === 30)?.text).toBe('Fails the quest');
    expect(chart.arrows.some(arrow => arrow.kind === 'ends' && arrow.from === 'stage:10')).toBe(true);
    expect(nextLinks(chart)).toEqual([['stage:20', 'stage:30']]);
  });

  it('Detects: stages are chained by number, not by the order they are stored in', () => {
    const chart = buildFlowChart([stage(30), stage(10), stage(20)], []);
    expect(nextLinks(chart)).toEqual([['stage:10', 'stage:20'], ['stage:20', 'stage:30']]);
    expect(stageBox(chart, 10).x).toBeLessThan(stageBox(chart, 20).x);
  });

  it('Detects: the box shows the first non-blank journal line, skipping blank lines and blank entries', () => {
    const chart = buildFlowChart([{
      index: 10,
      flags: 0,
      logEntries: [
        { logText: '   ', note: '', flags: 0 },
        { logText: '\n  Find the courier\nSecond line', note: '', flags: 0 },
      ],
    }], []);
    expect(stageBox(chart, 10).text).toBe('Find the courier');
    expect(stageBox(chart, 10).badges).toContain('Has journal text');
  });

  it('Detects: a stage with no journal text and no objective of the same number is drawn as a problem, and a completing stage as an ending', () => {
    const chart = buildFlowChart([stage(10), stage(20, 'Go', 1), stage(30, 'Here')], [objective(30)]);
    expect(stageBox(chart, 10).state).toBe('problem');
    expect(stageBox(chart, 20).state).toBe('ending');
    expect(stageBox(chart, 30).state).toBe('ok');
  });

  const jumpArrows = (chart: FlowChart) => chart.arrows.filter(arrow => arrow.kind === 'jump');
  const jump = (from: number, to: number) => ({ from, to, function: 'Fragment_Stage_0010_Item_00' });

  it('Detects: a script jump draws one arc from the top centre of the source box to the top centre of the target, and moves the box row down to make room', () => {
    const plain = buildFlowChart([stage(10), stage(20), stage(30)], []);
    const chart = buildFlowChart([stage(10), stage(20), stage(30)], [], [jump(10, 30)]);
    const [arc] = jumpArrows(chart);
    expect(arc).toMatchObject({ id: 'jump:10:30', from: 'stage:10', to: 'stage:30', title: 'Script jump: stage 10 sets stage 30' });
    expect(arc.d).toBeDefined();
    expect(arc.x1).toBe(stageBox(chart, 10).x + stageBox(chart, 10).width / 2);
    expect(arc.x2).toBe(stageBox(chart, 30).x + stageBox(chart, 30).width / 2);
    expect(arc.y1).toBe(stageBox(chart, 10).y);
    expect(stageBox(chart, 10).y).toBeGreaterThan(stageBox(plain, 10).y);
    expect(nextLinks(chart)).toEqual([['stage:10', 'stage:20'], ['stage:20', 'stage:30']]);
  });

  it('Detects: a jump to a missing stage or from a stage to itself draws nothing and does not move the box row', () => {
    const chart = buildFlowChart([stage(10), stage(20)], [], [jump(10, 99), jump(77, 10), jump(20, 20)]);
    expect(jumpArrows(chart)).toEqual([]);
    expect(stageBox(chart, 10).y).toBe(stageBox(buildFlowChart([stage(10), stage(20)], []), 10).y);
  });

  it('Detects: the same stage pair listed twice draws a single arc', () => {
    const chart = buildFlowChart([stage(10), stage(20)], [], [jump(10, 20), jump(10, 20)]);
    expect(jumpArrows(chart).map(arrow => arrow.id)).toEqual(['jump:10:20']);
  });

  const curveMidX = (arrow: FlowArrow) => {
    const [x0, , x1, , x2, , x3] = arrow.d!.match(/-?\d+(\.\d+)?/g)!.map(Number);
    return (x0 + 3 * x1 + 3 * x2 + x3) / 8;
  };

  it('Detects: a jump from A to B and a jump from B to A bow to opposite sides, so the two curves do not sit on top of each other', () => {
    const chart = buildFlowChart([stage(10), stage(20)], [], [jump(10, 20), jump(20, 10)]);
    const forward = jumpArrows(chart).find(arrow => arrow.id === 'jump:10:20')!;
    const back = jumpArrows(chart).find(arrow => arrow.id === 'jump:20:10')!;
    expect(forward.d).not.toBe(back.d);
    expect(Math.abs(curveMidX(forward) - curveMidX(back))).toBeGreaterThanOrEqual(10);
  });

  const binding = (stageIndex: number, fn: string) => ({ stage: stageIndex, function: fn, fragmentScript: 'QF_Courier' });
  const scripts = (source: string) => new Map([['QF_Courier', source]]);

  it('Detects: SetStage and SetCurrentStageID in a bound function become jumps from the binding stage, whatever the case', () => {
    const source = 'Function fragment_stage_0010_item_00()\n  setstage( 20 )\n  GetOwningQuest().SetCurrentStageID(30)\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)))
      .toEqual([{ from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' }, { from: 10, to: 30, function: 'Fragment_Stage_0010_Item_00' }]);
  });

  it('Detects: a SetStage in a function that no binding names is not a jump', () => {
    const source = 'Function Helper()\n  SetStage(99)\nEndFunction\nFunction Fragment_Stage_0010_Item_00()\n  SetStage(20)\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)))
      .toEqual([{ from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' }]);
  });

  it('Detects: every SetStage in a bound function is read, including one in a typed Int Function', () => {
    const source = 'Int Function Fragment_Stage_0010_Item_00()\n  SetStage(20)\n  If x\n    SetStage(30)\n  EndIf\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)).map(found => found.to)).toEqual([20, 30]);
  });

  it('Detects: a bound function the source does not define, or a script with no source, yields no jumps', () => {
    const source = 'Function Other()\n  SetStage(20)\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source))).toEqual([]);
    expect(parseStageJumps([binding(10, 'Other')], new Map())).toEqual([]);
  });

  it('Detects: a script whose source cannot be read is skipped, and the other scripts still give their jumps', async () => {
    const backend = {
      GetQuestFragments: async () => JSON.stringify([
        { stage: 10, logEntryIndex: 0, script: 'QF_Courier', function: 'Fragment_Stage_0010_Item_00', fragmentScript: 'QF_Broken' },
        { stage: 20, logEntryIndex: 0, script: 'QF_Courier', function: 'Fragment_Stage_0020_Item_00', fragmentScript: 'QF_Courier' },
      ]),
      GetQuestScript: async (name: string) => {
        if (name === 'QF_Broken') throw new Error('QuestScriptNotFound');
        return JSON.stringify({ script: name, source: 'Function Fragment_Stage_0020_Item_00()\n  SetStage(40)\nEndFunction' });
      },
    };
    expect((await readFragments(backend as unknown as Backend, 'Patch.esp', '000800:Patch.esp')).jumps)
      .toEqual([{ from: 20, to: 40, function: 'Fragment_Stage_0020_Item_00' }]);
  });

  it('Detects: the imports folder is passed to GetQuestScript, so a script written to that folder can be read', async () => {
    const GetQuestScript = vi.fn(async () => JSON.stringify({ source: '' }));
    const backend = {
      GetQuestFragments: async () => JSON.stringify([
        { stage: 10, logEntryIndex: 0, script: 'QF_Courier', function: 'Fragment_Stage_0010_Item_00', fragmentScript: 'QF_Courier' },
      ]),
      GetQuestScript,
    };
    await readFragments(backend as unknown as Backend, 'Patch.esp', '000800:Patch.esp', 'C:/Out');
    expect(GetQuestScript).toHaveBeenCalledWith('QF_Courier', 'C:/Out');
  });

  it('Detects: a SetStage inside a Papyrus line comment or block comment is not a jump', () => {
    const source = 'Function Fragment_Stage_0010_Item_00()\n  ; SetStage(30)\n  ;/ SetStage(40) /;\n  ;/\n  SetStage(50)\n  /;\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source))).toEqual([]);
  });

  it('Detects: a bodiless native declaration does not swallow the bound function that follows it', () => {
    const source = 'Function Native_Helper() global native\nFunction Fragment_Stage_0010_Item_00()\n  SetStage(20)\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)))
      .toEqual([{ from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' }]);
  });

  it('Detects: a semicolon inside a Papyrus string does not drop the rest of its line, so a SetStage after it still counts', () => {
    const source = 'Function Fragment_Stage_0010_Item_00()\n  Debug.Trace("Courier; done") SetStage(20)\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)))
      .toEqual([{ from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' }]);
  });

  it('Detects: an escaped quote inside a Papyrus string does not end the string early, so a semicolon after it does not drop the SetStage after it', () => {
    const source = 'Function Fragment_Stage_0010_Item_00()\n  Debug.Trace("a \\"; b") SetStage(20)\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)))
      .toEqual([{ from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' }]);
  });

  it('Detects: a semicolon-slash inside a Papyrus string does not open a block comment that hides the SetStage after it', () => {
    const source = 'Function Fragment_Stage_0010_Item_00()\n  Debug.Trace("see ;/ here")\n  SetStage(20)\n  ;/ note /;\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source)))
      .toEqual([{ from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' }]);
  });

  it('Detects: a SetStage written inside a Papyrus string is not a jump', () => {
    const source = 'Function Fragment_Stage_0010_Item_00()\n  Debug.Trace("SetStage(40)")\nEndFunction';
    expect(parseStageJumps([binding(10, 'Fragment_Stage_0010_Item_00')], scripts(source))).toEqual([]);
  });
});

describe('flowChartEdits', () => {
  const stage = (index: number, logEntries: QuestStage['logEntries'] = []): QuestStage => ({ index, flags: 0, logEntries });
  const numbers = (stages: QuestStage[]) => stages.map(item => item.index);

  it('Detects: adding a step after the last stage never reuses an existing stage number', () => {
    expect(nextStageNumber([stage(10), stage(20)], 20)).toBe(30);
    expect(numbers(addStageAfter([stage(10), stage(20)], 20))).toEqual([10, 20, 30]);
    expect(nextStageNumber([stage(10), stage(30)], 10)).toBe(20);
  });

  it('Detects: when stage plus 10 is taken, the new step takes the free number between it and the next stage, or else the highest plus 10', () => {
    expect(nextStageNumber([stage(10), stage(20), stage(30)], 10)).toBe(15);
    expect(nextStageNumber([stage(10), stage(11), stage(20)], 10)).toBe(30);
  });

  it('Detects: removing a stage leaves the other stages exactly as they were', () => {
    const kept = stage(10, [{ logText: 'Keep me', note: 'For the CK', flags: 1 }]);
    const last = stage(30);
    const result = removeStage([kept, stage(20), last], 20);
    expect(result).toEqual([kept, last]);
    expect(result[0]).toBe(kept);
  });

  it('Detects: setting an outcome writes only its bit on the first log entry, keeps other flag bits, and creates the entry when there is none', () => {
    const second = { logText: 'Later', note: '', flags: 0 };
    const stages = [stage(10, [{ logText: 'Find it', note: '', flags: 6 }, second])];
    const completed = setOutcome(stages, 10, 1, true);
    expect(completed[0].logEntries[0].flags).toBe(7);
    expect(completed[0].logEntries[1]).toBe(second);
    expect(setOutcome([stage(10)], 10, 2, true)[0].logEntries).toEqual([{ logText: '', note: '', flags: 2 }]);
  });

  it('Detects: clearing an outcome removes that flag from every log entry, so a flag on a later entry cannot survive an uncheck', () => {
    const stages = [stage(10, [{ logText: 'A', note: '', flags: 7 }, { logText: 'B', note: '', flags: 9 }])];
    expect(setOutcome(stages, 10, 1, false)[0].logEntries.map(entry => entry.flags)).toEqual([6, 8]);
  });

  it('Detects: checking then unchecking an outcome on a stage with no log entry leaves no empty log entry behind', () => {
    const checked = setOutcome([stage(10)], 10, 1, true);
    expect(setOutcome(checked, 10, 1, false)[0].logEntries).toEqual([]);
  });

  it('Detects: unchecking the only flag of a saved log entry keeps the entry, so its hidden members are not deleted', () => {
    const saved = { logText: '', note: '', flags: 1, conditions: [], native: 'token' };
    expect(setOutcome([stage(10, [saved])], 10, 1, false)[0].logEntries).toEqual([{ ...saved, flags: 0 }]);
  });

  it('Detects: editing journal text keeps the first entry note and flags', () => {
    const stages = [stage(10, [{ logText: 'Old', note: 'For the CK', flags: 2 }])];
    expect(setStageText(stages, 10, 'New text')[0].logEntries).toEqual([{ logText: 'New text', note: 'For the CK', flags: 2 }]);
  });

  it('Detects: editing journal text changes the entry the box shows, not a blank first entry', () => {
    const stages = [stage(10, [
      { logText: '   ', note: 'a', flags: 0 },
      { logText: 'Second', note: 'b', flags: 2 },
    ])];
    expect(setStageText(stages, 10, 'New')[0].logEntries).toEqual([
      { logText: '   ', note: 'a', flags: 0 },
      { logText: 'New', note: 'b', flags: 2 },
    ]);
  });
});

describe('questChecks', () => {
  const PLUGIN = 'Patch.esp';
  const QUEST = '000800:Patch.esp';
  const BRANCH = '000810:Patch.esp';
  const INFO = '000812:Patch.esp';
  const SCENE = '000900:Patch.esp';
  const OTHER_SCENE = '000901:Patch.esp';
  const VENDOR_SCENE = '000902:Other.esp';
  const OTHER_QUEST = '000999:Patch.esp';

  const stage = (index: number, logText: string, logFlags = 0): QuestStage =>
    ({ index, flags: 0, logEntries: [{ logText, note: '', flags: logFlags }] });
  const objective = (index: number, aliasIds: number[]): QuestObjective =>
    ({ index, flags: 0, displayText: `Objective ${index}`, targets: aliasIds.map(id => ({ alias: id, aliasName: '', flags: 0 })) });
  const alias = (id: number): QuestAlias => ({ id, kind: 'reference', name: `Alias ${id}`, flags: 0, collectionEntries: [] });
  const clean = (changes: Partial<QuestSnapshot> = {}): QuestSnapshot => ({
    stages: [stage(10, 'Find the courier'), stage(20, 'Done', 1)],
    objectives: [objective(10, [0])],
    aliases: [alias(0)],
    jumps: [],
    fragmentScripts: [{ name: 'QF_Courier', parses: true }],
    ...changes,
  });
  const lines = (findings: CheckFinding[]) => findings.map(finding => `${finding.severity}: ${finding.message}`);

  it('Detects: a clean quest gives no findings, so the check does not invent problems for a quest that works', () => {
    expect(localFindings(clean())).toEqual([]);
  });

  it('Detects: a quest where no stage completes or fails it is warned, and a stage that only fails it is enough', () => {
    expect(lines(localFindings(clean({ stages: [stage(10, 'Find the courier')] })))).toEqual([
      'warning: No stage completes or fails the quest, so the quest can never finish.',
    ]);
    expect(localFindings(clean({ stages: [stage(10, 'Find the courier'), stage(20, 'Gone', 2)] }))).toEqual([]);
    expect(lines(localFindings(clean({ stages: [], objectives: [], jumps: [] })))).not.toContain(
      'warning: No stage completes or fails the quest, so the quest can never finish.');
  });

  it('Detects: a stage with no journal text and no objective of its number is flagged, and an objective of its number clears it', () => {
    const findings = localFindings(clean({
      stages: [stage(10, 'Find the courier'), stage(20, 'Done', 1), stage(30, ''), stage(40, '')],
      objectives: [objective(10, [0]), objective(40, [0])],
    }));
    expect(lines(findings)).toEqual(['warning: Stage 30 has no journal text and no objective with its number.']);
    expect(findings[0]).toMatchObject({ pane: 'stages', stage: 30 });
  });

  it('Detects: an objective whose number matches no stage is warned, so the mismatch is not missed', () => {
    expect(lines(localFindings(clean({ objectives: [objective(10, [0]), objective(50, [0])] }))))
      .toEqual(['warning: Objective 50 has no stage with the same number.']);
  });

  it('Detects: an objective that targets a missing alias is an error, reported once for each missing alias id', () => {
    expect(lines(localFindings(clean({ objectives: [objective(10, [0, 7, 7, 9])] })))).toEqual([
      'error: Objective 10 points at alias 7, which does not exist.',
      'error: Objective 10 points at alias 9, which does not exist.',
    ]);
  });

  it('Detects: two stages with the same number are reported as an error instead of passing silently', () => {
    expect(lines(localFindings(clean({ stages: [stage(10, 'Find the courier'), stage(10, 'Again', 1)] }))))
      .toEqual(['error: Two or more stages use the number 10.']);
  });

  it('Detects: a script jump to a stage that does not exist is an error, reported once for each from and to pair', () => {
    expect(lines(localFindings(clean({
      jumps: [
        { from: 10, to: 20, function: 'Fragment_Stage_0010_Item_00' },
        { from: 20, to: 99, function: 'Fragment_Stage_0020_Item_00' },
        { from: 20, to: 99, function: 'Fragment_Stage_0020_Item_01' },
      ],
    })))).toEqual(['error: Stage 20 sets stage 99, which does not exist.']);
  });

  it('Detects: a fragment script that does not parse is an error, and one that could not be read is info, never an error', () => {
    expect(lines(localFindings(clean({
      fragmentScripts: [{ name: 'QF_Broken', parses: false }, { name: 'QF_Unread', parses: null }, { name: 'QF_Fine', parses: true }],
    })))).toEqual([
      'error: Fragment script QF_Broken has syntax errors, so the game cannot compile it.',
      'info: Fragment script QF_Unread could not be read, so it was not checked.',
    ]);
  });

  it('Detects: when the fragment scripts cannot be read at all, the check says so instead of passing silently', () => {
    expect(lines(localFindings(clean({ fragmentScripts: null })))).toEqual([
      'info: The fragment scripts could not be read, so script jumps and script errors were not checked.',
    ]);
  });

  it('Detects: a fragment script the game cannot read reaches the check as unknown, never as a syntax error', async () => {
    const backend = {
      GetQuestFragments: async () => JSON.stringify([
        { stage: 10, function: 'Fragment_Stage_0010_Item_00', fragmentScript: 'QF_Missing' },
        { stage: 20, function: 'Fragment_Stage_0020_Item_00', fragmentScript: 'QF_Broken' },
      ]),
      GetQuestScript: async (name: string) => {
        if (name === 'QF_Missing') throw new Error('QuestScriptNotFound');
        return JSON.stringify({ source: '', parses: false });
      },
    };
    expect(await readFragments(backend as unknown as Backend, PLUGIN, QUEST)).toEqual({
      jumps: [],
      scripts: [{ name: 'QF_Missing', parses: null }, { name: 'QF_Broken', parses: false }],
    });
  });

  it('Detects: only this quest, its dialogue and its own scenes are kept, so a scene of another quest or plugin shows no finding here', async () => {
    const backend = {
      GetDialogue: async () => JSON.stringify({
        branches: [{ formKey: BRANCH }],
        topics: [{ formKey: '000811:Patch.esp', infos: [{ formKey: INFO }] }],
      }),
      GetReferencedBy: async () => JSON.stringify([
        { Plugin: 'Patch.esp', FormKey: SCENE, Type: 'SCEN' },
        { Plugin: 'Patch.esp', FormKey: OTHER_SCENE, Type: 'SCEN' },
        { Plugin: 'Other.esp', FormKey: VENDOR_SCENE, Type: 'SCEN' },
      ]),
      GetScene: async (_plugin: string, sceneFormKey: string) => JSON.stringify({
        parentQuest: sceneFormKey === OTHER_SCENE ? OTHER_QUEST : QUEST,
      }),
    };
    const rows = parseCheckRows(JSON.stringify([
      { Code: 'unresolved_link', Severity: 'error', FormKey: QUEST, Subrecord: 'ALID', Message: 'quest' },
      { Code: 'dialogue_branch_category_invalid', Severity: 'error', FormKey: BRANCH, Message: 'branch' },
      { Code: 'dialogue_info_count_mismatch', Severity: 'warning', FormKey: INFO, Message: 'info' },
      { Code: 'scene_action_alias_unknown', Severity: 'error', FormKey: SCENE, Message: 'scene' },
      { Code: 'scene_action_alias_unknown', Severity: 'error', FormKey: OTHER_SCENE, Message: 'other quest scene' },
      { Code: 'scene_action_alias_unknown', Severity: 'error', FormKey: VENDOR_SCENE, Message: 'other plugin scene' },
      { Code: 'deleted_target', Severity: 'error', FormKey: '000555:Fallout4.esm', Message: 'vanilla' },
    ]));
    const scope = await readQuestScope(backend as unknown as Backend, PLUGIN, QUEST);
    expect(nativeFindings(rows, scope).map(finding => finding.message)).toEqual(['quest', 'branch', 'info', 'scene']);
  });

  it('Detects: a scene reported by the Rust host, which names a subrecord and no record type, is still kept', async () => {
    const backend = {
      GetDialogue: async () => JSON.stringify({}),
      GetReferencedBy: async () => JSON.stringify([{ plugin: 'Patch.esp', formKey: SCENE, subrecord: 'PNAM' }]),
      GetScene: async () => JSON.stringify({ parentQuest: QUEST }),
    };
    const scope = await readQuestScope(backend as unknown as Backend, PLUGIN, QUEST);
    expect([...scope.values()]).toEqual(['quest', 'scene']);
  });

  it('Detects: a quest record problem is filed under the pane its subrecord belongs to, and a known code shows its plain-words message', () => {
    const rows = parseCheckRows(JSON.stringify([
      { Code: 'unresolved_link', Severity: 'error', FormKey: QUEST, Subrecord: 'ALID', Message: 'Alias link is broken' },
      { Code: 'unsupported_vmad_property', Severity: 'warning', FormKey: QUEST, Subrecord: 'VMAD', Message: 'Script property type is not supported' },
    ]));
    expect(nativeFindings(rows, new Map<string, ScopeKind>([[QUEST.toLowerCase(), 'quest']]))
      .map(({ severity, area, pane, message }) => ({ severity, area, pane, message }))).toEqual([
      { severity: 'error', area: 'Aliases', pane: 'aliases', message: 'Alias link is broken' },
      { severity: 'warning', area: 'Fragments', pane: 'fragments', message: 'A script property uses a type this editor cannot check.' },
    ]);
  });

  it('Detects: a dialogue or scene problem keeps its record id and is not filed under a quest pane, and a row with no message shows its code', () => {
    const rows = parseCheckRows(JSON.stringify([
      { Code: 'dialogue_branch_category_invalid', Severity: 'error', FormKey: BRANCH },
      { Code: 'scene_action_alias_unknown', Severity: 'error', FormKey: SCENE, Subrecord: 'ALST' },
      { Code: 'deleted_target', Severity: 'error', FormKey: QUEST },
    ]));
    const scope = new Map<string, ScopeKind>([
      [BRANCH.toLowerCase(), 'dialogue'],
      [SCENE.toLowerCase(), 'scene'],
      [QUEST.toLowerCase(), 'quest'],
    ]);
    expect(nativeFindings(rows, scope).map(finding => [finding.area, finding.record, finding.message])).toEqual([
      ['Dialogue record', BRANCH, 'dialogue_branch_category_invalid'],
      ['Scene record', SCENE, 'scene_action_alias_unknown'],
      ['Quest record', undefined, 'deleted_target'],
    ]);
  });

  it('Detects: a truncated record check keeps its warning, because the row has no record to match against this quest', () => {
    const rows = parseCheckRows(JSON.stringify([{ Code: 'results_truncated', Severity: 'warning' }]));
    expect(nativeFindings(rows, new Map<string, ScopeKind>()).map(({ severity, area }) => ({ severity, area })))
      .toEqual([{ severity: 'warning', area: 'Whole check' }]);
  });

  it('Detects: a record check reply that is not a JSON array of objects is rejected as unreadable, so a broken reply never reads as zero problems', () => {
    for (const raw of ['not json', '{"Code":"unresolved_link"}', '[1]', '[null]', 'null']) {
      expect(() => parseCheckRows(raw)).toThrow('The game record check returned a result the editor could not read.');
    }
  });
});
