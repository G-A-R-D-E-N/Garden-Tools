import { useState, type DragEvent } from 'react';
import { Palette, Play, X } from 'lucide-react';
import { getMaterial, type MaterialField } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import MaterialEditor from '../nif/MaterialEditor';
import PbrUpgrade from './PbrUpgrade';
import DataFilePicker from '../../dataFiles/DataFilePicker';
import { sourceLabel, type OpenedDataFile } from '../../dataFiles/dataFilesClient';
import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';

const LS_KEY = 'material.path';
const FILE_FILTER = 'FO4 material (*.bgsm;*.bgem)|*.bgsm;*.bgem|BGSM lighting material (*.bgsm)|*.bgsm|BGEM effect material (*.bgem)|*.bgem|All files|*.*';
const JSON_FILTER = 'Material JSON (*.json)|*.json|All files|*.*';
const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

type Material = NonNullable<ReturnType<typeof getMaterial>>;

interface MaterialIo {
  material: Material;
  confirm: ReturnType<typeof useDialogs>['confirm'];
  setError: (error: string) => void;
  appendLog: (line: string) => void;
}

const failed = (reply: string) => reply.startsWith('Error:') ? reply.slice(6).trim() : '';

async function exportMaterialJson({ material, confirm, setError, appendLog }: MaterialIo, loadedPath: string) {
  const out = await material.BrowseForSave('Export material JSON', JSON_FILTER);
  if (!out) return;
  setError('');
  let reply = await material.ToJson(loadedPath, out, false);
  if (failed(reply).startsWith('Output already exists')) {
    if (!await confirm({ title: 'Replace JSON file?', danger: true, confirmLabel: 'Replace', message: `${baseName(out)} already exists. Replace it with this material's JSON?` })) return;
    reply = await material.ToJson(loadedPath, out, true);
  }
  if (failed(reply)) setError('Export failed: ' + failed(reply));
  else appendLog(`• ${reply}`);
}

async function importMaterialJson({ material, confirm, setError, appendLog }: MaterialIo, open: (path: string) => void) {
  const source = await material.BrowseForFile('Select a material JSON', JSON_FILTER);
  if (!source) return;
  const out = await material.BrowseForSave('Save the material as', FILE_FILTER);
  if (!out) return;
  setError('');
  let reply = await material.FromJson(source, out, false);
  if (failed(reply).startsWith('Output already exists')) {
    if (!await confirm({ title: 'Replace material?', danger: true, confirmLabel: 'Replace', message: `${baseName(out)} already exists. Replace it with the material built from the JSON?` })) return;
    reply = await material.FromJson(source, out, true);
  }
  if (failed(reply)) { setError('Import failed: ' + failed(reply)); return; }
  appendLog(`• ${reply}`);
  open(out);
}

async function convertMaterialFolder(
  { material, confirm, setError, appendLog }: MaterialIo,
  direction: 'toJson' | 'fromJson',
) {
  const folder = await material.BrowseForFolder(direction === 'toJson' ? 'Folder of materials to export as JSON' : 'Folder of material JSON files to rebuild');
  if (!folder) return;
  setError('');
  try {
    const plan = JSON.parse(await material.ConvertFolder(folder, direction, true, false)) as { error?: string; wouldConvert?: number; skippedExisting?: number };
    if (plan.error) throw new Error(plan.error);
    const count = plan.wouldConvert ?? 0;
    if (count === 0) { appendLog(`• nothing to convert in ${baseName(folder)} (${plan.skippedExisting ?? 0} already done)`); return; }
    const noun = direction === 'toJson' ? 'materials to JSON files beside them' : 'JSON files to materials beside them';
    if (!await confirm({ title: 'Convert folder?', confirmLabel: 'Convert', message: `${count} ${noun} in ${baseName(folder)}. ${plan.skippedExisting ?? 0} existing outputs are kept as they are.` })) return;
    const done = JSON.parse(await material.ConvertFolder(folder, direction, false, false)) as { error?: string; converted?: number; skippedExisting?: number; failed?: number; failures?: { input: string; error: string }[] };
    if (done.error) throw new Error(done.error);
    appendLog(`• converted ${done.converted ?? 0}, skipped ${done.skippedExisting ?? 0}, failed ${done.failed ?? 0}`);
    if (done.failed) setError(`Some files failed: ${(done.failures ?? []).slice(0, 3).map(f => `${baseName(f.input)}: ${f.error}`).join('; ')}`);
  } catch (e) { setError('Folder conversion failed: ' + errorText(e)); }
}

