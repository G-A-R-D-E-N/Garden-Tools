import { useState } from 'react';
import { getBackend } from '../core/backend';
import { friendlyError, readOnlyNoCopySentence, readOnlySentence } from './friendlyErrors';

interface Props {
  plugin: string;
  formKey: string;
  editablePlugins: readonly string[];
  onCopied?: (target: string) => void;
  showCopy?: boolean;
}

function copyReply(reply: unknown): { text: string; ok: boolean } {
  let value: unknown = reply;
  for (let i = 0; i < 3 && typeof value === 'string'; i++) {
    const trimmed = value.trim();
    if (!trimmed || (trimmed[0] !== '{' && trimmed[0] !== '"')) break;
    try { value = JSON.parse(trimmed); } catch { break; }
  }
  if (value && typeof value === 'object') {
    const row = value as { ok?: unknown; message?: unknown; error?: unknown; formKey?: unknown };
    const text = typeof row.message === 'string' ? row.message
      : typeof row.error === 'string' ? row.error
        : typeof row.formKey === 'string' ? `Copied ${row.formKey}.` : 'Copied.';
    return {
      text,
      ok: row.ok !== false && !row.error && !text.startsWith('EXISTS:') && !text.startsWith('LOSES:') && !/^Error:/i.test(text),
    };
  }
  const text = typeof value === 'string' ? value : String(value ?? '');
  return { text, ok: !text.startsWith('EXISTS:') && !text.startsWith('LOSES:') && !/^Error:/i.test(text) };
}

export default function ReadOnlyBanner({ plugin, formKey, editablePlugins, onCopied, showCopy = true }: Props) {
  const [picked, setPicked] = useState('');
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState('');
  const target = editablePlugins.includes(picked) ? picked : (editablePlugins[0] ?? '');
  const canCopy = showCopy && formKey !== '' && editablePlugins.length > 0;

  const copy = async () => {
    const backend = getBackend();
    if (!backend || target === '' || formKey === '') return;
    setBusy(true);
    try {
      const result = copyReply(await backend.CopyAsOverride(plugin, formKey, target, false));
      setMessage(result.text);
      if (result.ok) onCopied?.(target);
    } catch (error) {
      setMessage(friendlyError(error instanceof Error ? error.message : String(error)).text);
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="read-only-banner" role="status">
      <p>{showCopy ? readOnlySentence(plugin) : readOnlyNoCopySentence(plugin)}</p>
      {canCopy && (
        <div className="read-only-banner-actions">
          <label>
            Copy into
            <select aria-label="Copy into plugin" value={target} onChange={e => setPicked(e.target.value)}>
              {editablePlugins.map(name => <option key={name} value={name}>{name}</option>)}
            </select>
          </label>
          <button type="button" className="sidebar-action-btn" disabled={busy || target === ''} onClick={copy}>
            Copy as override
          </button>
        </div>
      )}
      {message && <p className="read-only-banner-message">{message}</p>}
    </div>
  );
}
