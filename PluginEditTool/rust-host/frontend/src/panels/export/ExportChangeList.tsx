import { FilePlus2, FolderPlus, RefreshCw, Trash2, X } from 'lucide-react';
import { setAllModChangesIncluded, setModChangeIncluded, type ModChangeEntry } from '../../core/modChangeLedger';
import { type ChangeGroup } from './exportModel';
import { type ExportChanges } from './useExportChanges';

function ChangeRow({ item, onRemove }: { item: ModChangeEntry; onRemove: (id: string) => void }) {
  return (
    <div className={`mod-export-row${item.included ? '' : ' excluded'}`}>
      <input
        type="checkbox"
        checked={item.included}
        onChange={e => setModChangeIncluded(item.id, e.target.checked)}
        aria-label={`Include ${item.label}`}
      />
      <div className="mod-export-row-info">
        <div className="mod-export-row-top">
          <span className="mod-export-row-label">{item.label}</span>
          {item.needsSave && <span className="mod-export-badge warn">Unsaved</span>}
          {item.needsCompile && <span className="mod-export-badge info">Needs compile</span>}
          {!item.needsSave && !item.needsCompile && <span className="mod-export-badge ok">Ready</span>}
        </div>
        <div className="mod-export-row-sub">
          {item.relativePath && item.relativePath !== item.label && (
            <span className="mod-export-rel">{item.relativePath}</span>
          )}
          {item.detail && <span className="mod-export-detail">{item.detail}</span>}
        </div>
      </div>
      <button
        type="button"
        className="mod-export-remove"
        onClick={() => onRemove(item.id)}
        title="Remove from export list"
      >
        <X size={12} />
      </button>
    </div>
  );
}

export default function ExportChangeList({ actions, groups, total, selectedCount, hasArchive }: {
  actions: ExportChanges;
  groups: ChangeGroup[];
  total: number;
  selectedCount: number;
  hasArchive: boolean;
}) {
  return (
    <div className="mod-export-changes">
      <div className="mod-export-toolbar">
        <strong>Tracked Mod Changes</strong>
        <div className="mod-export-toolbar-actions">
          <button type="button" className="papyrus-copy" onClick={() => void actions.sync()} title="Refresh dirty and editable plugins from the loaded environment">
            <RefreshCw size={12} /> Sync plugins
          </button>
          <button type="button" className="papyrus-copy" onClick={() => void actions.addFile()} disabled={!hasArchive}>
            <FilePlus2 size={12} /> Add file…
          </button>
          <button type="button" className="papyrus-copy" onClick={() => void actions.addFolder()} disabled={!hasArchive}>
            <FolderPlus size={12} /> Add folder…
          </button>
          {total > 0 && (
            <>
              <button type="button" className="papyrus-copy" onClick={() => setAllModChangesIncluded(selectedCount < total)}>
                {selectedCount < total ? 'Select all' : 'Select none'}
              </button>
              <button type="button" className="papyrus-copy" onClick={actions.clear} title="Clear tracked change list">
                <Trash2 size={12} /> Clear
              </button>
            </>
          )}
        </div>
      </div>

      <div className="mod-export-list">
        {groups.length === 0 ? (
          <div className="mod-export-empty">
            No changes tracked yet. Edit a plugin, cell, script, mesh, or animation — or click <strong>Add file…</strong> / <strong>Add folder…</strong> to stage assets for export.
          </div>
        ) : (
          groups.map(group => (
            <div key={group.category} className="mod-export-group">
              <div className="mod-export-group-head">
                <span>{group.label}</span>
                <span className="mod-export-count">{group.items.length}</span>
              </div>
              {group.items.map(item => <ChangeRow key={item.id} item={item} onRemove={actions.remove} />)}
            </div>
          ))
        )}
      </div>
    </div>
  );
}
