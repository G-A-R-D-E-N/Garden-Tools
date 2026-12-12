import {
  ArrowDown, ArrowUp, Box, Brain, ChevronLeft, ChevronRight, RotateCcw, ClipboardCopy, Copy, Eraser, FilePlus2, Hash, Link2, ListFilter, Merge as MergeIcon, Minimize2, Minus, Pencil, Pin, PinOff, Plus, Save, Trash2, Eraser as EraserIcon, GitCompare as GitCompareIcon,
} from 'lucide-react';
import type { ConflictFieldRow, ConflictMatrix, ElementActions } from '../../core/backend';
import type { useRecordActions } from './recordActions';
import { keepInViewport } from '../../core/overlay';

const conditionsPathOf = (field: string) => (/(^|\.)Conditions(\[|$)/.test(field) ? field : null);
const initiallyDisabledTypes = new Set(['REFR', 'ACHR', 'NAVM', 'PARW', 'PBAR', 'PBEA', 'PCON', 'PFLA', 'PGRE', 'PHZD', 'PMIS']);
const wrapperTypes = new Set(['LVLI', 'LVLN', 'LVSP']);

export default function RecordContextMenu({
  menu, matrix, elementActions, actions, onEdit, onEditConditions, onShowTab,
}: {
  menu: { x: number; y: number; row: ConflictFieldRow; col: number };
  matrix: ConflictMatrix;
  elementActions: ElementActions | null;
  actions: ReturnType<typeof useRecordActions>;
  onEdit: (row: ConflictFieldRow, col: number) => void;
  onEditConditions: (plugin: string, path: string) => void;
  onShowTab: (tab: 'conflicts' | 'references') => void;
}) {
  const {
    copyAsOverrideInto, savePlugin, deleteRecord, renumberFormId, compactEsl, mergePlugins, mergedPatchListMerge, mergedPatchWinnersForward, cleanMasters, cleanPlugin, copyAsNewRecord,
    deepCopyAsOverride, changeReferencingRecords, removeItm, quickAutoClean, addMasters, renumberPlugin, injectIntoMaster, createSeq, exportFaceGen, faceGenStatus, createSchemaRecord,
    exportText, importText, checkCircularLeveled, checkForErrors, findUnreachable, lootReport, updateOnam, recalculateBounds, compareTo, copyAsDisabledOverrideInto, copyAsWrapperInto, copyText, elementAction, askImpact,
    copyElementToSelected, copyAllToSelected, removeElementFromSelected, bulkTargetsFor, selectedCount, selectedAllPlaced, canMarkPlaced, markPlacedPersistent,
  } = actions;
  const bulkTargets = bulkTargetsFor(menu.col);
  const bulkPath = menu.row.Field.startsWith('Authoring\\');
  const bulkEnabled = bulkPath && selectedCount > 1 && bulkTargets.length > 0;
  const bulkTitle = !bulkPath ? 'Only subrecord elements (Authoring\\SIG or Authoring\\SIG[n]) can be used on other records'
    : 'Select at least two records, with at least one besides this record, to use this';
  const multiEnabled = selectedCount > 1 && bulkTargets.length > 0;
  return (
    <div className="rv-context" ref={keepInViewport} style={{ left: menu.x, top: menu.y }} onClick={e => e.stopPropagation()}>
      {!menu.row.HasChildren && menu.row.Editable?.[menu.col] !== false && (
        <button onClick={() => onEdit(menu.row, menu.col)}><Pencil size={13} /> Edit value <span className="rv-key">F2</span></button>
      )}

      { }
      {conditionsPathOf(menu.row.Field) && (
        <button onClick={() => onEditConditions(matrix.Plugins[menu.col], conditionsPathOf(menu.row.Field)!)}><ListFilter size={13} /> Edit conditions…</button>
      )}
      { }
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
      <button disabled={!bulkEnabled} title={bulkEnabled ? undefined : bulkTitle}
        onClick={() => copyElementToSelected(menu.col, menu.row)}><Copy size={13} /> Copy to selected records</button>
      <button disabled={!multiEnabled} title={multiEnabled ? 'Copy every subrecord of this record to the other selected records' : 'Select at least two records to use this'}
        onClick={() => copyAllToSelected(menu.col)}><Copy size={13} /> Copy multiple to selected records</button>
      <button className="rv-danger" disabled={!bulkEnabled} title={bulkEnabled ? undefined : bulkTitle}
        onClick={() => removeElementFromSelected(menu.col, menu.row)}><Minus size={13} /> Remove from selected records</button>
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

      <div className="rv-context-sep" />
      { }
      <button onClick={() => copyAsOverrideInto(menu.col)}><Copy size={13} /> Copy as override into...</button>
      <button onClick={() => copyAsOverrideInto(menu.col, true)}><Copy size={13} /> Copy as override (with overwriting) into...</button>
      {initiallyDisabledTypes.has(matrix.Type) && (
        <button onClick={() => copyAsDisabledOverrideInto(menu.col)}><Copy size={13} /> Copy as disabled override into...</button>
      )}
      {wrapperTypes.has(matrix.Type) && (
        <button onClick={() => copyAsWrapperInto(menu.col)}><Copy size={13} /> Copy as wrapper into...</button>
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
      <div className="rv-context-sep" />
      <button onClick={() => onShowTab('conflicts')}>
        <GitCompareIcon size={13} /> Compare...
      </button>
      <button onClick={() => onShowTab('references')}>
        <Link2 size={13} /> Referenced By
      </button>
      <button onClick={() => changeReferencingRecords()}><Link2 size={13} /> Change referencing records...</button>
      <div className="rv-context-sep" />
      <div className="rv-context-label">Copy to clipboard</div>
      <button onClick={() => copyText('path', menu.row.Field)}><ClipboardCopy size={13} /> Path</button>
      <button onClick={() => copyText('value', menu.row.Values[menu.col] ?? '')}><ClipboardCopy size={13} /> Value <span className="rv-key">Ctrl+C</span></button>
      <button onClick={() => copyText('FormKey', matrix.FormKey)}><ClipboardCopy size={13} /> FormKey</button>
      <button onClick={() => copyText('signature', matrix.Type)}><ClipboardCopy size={13} /> Signature</button>
      <div className="rv-context-sep" />
      <button onClick={() => recalculateBounds(menu.col)}
        title="Measure this record's model and write matching object bounds"><Box size={13} /> Recalculate bounds from model</button>
      <button onClick={() => savePlugin(menu.col)}><Save size={13} /> Save "{matrix.Plugins[menu.col]}" <span className="rv-key">Ctrl+S</span></button>
      <button className="rv-danger" onClick={() => deleteRecord(menu.col)}
        title={`Remove this record from ${matrix.Plugins[menu.col]}`}><Trash2 size={13} /> Remove</button>
      <div className="rv-context-sep" />
      <div className="rv-context-label">Plugin: {matrix.Plugins[menu.col]}</div>
      <button onClick={() => renumberFormId(menu.col)}><Hash size={13} /> Change FormID...</button>
      <button onClick={() => compactEsl(menu.col)}><Minimize2 size={13} /> Compact to ESL</button>
      <button onClick={() => mergePlugins()}><MergeIcon size={13} /> Merge plugins...</button>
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
      <button onClick={() => updateOnam(menu.col)}><ListFilter size={13} /> Update ONAM</button>
      <button onClick={() => recalculateBounds(menu.col, true)}><Box size={13} /> Recalculate object bounds...</button>
      <button onClick={() => compareTo(menu.col)}><ListFilter size={13} /> Compare to...</button>
      <div className="rv-context-sep" />
      <button onClick={askImpact}><Brain size={13} /> Ask AI: what breaks?</button>
    </div>
  );
}
