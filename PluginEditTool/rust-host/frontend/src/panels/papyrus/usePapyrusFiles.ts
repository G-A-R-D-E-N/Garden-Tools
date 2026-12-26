import type { PapyrusHost } from '../../core/backend';
import type { DialogApi } from '../../core/useDialogs';
import { editorIndex } from './papyrusOffsets';
import { baseName } from './papyrusPanelHelpers';
import type { PapyrusDocument } from './usePapyrusDocument';

interface Options {
  papyrus: PapyrusHost | undefined;
  doc: PapyrusDocument;
  confirm: DialogApi['confirm'];
  appendLog: (line: string) => void;
  setSource: (value: string) => void;
}

export function usePapyrusFiles({ papyrus, doc, confirm, appendLog, setSource }: Options) {
  const { bufferPath, dirty } = doc;

  const loadIntoEditor = async (path: string) => {
    if (!papyrus || !path.trim()) return;
    if (!/\.psc$/i.test(path.trim())) { appendLog('✗ analyze -- needs a .psc (this reads source, not compiled .pex)'); return; }
    if (dirty && !await confirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: `Opening ${baseName(path)} replaces the buffer and discards unsaved edits to ${bufferPath ? baseName(bufferPath) : 'the untitled buffer'}.`,
    })) return;
    const text = await papyrus.ReadScript(path.trim());
    if (text.startsWith('ERR:')) { appendLog('✗ open -- ' + text.slice(4)); return; }
    doc.dropReferences();
    doc.setBuffer(text); doc.setBufferPath(path.trim()); doc.setDirty(false); doc.setSymbolInfo(null);
    appendLog('• opened ' + baseName(path));
  };

  const saveEditor = async () => {
    if (!papyrus || !bufferPath) return;
    const revision = doc.revision();
    const err = await papyrus.WriteScript(bufferPath, doc.buffer);
    if (err) { appendLog('✗ save -- ' + err.replace(/^ERR:/, '')); return; }
    if (doc.revision() === revision) doc.setDirty(false);
    appendLog('✓ saved ' + baseName(bufferPath));
  };

  const openFileAt = async (file: string, start: number, length: number, name: string) => {
    if (!papyrus) return;
    if (dirty && !await confirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: `Opening ${baseName(file)} replaces the buffer and discards unsaved edits.`,
    })) return;
    const text = await papyrus.ReadScript(file);
    if (text.startsWith('ERR:')) { appendLog('✗ open -- ' + text.slice(4)); return; }
    doc.dropReferences();
    doc.setBuffer(text); doc.setBufferPath(file); doc.setDirty(false); setSource(file);
    appendLog('• followed ' + name + ' -> ' + baseName(file));
    const from = editorIndex(text, start);
    const to = editorIndex(text, start + length);
    setTimeout(() => doc.revealSpan(from, to), 0);
  };

  return { loadIntoEditor, saveEditor, openFileAt };
}

export type PapyrusFiles = ReturnType<typeof usePapyrusFiles>;