function useMaterialDocument(material: ReturnType<typeof getMaterial>, confirm: MaterialIo['confirm']) {
  const [path, setPath] = useState(() => localStorage.getItem(LS_KEY) ?? '');
  const [fields, setFields] = useState<MaterialField[] | null>(null);
  const [loadedPath, setLoadedPath] = useState('');
  const [summary, setSummary] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const [dirty, setDirty] = useState(false);
  const [stagedPaths, setStagedPaths] = useState<ReadonlySet<string>>(() => new Set());
  const [log, setLog] = useState<string[]>([]);
  const appendLog = (line: string) => setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 20));

  const setPathPersisted = (p: string) => { setPath(p); localStorage.setItem(LS_KEY, p); };
  const confirmDiscard = async (message: string) => !dirty || confirm({ title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard', message });

  const load = async (target?: string) => {
    const p = (target ?? path).trim();
    if (!material || !p) return;
    if (p !== loadedPath && !await confirmDiscard(`Loading ${baseName(p)} replaces the open material and discards its unsaved edits.`)) return;
    setBusy(true); setError('');
    try {
      const parsed = JSON.parse(await material.Inspect(p)) as { fileName?: string; version?: number; format?: string; fields?: MaterialField[]; error?: string };
      if (parsed.error) throw new Error(parsed.error);
      if (!parsed.fields) throw new Error('no fields');
      setFields(parsed.fields);
      setLoadedPath(p);
      setSummary(parsed.fileName ? `${parsed.fileName} (${parsed.format ?? 'BGSM'} v${parsed.version})` : '');
      appendLog(`• loaded material ${baseName(p)}`);
    } catch (e) {
      setFields(null);
      setLoadedPath('');
      setSummary('');
      setError('Could not load material: ' + errorText(e));
    } finally { setBusy(false); }
  };

  const markStaged = (staged: string) => setStagedPaths(prev => new Set(prev).add(staged));

  return {
    path, setPathPersisted, fields, loadedPath, summary, setSummary, error, setError, busy, setDirty,
    stagedPaths, markStaged, log, appendLog, confirmDiscard, load,
  };
}

type MaterialDocument = ReturnType<typeof useMaterialDocument>;

function MaterialDropZone({ material, doc }: { material: ReturnType<typeof getMaterial>; doc: MaterialDocument }) {
  const { path, setPathPersisted, setError, markStaged, load } = doc;
  const [dragOver, setDragOver] = useState(false);

  const onDrop = async (e: DragEvent) => {
    e.preventDefault(); setDragOver(false);
    const f = e.dataTransfer.files?.[0];
    if (!material || !f) return;
    if (!/\.bg(sm|em)$/i.test(f.name)) { setError('Drop a .bgsm or .bgem file.'); return; }
    try {
      const bytes = new Uint8Array(await f.arrayBuffer());
      let bin = '';
      for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
      const staged = await material.StageDroppedFile(f.name, btoa(bin));
      if (staged.startsWith('ERR:')) { setError('Drop failed: ' + staged); return; }
      markStaged(staged);
      setPathPersisted(staged);
      void load(staged);
    } catch (err) { setError('Drop failed: ' + errorText(err)); }
  };

  return (
    <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
         onDragOver={e => { e.preventDefault(); setDragOver(true); }}
         onDragLeave={() => setDragOver(false)} onDrop={e => void onDrop(e)}>
      <input value={path} onChange={e => setPathPersisted(e.target.value)} placeholder="Path, or drag a .bgsm/.bgem here…"
             onKeyDown={e => { if (e.key === 'Enter') void load(); }} />
    </div>
  );
}

function MaterialSidebar({ material, doc, confirm, upgradeOpen, onToggleUpgrade }: {
  material: ReturnType<typeof getMaterial>;
  doc: MaterialDocument;
  confirm: MaterialIo['confirm'];
  upgradeOpen: boolean;
  onToggleUpgrade: () => void;
}) {
  const unavailable = !material;
  const { path, setPathPersisted, loadedPath, summary, setSummary, setError, busy, markStaged, log, appendLog, load } = doc;

  const browse = async () => {
    if (!material) return;
    const p = await material.BrowseForFile('Select a material', FILE_FILTER);
    if (p) { setPathPersisted(p); void load(p); }
  };

  const openDataFile = (file: OpenedDataFile) => {
    if (file.archived) markStaged(file.diskPath);
    appendLog(`• picked ${file.path} from ${sourceLabel(file)}`);
    setPathPersisted(file.diskPath);
    void load(file.diskPath);
  };

  const guard = async (action: () => Promise<void>) => {
    try { await action(); } catch (e) { setError(errorText(e)); }
  };

  const openImported = (out: string) => {
    setPathPersisted(out);
    void load(out);
  };
  const io = (ready: Material) => ({ material: ready, confirm, setError, appendLog });
  const convertFolder = (direction: 'toJson' | 'fromJson') => {
    if (material) void convertMaterialFolder(io(material), direction);
  };
  const exportJson = async () => {
    if (material && loadedPath) await exportMaterialJson(io(material), loadedPath);
  };
  const importJson = async () => {
    if (material) await importMaterialJson(io(material), openImported);
  };

  return (
    <div className="papyrus-form nif-edit-sidebar">
      <div className="nif-edit-picker">
        <MaterialDropZone material={material} doc={doc} />
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={() => void browse()} disabled={unavailable}>Browse…</button>
          <button className="papyrus-run nif-load-btn" onClick={() => void load()} disabled={busy || unavailable || !path.trim()}>
            <Play size={13} /> {busy ? 'Loading…' : 'Load Material'}
          </button>
        </div>
        <DataFilePicker extensions={['.bgsm', '.bgem']} kind="material" onOpen={openDataFile} onError={setError} disabled={unavailable} defaultOpen={!loadedPath} />
        <DataFilePicker extensions={['.dds']} kind="texture" label="Textures (DDS)…" onOpen={file => {
          appendLog(`Texture: ${file.path} (${file.diskPath})`);
          setError('');
          void Promise.resolve()
            .then(() => navigator.clipboard.writeText(file.path))
            .then(() => setSummary(`Copied texture path: ${file.path}`))
            .catch(() => setError(`Could not copy the texture path: ${file.path}`));
        }} onError={setError} disabled={unavailable} />
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={() => void guard(exportJson)} disabled={unavailable || !loadedPath}>Export JSON…</button>
          <button className="sidebar-action-btn" onClick={() => void guard(importJson)} disabled={unavailable}>Import JSON…</button>
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={() => convertFolder('toJson')} disabled={unavailable}>Folder to JSON…</button>
          <button className="sidebar-action-btn" onClick={() => convertFolder('fromJson')} disabled={unavailable}>Folder from JSON…</button>
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={onToggleUpgrade} disabled={unavailable} aria-pressed={upgradeOpen}>
            {upgradeOpen ? 'Close PBR upgrade' : 'Upgrade to PBR…'}
          </button>
        </div>
        {summary && <span className="nif-geo-info">{summary}</span>}
        {log[0] && <span className="nif-geo-info" aria-label="Last message">{log[0]}</span>}
      </div>
    </div>
  );
}

export default function MaterialPanel({ onClose }: { onClose: () => void }) {
  const { confirm } = useDialogs();
  const material = getMaterial();
  const unavailable = !material;
  const doc = useMaterialDocument(material, confirm);
  const { fields, loadedPath, error, setDirty, stagedPaths, appendLog, confirmDiscard, load } = doc;
  const [upgradeOpen, setUpgradeOpen] = useState(false);
  const upgradeSource = /\.bgsm$/i.test(loadedPath) && !stagedPaths.has(loadedPath) ? loadedPath : '';

  const requestClose = async () => {
    if (await confirmDiscard('Closing discards the unsaved edits in the open material.')) onClose();
  };

  return (
    <div className="papyrus-overlay" onClick={() => void requestClose()}>
      <div className="papyrus-modal glass-panel nif-modal nif-modal-wide" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Palette size={16} /> Materials</span>
          <button className="papyrus-close" onClick={() => void requestClose()} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">Material bridge not available -- run the desktop app (not the browser dev server).</div>}
        {fields && error && <div className="papyrus-warn" role="alert">{error}</div>}

        <div className="papyrus-body nif-edit-body">
          <MaterialSidebar material={material} doc={doc} confirm={confirm}
            upgradeOpen={upgradeOpen} onToggleUpgrade={() => setUpgradeOpen(open => !open)} />
          <div className="papyrus-output nif-view-output">
            {upgradeOpen && material && (
              <PbrUpgrade material={material} confirm={confirm} appendLog={appendLog} initialSource={upgradeSource} />
            )}
            <div style={{ display: upgradeOpen ? 'none' : 'contents' }}>
              {fields && material ? (
                <MaterialEditor key={loadedPath} fields={fields} path={loadedPath} material={material}
                  stagedCopy={stagedPaths.has(loadedPath)}
                  onSaved={() => void load(loadedPath)} onDirtyChange={setDirty} appendLog={appendLog} />
              ) : (
                <div className="nif-view-empty">
                  {unavailable ? 'Material bridge unavailable.' : error || 'Pick or drag a .bgsm or .bgem, then Load Material.'}
                </div>
              )}
            </div>
          </div>
        </div>
      </div>
    </div>
  );
}
