import { useReadOnly } from '../readOnlyContext';
import { fieldOf } from '../record/recordModel';
import type { RecordEditor } from '../record/useRecordEditor';

const GROUP = 'RACE\\TintLayerOption';

export default function TintLayers({ editor }: { editor: RecordEditor }) {
  const readOnly = useReadOnly();
  const snap = editor.snap!;
  const layers = snap.fields.filter(f => f.base === 'TintLayerSlot' && f.index !== null).map(f => f.index!).sort((a, b) => a - b);
  return (
    <div className="rec-list" role="group" aria-label="Tint layers">
      {layers.length === 0 && <span className="rec-muted">No tint layers. A first layer needs a tint category, which cannot be created here.</span>}
      {layers.map(index => (
        <div key={index} className="rec-list-row">
          <span className="rec-label">Layer {index + 1}: {fieldOf(snap, 'TintLayerName', index)?.value || 'unnamed'}</span>
          <button type="button" className="sidebar-action-btn" disabled={readOnly} aria-label={`Remove tint layer ${index + 1}`}
            onClick={() => void editor.edit(b => b.RemoveElement(editor.plugin, editor.formKey, `${GROUP}[${index}]`), true)}>Remove</button>
        </div>
      ))}
      <button type="button" className="sidebar-action-btn" disabled={readOnly || layers.length === 0} aria-label="Add tint layer"
        onClick={() => void editor.edit(b => b.AddElement(editor.plugin, editor.formKey, GROUP, 'Struct'), true)}>Add layer</button>
    </div>
  );
}
