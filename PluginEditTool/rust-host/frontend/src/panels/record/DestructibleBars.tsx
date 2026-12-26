import { useState } from 'react';
import { AlertTriangle, Plus, Save as SaveIcon, X } from 'lucide-react';
import type { GroupView } from './useDestructibleGroup';

interface HeadProps { embedded: boolean; opened: string; dirty: boolean; activeFormId: string; onClose?: () => void }

export function DestructibleHead({ embedded, opened, dirty, activeFormId, onClose }: HeadProps) {
  return (
    <div className="dest-head">
      <span className="dest-title">Destructible group</span>
      {opened && <span className="dest-plugin">{opened}{dirty ? ' · unsaved' : ''}</span>}
      {embedded && activeFormId && <span className="dest-plugin">{activeFormId}</span>}
      {!embedded && onClose && (
        <button className="dest-close" onClick={onClose} title="Close"><X size={16} /></button>
      )}
    </div>
  );
}

interface OpenProps {
  embedded: boolean;
  fields: { path: string; setPath: (path: string) => void; formId: string; setFormId: (formId: string) => void };
  status: { busy: boolean; opened: string; dirty: boolean };
  actions: { open: () => unknown; load: () => unknown; insertHeader: () => unknown; removeHeader: () => unknown; save: () => unknown };
}

export function DestructibleOpenBars({ embedded, fields, status, actions }: OpenProps) {
  const { path, setPath, formId, setFormId } = fields;
  const { busy, opened, dirty } = status;
  const { open, load, insertHeader, removeHeader, save } = actions;
  return (
    <>
      {!embedded && (
        <div className="dest-open">
          <input className="dest-input" placeholder="Data/Fallout4.esm or a plugin path" value={path}
            onChange={event => setPath(event.target.value)} />
          <button className="dest-btn" disabled={busy || !path.trim()} onClick={open}>Open</button>
        </div>
      )}

      <div className="dest-open">
        {!embedded && (
          <>
            <input className="dest-input" placeholder="000800" value={formId}
              onChange={event => setFormId(event.target.value)} />
            <button className="dest-btn" disabled={busy || !opened} onClick={load}>Load</button>
          </>
        )}
        <button className="dest-btn" disabled={busy || !opened} onClick={insertHeader}>Insert header</button>
        <button className="dest-btn" disabled={busy || !opened} onClick={removeHeader}>Remove header</button>
        <button className="dest-btn" disabled={busy || !dirty} onClick={() => { void save(); }} title="Write the plugin and reload it">
          <SaveIcon size={14} /> Save
        </button>
      </div>
    </>
  );
}

export function CreateRecordBar({ disabled, onCreate }: { disabled: boolean; onCreate: (signature: string, editorId: string) => Promise<void> }) {
  const [signature, setSignature] = useState('ACTI');
  const [editorId, setEditorId] = useState('');
  return (
    <div className="dest-open">
      <input className="dest-input dest-input-sm" aria-label="record signature" placeholder="ACTI" value={signature}
        onChange={event => setSignature(event.target.value)} />
      <input className="dest-input" aria-label="editor ID" placeholder="AA_EditorID" value={editorId}
        onChange={event => setEditorId(event.target.value)} />
      <button className="dest-btn" disabled={disabled || !signature.trim() || !editorId.trim()} onClick={() => { void onCreate(signature, editorId); }}>
        <Plus size={14} /> Create record
      </button>
    </div>
  );
}

export function DestructibleMessages({ error, refused }: { error: string; refused: GroupView | null }) {
  return (
    <>
      {error && <div className="dest-error"><AlertTriangle size={14} /> {error}</div>}

      {refused && (
        <div className="dest-refusal">
          <div className="dest-refusal-status">{refused.status}</div>
          <div>{refused.error ?? 'The group could not be read.'}</div>
        </div>
      )}
    </>
  );
}
