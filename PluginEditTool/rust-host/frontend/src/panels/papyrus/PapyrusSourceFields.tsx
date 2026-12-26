import { useState, type DragEvent } from 'react';
import type { PapyrusHost } from '../../core/backend';
import DataFilePicker from '../../dataFiles/DataFilePicker';
import { sourceLabel } from '../../dataFiles/dataFilesClient';
import { errorText } from './papyrusPanelHelpers';
import type { PapyrusSettings } from './usePapyrusSettings';

interface Props {
  papyrus: PapyrusHost | undefined;
  settings: PapyrusSettings;
  loadIntoEditor: (path: string) => Promise<void>;
  appendLog: (line: string) => void;
  onError: (note: string) => void;
}

function useScriptDrop({ papyrus, settings, loadIntoEditor, appendLog }: Props) {
  const [dragOver, setDragOver] = useState(false);
  const { mode, setMode, setSource } = settings;

  const onDrop = async (e: DragEvent) => {
    e.preventDefault(); setDragOver(false);
    if (!papyrus) return;
    const f = e.dataTransfer.files?.[0];
    if (!f) return;
    try {
      const buf = await f.arrayBuffer();
      let bin = ''; const bytes = new Uint8Array(buf);
      for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
      const b64 = btoa(bin);
      const path = await papyrus.StageDroppedFile(f.name, b64);
      if (path.startsWith('ERR:')) { appendLog('✗ drop failed -- ' + path); return; }
      setSource(path);
      if (mode === 'analyze' && /\.psc$/i.test(f.name)) { await loadIntoEditor(path); return; }
      if (/\.pex$/i.test(f.name)) setMode('decompile');
      else if (/\.psc$/i.test(f.name)) setMode('compile');
      appendLog('• dropped ' + f.name + ' -> source set');
    } catch (err) {
      appendLog('✗ drop failed -- ' + errorText(err));
    }
  };

  return { dragOver, setDragOver, onDrop };
}

export function PapyrusSourceFields(props: Props) {
  const { papyrus, settings, appendLog, onError } = props;
  const { mode, source, setSource, output, setOutput, setWrite } = settings;
  const { dragOver, setDragOver, onDrop } = useScriptDrop(props);
  const unavailable = !papyrus;

  const browseSourceFile = async () => {
    if (!papyrus) return;
    const filter = mode === 'decompile'
      ? 'Compiled Papyrus (*.pex)|*.pex|All files|*.*'
      : 'Papyrus source (*.psc)|*.psc|All files|*.*';
    const p = await papyrus.BrowseForFile('Select a script', filter);
    if (p) setSource(p);
  };
  const browseSourceFolder = async () => { if (papyrus) { const p = await papyrus.BrowseForFolder('Select a scripts folder'); if (p) setSource(p); } };
  const browseOutput = async () => { if (papyrus) { const p = await papyrus.BrowseForFolder('Select an output folder'); if (p) { setOutput(p); setWrite(true); } } };

  return (
    <>
      <label className="papyrus-field">
        <span>{mode === 'decompile' ? 'Source .pex (file, folder, or whole mod)'
          : mode === 'analyze' ? 'Script .psc to open' : 'Source .psc (file or folder)'}</span>
        <div
          className={`papyrus-drop ${dragOver ? 'over' : ''}`}
          onDragOver={e => { e.preventDefault(); setDragOver(true); }}
          onDragLeave={() => setDragOver(false)}
          onDrop={onDrop}
        >
          <input value={source} onChange={e => setSource(e.target.value)} placeholder="Path, or drag a .pex/.psc file here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseSourceFile} disabled={unavailable}>File…</button>
          <button className="sidebar-action-btn" onClick={browseSourceFolder} disabled={unavailable}>Folder…</button>
        </div>
      </label>
      <DataFilePicker key={mode} extensions={mode === 'decompile' ? ['.pex'] : ['.psc']} kind={mode === 'decompile' ? 'compiled script' : 'script source'}
        disabled={unavailable} defaultOpen={!source} onError={message => onError('Error: ' + message)}
        onOpen={file => { setSource(file.diskPath); appendLog(`• picked ${file.path} from ${sourceLabel(file)}`); }} />

      {mode !== 'analyze' && (
        <label className="papyrus-field">
          <span>Output folder {mode === 'decompile' ? '(saving on by default)' : '(default: source folder)'}</span>
          <div className="papyrus-input-row">
            <input value={output} onChange={e => setOutput(e.target.value)} placeholder="(default: alongside the source)" />
            <button className="sidebar-action-btn" onClick={browseOutput} disabled={unavailable}>Folder…</button>
          </div>
        </label>
      )}
    </>
  );
}
