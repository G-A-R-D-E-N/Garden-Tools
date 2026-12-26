import type { Dispatch, RefObject, SetStateAction } from 'react';
import type { MaterialHost } from '../../core/backend';

export async function saveMaterial({ path, material, edits, stagedCopy, saveRequestRef, setSaving, setEdits, onSaved, appendLog }: {
  path: string;
  material: MaterialHost;
  edits: Record<string, string>;
  stagedCopy: boolean;
  saveRequestRef: RefObject<number>;
  setSaving: (saving: boolean) => void;
  setEdits: Dispatch<SetStateAction<Record<string, string>>>;
  onSaved: () => void;
  appendLog: (line: string) => void;
}) {
  if (stagedCopy) {
    appendLog('✗ this is a temporary copy of a dropped material -- use Browse… to open the original file to save');
    return;
  }
  const requestId = ++saveRequestRef.current;
  const targetPath = path;
  const sent = { ...edits };
  const payload = JSON.stringify(sent);
  const name = targetPath.split(/[\\/]/).pop() || targetPath;
  setSaving(true);
  try {
    const res = await material.SetFields(targetPath, payload, '', true);
    const ok = /^Set \d+ field/.test(res);
    if (requestId !== saveRequestRef.current) {
      appendLog(`${ok ? '✓' : '✗'} ${ok ? `saved ${name} (${res})` : `save failed ${name} -- ${res}`}`);
      return;
    }
    appendLog(`${ok ? '✓' : '✗'} ${ok ? res : 'save failed -- ' + res}`);
    if (ok) {
      setEdits(prev => {
        const next = { ...prev };
        for (const [k, v] of Object.entries(sent)) if (next[k] === v) delete next[k];
        return next;
      });
    }
    onSaved();
  } catch (e) {
    const msg = e instanceof Error ? e.message : String(e);
    if (requestId !== saveRequestRef.current) {
      appendLog(`✗ save failed ${name} -- ${msg}`);
      return;
    }
    appendLog('✗ save failed -- ' + msg);
  } finally {
    if (requestId === saveRequestRef.current) setSaving(false);
  }
}
