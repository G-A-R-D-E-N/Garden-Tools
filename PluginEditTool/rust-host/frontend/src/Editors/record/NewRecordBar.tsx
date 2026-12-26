import { useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { PickedRecord } from '../../panels/record/RecordPicker';
import { friendlyError } from '../friendlyErrors';
import { createdKey } from './recordModel';
import { useEditablePlugins } from './useRecordEditor';

export default function NewRecordBar({ type, noun, onCreated }: { type: string; noun: string; onCreated: (record: PickedRecord) => void }) {
  const { plugins, plugin, setPlugin } = useEditablePlugins();
  const [editorId, setEditorId] = useState('');
  const [error, setError] = useState('');
  const create = async () => {
    const b = getBackend();
    if (!b) return;
    try {
      const formKey = createdKey(await b.CreateRecord(plugin, type, { schema: true, editorId: editorId.trim() }));
      if (!formKey) throw new Error(`The game did not confirm that the ${noun} was made.`);
      setError('');
      setEditorId('');
      onCreated({ formKey, plugin });
    } catch (e) { setError(friendlyError(errorText(e)).text); }
  };
  return (
    <div className="rec-newbar" role="group" aria-label={`New ${noun}`}>
      <input aria-label={`New ${noun} editor ID`} placeholder="Editor ID" value={editorId} onChange={e => setEditorId(e.target.value)} />
      <select aria-label={`Create ${noun} in plugin`} value={plugin} onChange={e => setPlugin(e.target.value)}>
        {plugins.map(p => <option key={p} value={p}>{p}</option>)}
      </select>
      <button type="button" className="sidebar-action-btn" disabled={!plugin || editorId.trim() === ''} onClick={() => void create()}>
        New {noun}
      </button>
      {error && <span className="rec-error" role="alert">{error}</span>}
    </div>
  );
}
