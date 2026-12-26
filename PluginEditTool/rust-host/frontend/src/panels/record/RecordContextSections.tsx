import {
  ArrowDown, ArrowUp, Box, Brain, ChevronLeft, ChevronRight, RotateCcw, Copy, Eraser, FilePlus2, Hash, ListFilter, Merge as MergeIcon, Minimize2, Minus, Pin, PinOff, Plus, Eraser as EraserIcon,
} from 'lucide-react';
import type { ConflictFieldRow, ConflictMatrix, ElementActions } from '../../core/backend';
import type { useRecordActions } from './recordActions';
import { unavailableReason } from '../../core/unportedMethods';

const conditionsPathOf = (field: string) => (/(^|\.)Conditions(\[|$)/.test(field) ? field : null);
const initiallyDisabledTypes = new Set(['REFR', 'ACHR', 'NAVM', 'PARW', 'PBAR', 'PBEA', 'PCON', 'PFLA', 'PGRE', 'PHZD', 'PMIS']);
const wrapperTypes = new Set(['LVLI', 'LVLN', 'LVSP']);

export interface MenuContext {
  menu: { x: number; y: number; row: ConflictFieldRow; col: number };
  matrix: ConflictMatrix;
  actions: ReturnType<typeof useRecordActions>;
}

export function ElementAddItems({ context, elementActions, onEditConditions }: {
  context: MenuContext; elementActions: ElementActions | null; onEditConditions: (plugin: string, path: string) => void;
}) {
  const { menu, matrix } = context;
  const { elementAction } = context.actions;
  return (
    <>
      {conditionsPathOf(menu.row.Field) && (
        <button onClick={() => onEditConditions(matrix.Plugins[menu.col], conditionsPathOf(menu.row.Field)!)}><ListFilter size={13} /> Edit conditions…</button>
      )}
      {elementActions?.canAdd && elementActions.templates.length === 1 && (
        <button onClick={() => elementAction('add', menu.row, menu.col, elementActions.templates[0])}>
          <Plus size={13} /> Add "{elementActions.templates[0]}" <span className="rv-key">Ins</span>
        </button>
      )}
      {elementActions?.canAdd && elementActions.templates.length > 1 && (
        <>
          <div className="rv-context-label">Add</div>
          {elementActions.templates.map(t => (
            <button key={t} onClick={() => elementAction('add', menu.row, menu.col, t)}>
              <Plus size={13} /> {t}
            </button>
          ))}
        </>
      )}
      {elementActions?.canRemove && (
        <button className="rv-danger" onClick={() => elementAction('remove', menu.row, menu.col)}>
          <Minus size={13} /> Remove <span className="rv-key">Del</span>
        </button>
      )}
    </>
  );
}

export function ElementStructureItems({ context, elementActions }: { context: MenuContext; elementActions: ElementActions | null }) {
  const { menu, matrix } = context;
  const { elementAction, createSchemaRecord } = context.actions;
  return (
    <>
      {(elementActions?.canMoveUp || elementActions?.canMoveDown) && (
        <>
          <button disabled={!elementActions?.canMoveUp}
            onClick={() => elementAction('up', menu.row, menu.col)}><ArrowUp size={13} /> Move up <span className="rv-key">Ctrl+Up</span></button>
          <button disabled={!elementActions?.canMoveDown}
            onClick={() => elementAction('down', menu.row, menu.col)}><ArrowDown size={13} /> Move down <span className="rv-key">Ctrl+Down</span></button>
        </>
      )}
      {elementActions?.canCreate && (
        <button onClick={() => createSchemaRecord(menu.col)}>
          <FilePlus2 size={13} /> Create {matrix.Type} record…
        </button>
      )}
      {elementActions?.canClear && (
        <button className="rv-danger" onClick={() => elementAction('clear', menu.row, menu.col)}>
          <EraserIcon size={13} /> Clear ({elementActions.count})
        </button>
      )}

      {elementActions?.canReset && (
        <button className="rv-danger" title="Sets this structure back to its default values (xEdit: Reset structure)"
          onClick={() => elementAction('reset', menu.row, menu.col)}>
          <RotateCcw size={13} /> Reset structure
        </button>
      )}
      {elementActions?.canChangeMember && (
        <>
          <button title="Switches this union to its next member, replacing it with that member's default"
            onClick={() => elementAction('nextMember', menu.row, menu.col)}><ChevronRight size={13} /> Next member</button>
          <button title="Switches this union to its previous member, replacing it with that member's default"
            onClick={() => elementAction('previousMember', menu.row, menu.col)}><ChevronLeft size={13} /> Previous member</button>
        </>
      )}
    </>
  );
}

export function CopyRecordItems({ context }: { context: MenuContext }) {
  const { menu, matrix } = context;
  const {
    copyAsOverrideInto, copyAsDisabledOverrideInto, copyAsWrapperInto, selectedAllPlaced, canMarkPlaced, markPlacedPersistent,
    copyAsNewRecord, deepCopyAsOverride,
  } = context.actions;
  const noDisabledCopy = unavailableReason('backend', 'CopyAsDisabledOverride');
  const noWrapper = unavailableReason('backend', 'CopyAsWrapper');
  return (
    <>
      <button onClick={() => copyAsOverrideInto(menu.col)}><Copy size={13} /> Copy as override into...</button>
      <button onClick={() => copyAsOverrideInto(menu.col, true)}><Copy size={13} /> Copy as override (with overwriting) into...</button>
      {initiallyDisabledTypes.has(matrix.Type) && (
        <button disabled={!!noDisabledCopy} title={noDisabledCopy} onClick={() => copyAsDisabledOverrideInto(menu.col)}><Copy size={13} /> Copy as disabled override into...</button>
      )}
      {wrapperTypes.has(matrix.Type) && (
        <button disabled={!!noWrapper} title={noWrapper} onClick={() => copyAsWrapperInto(menu.col)}><Copy size={13} /> Copy as wrapper into...</button>
      )}
      {selectedAllPlaced && (
        <>
          <button disabled={!canMarkPlaced(menu.col)} title={canMarkPlaced(menu.col) ? undefined : `${matrix.Plugins[menu.col]} is not an editable plugin`}
            onClick={() => markPlacedPersistent(menu.col, true)}><Pin size={13} /> Mark Persistent</button>
          <button disabled={!canMarkPlaced(menu.col)} title={canMarkPlaced(menu.col) ? undefined : `${matrix.Plugins[menu.col]} is not an editable plugin`}
            onClick={() => markPlacedPersistent(menu.col, false)}><PinOff size={13} /> Mark Temporary</button>
        </>
      )}
      <button onClick={() => copyAsNewRecord(menu.col)}><FilePlus2 size={13} /> Copy as new record into...</button>
      <button onClick={() => deepCopyAsOverride(menu.col)}><FilePlus2 size={13} /> Deep copy as override into...</button>
      <button onClick={() => deepCopyAsOverride(menu.col, true)}><FilePlus2 size={13} /> Deep copy as override (with overwriting) into...</button>
    </>
  );
}

export function PluginToolItems({ context }: { context: MenuContext }) {
  const { menu, matrix } = context;
  const {
    renumberFormId, compactEsl, mergePlugins, mergedPatchListMerge, mergedPatchWinnersForward, cleanPlugin, removeItm, quickAutoClean,
    addMasters, cleanMasters, renumberPlugin, injectIntoMaster, createSeq, exportFaceGen, faceGenStatus, selectedCount,
    exportText, importText, checkCircularLeveled, checkForErrors, findUnreachable, lootReport, updateOnam, recalculateBounds, compareTo, askImpact,
    scanHazards, explainRecord, questStatus,
  } = context.actions;
  const noMerge = unavailableReason('backend', 'MergePlugins');
  return (
    <>
      <div className="rv-context-label">Plugin: {matrix.Plugins[menu.col]}</div>
      <button onClick={() => renumberFormId(menu.col)}><Hash size={13} /> Change FormID...</button>
      <button onClick={() => compactEsl(menu.col)}><Minimize2 size={13} /> Compact to ESL</button>
      <button disabled={!!noMerge} title={noMerge} onClick={() => mergePlugins()}><MergeIcon size={13} /> Merge plugins...</button>
      <button onClick={() => mergedPatchListMerge()}><MergeIcon size={13} /> Merged patch (list merge)...</button>
      <button onClick={() => mergedPatchWinnersForward()}><MergeIcon size={13} /> Merged patch (winners forward)...</button>
      <button onClick={() => cleanPlugin(menu.col)}><Eraser size={13} /> Clean (UDR)</button>
      <button onClick={() => removeItm(menu.col)}><Eraser size={13} /> Remove identical to master...</button>
      <button onClick={() => quickAutoClean(menu.col)}><Eraser size={13} /> Quick Auto Clean (UDR + ITM)...</button>
      <button onClick={() => addMasters(menu.col)}><Plus size={13} /> Add masters...</button>
      <button onClick={() => cleanMasters(menu.col)}><Eraser size={13} /> Clean masters</button>
      <button onClick={() => renumberPlugin(menu.col)}><Hash size={13} /> Renumber all FormIDs...</button>
      <button onClick={() => injectIntoMaster(menu.col)}><Hash size={13} /> Inject Forms into master...</button>
      <button onClick={() => createSeq(menu.col)}><FilePlus2 size={13} /> Create SEQ file</button>
      {matrix.Type === 'NPC_' && (
        <>
          <button onClick={() => exportFaceGen(menu.col, 'selected')}
            title="Writes the FaceGen head mesh and face tint textures for this NPC and every selected NPC. See Help: FaceGen export."
          ><FilePlus2 size={13} /> Export FaceGen{selectedCount > 1 ? ` (${selectedCount} selected)` : ''}</button>
          <button onClick={() => exportFaceGen(menu.col, 'plugin')}
            title="Writes FaceGen for every NPC that this plugin adds. See Help: FaceGen export."
          ><FilePlus2 size={13} /> Export FaceGen for all NPCs in plugin</button>
          <button onClick={() => faceGenStatus(menu.col, 'selected')}
            title="Reports whether this NPC and every selected NPC has missing or stale FaceGen files. Writes nothing."
          ><ListFilter size={13} /> Check FaceGen status{selectedCount > 1 ? ` (${selectedCount} selected)` : ''}</button>
          <button onClick={() => faceGenStatus(menu.col, 'plugin')}
            title="Reports which NPCs in this plugin have missing or stale FaceGen files. Writes nothing."
          ><ListFilter size={13} /> Check FaceGen status for all NPCs in plugin</button>
        </>
      )}
      <button onClick={() => exportText(menu.col)}><FilePlus2 size={13} /> Export to text folder...</button>
      <button onClick={() => importText()}><FilePlus2 size={13} /> Rebuild from text folder...</button>
      <button onClick={() => checkCircularLeveled(menu.col)}><ListFilter size={13} /> Check circular leveled lists</button>
      <button onClick={() => checkForErrors(menu.col)}><ListFilter size={13} /> Check for errors</button>
      <button onClick={() => findUnreachable(menu.col)}><ListFilter size={13} /> Build reachable info</button>
      <button onClick={() => lootReport(menu.col)}><ListFilter size={13} /> LOOT cleaning report</button>
      <button onClick={() => scanHazards(menu.col)}><ListFilter size={13} /> Scan for runtime hazards</button>
      <button onClick={() => explainRecord(menu.col)}><ListFilter size={13} /> Explain this record</button>
      <button onClick={() => questStatus(menu.col)}>
        <ListFilter size={13} /> {matrix.Type === 'QUST' ? 'Quest status' : 'Quest status for all quests in plugin'}
      </button>
      <button onClick={() => updateOnam(menu.col)}><ListFilter size={13} /> Update ONAM</button>
      <button onClick={() => recalculateBounds(menu.col, true)}><Box size={13} /> Recalculate object bounds...</button>
      <button onClick={() => compareTo(menu.col)}><ListFilter size={13} /> Compare to...</button>
      <div className="rv-context-sep" />
      <button onClick={askImpact}><Brain size={13} /> Ask AI: what breaks?</button>
    </>
  );
}
