import { useState } from 'react';
import { Eye, EyeOff, Lock, Unlock } from 'lucide-react';
import type { CellPlacedReference } from '../../../core/backend';
import { CellCollapsible } from './CellPropertiesPanel';
import type { CellLayerState } from './useCellLayers';

export default function CellRecordLayers({ state, selected, onCreate, onAssign }: {
  state: CellLayerState;
  selected: CellPlacedReference | null;
  onCreate: (editorId: string) => Promise<string | null>;
  onAssign: (layer: string | null) => Promise<void>;
}) {
  const [name, setName] = useState('');
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  const create = async () => {
    const editorId = name.trim();
    if (!editorId || busy) return;
    setBusy(true);
    try {
      const failure = await onCreate(editorId);
      setError(failure);
      if (failure === null) setName('');
    } finally { setBusy(false); }
  };

  const selectedName = selected ? (selected.editorId || selected.formKey) : null;
  return (
    <CellCollapsible
      storageKey="cell.section.reflayers"
      title={`Reference layers (${state.layers.length})`}
      actions={error ? <span className="cell-props-hint" role="alert" title={error}>{error}</span> : undefined}
    >
      <div className="cell-edit-field cell-layer-create">
        <label>
          <span>New layer</span>
          <input
            type="text"
            aria-label="New layer name"
            value={name}
            placeholder="Layer EditorID"
            onChange={e => setName(e.target.value)}
            onKeyDown={e => { if (e.key === 'Enter') void create(); }}
          />
        </label>
        <button type="button" className="cell-link-btn" disabled={busy || name.trim() === ''} onClick={() => void create()}>
          Create layer
        </button>
      </div>
      {state.layers.length === 0 ? (
        <div className="cell-suggest-empty">No layers in this cell yet. Create one, then assign the selected reference.</div>
      ) : (
        <div className="cell-layers-list">
          {state.layers.map(layer => {
            const label = layer.editorId || layer.formKey;
            const isHidden = state.hidden.has(layer.formKey);
            const isFrozen = state.frozen.has(layer.formKey);
            return (
              <div key={layer.formKey} className={`cell-layer-row${isHidden ? ' hidden' : ''}`} title={layer.formKey}>
                <button
                  type="button"
                  className="cell-link-btn"
                  aria-label={`${isHidden ? 'Show' : 'Hide'} layer ${label}`}
                  aria-pressed={isHidden}
                  onClick={() => state.toggleHidden(layer.formKey)}
                >
                  {isHidden ? <EyeOff size={13} /> : <Eye size={13} />}
                </button>
                <button
                  type="button"
                  className="cell-link-btn"
                  aria-label={`${isFrozen ? 'Unfreeze' : 'Freeze'} layer ${label}`}
                  aria-pressed={isFrozen}
                  onClick={() => state.toggleFrozen(layer.formKey)}
                >
                  {isFrozen ? <Lock size={13} /> : <Unlock size={13} />}
                </button>
                <span className="cell-layer-name">{label}</span>
                <span className="cell-layer-count">{layer.count}</span>
                <button
                  type="button"
                  className="cell-link-btn"
                  aria-label={`Assign selected to ${label}`}
                  disabled={!selected || selected.layer === layer.formKey}
                  title={selectedName ? `Put ${selectedName} on ${label}` : 'Select a reference first'}
                  onClick={() => void onAssign(layer.formKey)}
                >
                  Assign
                </button>
              </div>
            );
          })}
        </div>
      )}
      {selected?.layer && (
        <button type="button" className="papyrus-copy" onClick={() => void onAssign(null)}>
          Remove {selectedName} from its layer
        </button>
      )}
    </CellCollapsible>
  );
}
