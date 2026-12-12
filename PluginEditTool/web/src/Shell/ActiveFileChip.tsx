import { useCallback, useEffect, useRef, useState } from 'react';
import { FileEdit } from 'lucide-react';
import { getBackend } from '../core/backend';
import { pruneActiveFile, setActiveFile, useActiveFile } from '../core/activeFile';
import { subscribePluginChanged } from '../panels/plugin/pluginChangedBus';
import './ActiveFileChip.css';

async function readEditable(isLatest: () => boolean): Promise<string[] | null> {
  const backend = getBackend();
  if (!backend) return null;
  try {
    const list = JSON.parse(await backend.GetActivePlugins()) as { Name: string; Editable: boolean }[];
    if (!Array.isArray(list) || !isLatest()) return null;
    pruneActiveFile(list);
    return list.filter(p => p.Editable).map(p => p.Name);
  } catch {
    return null;
  }
}

export default function ActiveFileChip() {
  const active = useActiveFile();
  const [open, setOpen] = useState(false);
  const [editable, setEditable] = useState<string[]>([]);
  const wrapRef = useRef<HTMLDivElement>(null);
  const loadSeq = useRef(0);

  const load = useCallback(async () => {
    const seq = ++loadSeq.current;
    const names = await readEditable(() => seq === loadSeq.current);
    if (names) setEditable(names);
  }, []);

  useEffect(() => {
    void load();
    const off = subscribePluginChanged(() => { void load(); });
    return () => { loadSeq.current = -1; off(); };
  }, [load]);

  useEffect(() => {
    if (!open) return undefined;
    const onDown = (e: MouseEvent) => {
      if (!wrapRef.current?.contains(e.target as Node)) setOpen(false);
    };
    document.addEventListener('mousedown', onDown);
    return () => document.removeEventListener('mousedown', onDown);
  }, [open]);

  const choose = (name: string | null) => { setActiveFile(name); setOpen(false); };

  return (
    <div className="active-file" ref={wrapRef}>
      <button
        type="button"
        className={`active-file-chip ${active ? 'on' : ''}`}
        onClick={() => { setOpen(o => !o); void load(); }}
        title={active
          ? `Edits go to ${active} by default. Click to change.`
          : 'No active file. Pick the plugin your edits should go to by default.'}
        aria-haspopup="listbox"
        aria-expanded={open}
      >
        <FileEdit size={13} strokeWidth={1.65} />
        <span>{active ?? 'No active file'}</span>
      </button>
      {open && (
        <div className="active-file-menu glass-panel" role="listbox" aria-label="Active file">
          {editable.length === 0 && (
            <div className="active-file-empty">No editable plugin is loaded. Create a new one when you save an edit.</div>
          )}
          {editable.map(name => (
            <button
              key={name}
              type="button"
              role="option"
              aria-selected={name === active}
              className={`active-file-item ${name === active ? 'on' : ''}`}
              onClick={() => choose(name)}
            >
              {name}
            </button>
          ))}
          {active && (
            <button type="button" className="active-file-item active-file-clear" onClick={() => choose(null)}>
              Clear active file
            </button>
          )}
        </div>
      )}
    </div>
  );
}
