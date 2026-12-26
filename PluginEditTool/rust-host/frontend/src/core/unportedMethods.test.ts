import { afterEach, describe, expect, it } from 'vitest';
import { normalizeRpcResult } from './rpcCompat';
import { isUnportedMethod, unavailableReason, unsupportedPlacedEdit } from './unportedMethods';

const host = window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean };

afterEach(() => { delete host.__FO4IDE_HTTP_BRIDGE__; });

describe('unported host methods', () => {
  it('omits only the methods the Rust host lacks', () => {
    expect(isUnportedMethod('cell', 'SetCellLand')).toBe(false);
    expect(isUnportedMethod('script', 'Start')).toBe(false);
    expect(isUnportedMethod('script', 'ListScripts')).toBe(false);
    expect(isUnportedMethod('cell', 'GetCellLand')).toBe(false);
    expect(isUnportedMethod('backend', 'GetUseInfo')).toBe(false);
    expect(isUnportedMethod('backend', 'GetReferencedBy')).toBe(false);
    expect(isUnportedMethod('backend', 'ExportDialogue')).toBe(false);
    expect(isUnportedMethod('strings', 'RemoveString')).toBe(false);
    expect(isUnportedMethod('strings', 'TranslationCollect')).toBe(false);
    expect(isUnportedMethod('updater', 'CheckForUpdates')).toBe(false);
    expect(isUnportedMethod('updater', 'ApplyUpdateAndRestart')).toBe(false);
    expect(isUnportedMethod('archive', 'ScanTextures')).toBe(false);
    expect(isUnportedMethod('archive', 'Info')).toBe(false);
    expect(isUnportedMethod('hkx', 'InspectBehavior')).toBe(false);
    for (const method of ['Subgraph', 'ProjectCheck', 'ProjectIndex', 'ValidateBehaviorGraph']) {
      expect(isUnportedMethod('hkx', method), method).toBe(false);
    }
    expect(isUnportedMethod('hkx', 'ProjectChain')).toBe(false);
    expect(isUnportedMethod('assetPipeline', 'CollectPlugin')).toBe(false);
    expect(isUnportedMethod('assetPipeline', 'OptimizeFolder')).toBe(false);
  });

  it('hands the behavior validation report to its caller as JSON text', () => {
    const report = { errors: 0, warnings: 0, issue_total: 0, issues: [] };
    expect(normalizeRpcResult('hkx', 'ValidateBehaviorGraph', report, 'hkx', 'ValidateBehaviorGraph', []))
      .toBe(JSON.stringify(report));
  });

  it('gates nothing that now has a host handler', () => {
    const ported = {
      backend: 'CopyAsDisabledOverride CopyAsWrapper FlagEslBatch MergePlugins ChangeReferencingRecords '
        + 'GetMaterialSwap SetMaterialSwap GetFormVisual FindText CancelFindText',
      plugin: 'CreateDeltaPatch BatchChangeReferencingRecords MergeInnr ImportInnr',
      previs: 'PatchWorkflow PatchStamp PatchDisable PatchPlan ResolveOcTemplate PatchBake Generate '
        + 'PatchWriteContainer PatchSave Impact CellCleanup',
    };
    host.__FO4IDE_HTTP_BRIDGE__ = true;
    for (const [target, methods] of Object.entries(ported)) {
      for (const method of methods.split(' ')) expect(unavailableReason(target, method), method).toBeUndefined();
    }
  });

  it('refuses placed edit keys only on the Rust host', () => {
    expect(unsupportedPlacedEdit({ fields: {} })).toBeNull();
    host.__FO4IDE_HTTP_BRIDGE__ = true;
    expect(unsupportedPlacedEdit({ fields: {} })).toBe('Editing fields is not available in this host yet.');
    expect(unsupportedPlacedEdit({ teleport: null })).toBeNull();
    expect(unsupportedPlacedEdit({ teleport: { door: '1:a.esp', flags: 1, transitionInterior: null } })).toBeNull();
    expect(unsupportedPlacedEdit({ lock: null, layer: null, scriptValues: [], scriptArrays: [], scriptStructure: [] })).toBeNull();
    expect(unsupportedPlacedEdit({ openByDefault: true, ignoredBySandbox: true, primitive: {} })).toBeNull();
    expect(unsupportedPlacedEdit({ teleport: { door: '1:a.esp' } })).toBeNull();
    expect(unsupportedPlacedEdit({ flags: 1, scale: 2 })).toBeNull();
  });
});
