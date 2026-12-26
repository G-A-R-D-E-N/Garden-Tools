import { Save, RotateCcw } from 'lucide-react';

export default function NifEditorFooter({ nifPath, stagedCopy, dirty, dirtyCount, meshDirty, saving, meshBusy, saveError, onRevert, onSave }: {
  nifPath: string;
  stagedCopy: boolean;
  dirty: boolean;
  dirtyCount: number;
  meshDirty: boolean;
  saving: boolean;
  meshBusy: boolean;
  saveError: string;
  onRevert: () => void;
  onSave: (saveAs: boolean) => void;
}) {
  return (
    <div className="nif-editor-footer">
      <span className={`nif-dirty-count ${dirty ? 'on' : ''}`}>
        {dirtyCount ? `${dirtyCount} unsaved change${dirtyCount > 1 ? 's' : ''}` : meshDirty ? 'Mesh ops pending' : 'No changes'}
      </span>
      {saveError && <span className="papyrus-warn" title={saveError}>{`Save failed -- ${saveError.split('\n')[0]}`}</span>}
      <div className="nif-editor-actions">
        <span className="nif-dirty-count" title={nifPath}>{stagedCopy ? 'Temporary copy -- use Save As: ' : 'Save target: '}{nifPath.split(/[\\/]/).pop()}</span>
        <button className="sidebar-action-btn" disabled={!dirty || saving || meshBusy}
                onClick={onRevert} title="Discard all changes">
          <RotateCcw size={13} /> Revert
        </button>
        <button className="sidebar-action-btn" disabled={!dirty || saving || meshBusy} onClick={() => onSave(true)}>
          Save As…
        </button>
        <button className="papyrus-run nif-save-btn" disabled={!dirty || saving || meshBusy || stagedCopy} onClick={() => onSave(false)}>
          <Save size={14} /> {saving ? 'Saving…' : 'Save'}
        </button>
      </div>
    </div>
  );
}
