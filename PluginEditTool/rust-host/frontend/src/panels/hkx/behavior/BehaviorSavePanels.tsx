import type { HkxAuthoringModel, HkxBehaviorEdit, HkxGraphValidation } from './behaviorAuthoringClient';
import { describeEdit, VARIABLE_TYPES } from './behaviorEditDescriptions';
import type { BehaviorDrafts, PatchDrafts, QueueEdit } from './behaviorEditorModel';

export function SymbolForms({ model, drafts, patch, queue }: {
  model: HkxAuthoringModel; drafts: BehaviorDrafts; patch: PatchDrafts; queue: QueueEdit;
}) {
  const { newEvent, newVariable, newVariableType, renameAt, renameTo } = drafts;
  return (
    <>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">New event name</span>
          <input aria-label="New event name" value={newEvent} onChange={e => patch({ newEvent: e.target.value })} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={!newEvent.trim()}
                  onClick={() => { queue({ kind: 'add_event', name: newEvent.trim() }); patch({ newEvent: '' }); }}>
            Add event
          </button>
        </div>
      </div>
      <div className="hkx-tool-body">
        <div className="hkx-field-row">
          <div className="hkx-field">
            <span className="hkx-field-label">New variable name</span>
            <input aria-label="New variable name" value={newVariable} onChange={e => patch({ newVariable: e.target.value })} />
          </div>
          <div className="hkx-field">
            <span className="hkx-field-label">Variable type</span>
            <select aria-label="New variable type" value={newVariableType} onChange={e => patch({ newVariableType: Number(e.target.value) })}>
              {VARIABLE_TYPES.map((t, at) => <option key={at} value={at}>{t}</option>)}
            </select>
          </div>
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={!newVariable.trim()}
                  onClick={() => { queue({ kind: 'add_variable', name: newVariable.trim(), flags: newVariableType }); patch({ newVariable: '' }); }}>
            Add variable
          </button>
        </div>
      </div>
      {model.variables.length > 0 ? (
        <div className="hkx-tool-body">
          <div className="hkx-field-row">
            <div className="hkx-field">
              <span className="hkx-field-label">Variable to rename</span>
              <select aria-label="Variable to rename" value={renameAt} onChange={e => patch({ renameAt: Number(e.target.value) })}>
                {model.variables.map((v, at) => <option key={at} value={at}>{at}: {v.name}</option>)}
              </select>
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">New variable name</span>
              <input aria-label="Variable new name" value={renameTo} onChange={e => patch({ renameTo: e.target.value })} />
            </div>
          </div>
          <div className="hkx-action-row">
            <button className="sidebar-action-btn" disabled={!renameTo.trim() || !model.variables[renameAt]}
                    onClick={() => { queue({ kind: 'rename_variable', index: renameAt, name: renameTo.trim() }); patch({ renameTo: '' }); }}>
              Rename variable
            </button>
          </div>
        </div>
      ) : null}
    </>
  );
}

export function SaveSection({ edits, check, drafts, patch, off, onDiscard, onSave }: {
  edits: HkxBehaviorEdit[]; check: HkxGraphValidation | null; drafts: BehaviorDrafts; patch: PatchDrafts; off: boolean;
  onDiscard: () => void; onSave: () => void;
}) {
  return (
    <>
      <ul className="hkx-list" role="list" aria-label="Queued edits">
        {edits.map((edit, at) => <li key={at}>{describeEdit(edit)}</li>)}
      </ul>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Output path</span>
          <input aria-label="Output path" value={drafts.outPath} onChange={e => patch({ outPath: e.target.value })} />
        </div>
        <label className="hkx-check">
          <input type="checkbox" checked={drafts.overwrite} onChange={e => patch({ overwrite: e.target.checked })} /> Overwrite
        </label>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={edits.length === 0} onClick={onDiscard}>Discard edits</button>
          <button className="sidebar-action-btn" disabled={off || edits.length === 0} onClick={onSave}>
            Save edited graph
          </button>
        </div>
      </div>
      {check && check.issues.length > 0 ? (
        <ul className="hkx-list-warn" role="list" aria-label="Graph validation">
          {check.issues.map((issue, at) => <li key={at}>{issue.severity}: {issue.code} - {issue.message}</li>)}
        </ul>
      ) : null}
    </>
  );
}
