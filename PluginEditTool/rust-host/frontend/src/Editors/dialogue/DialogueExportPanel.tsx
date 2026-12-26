import { useRef, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import ReadOnlyFieldset from '../ReadOnlyFieldset';
import {
  parseHost, voiceFound, type DialogueExportResult, type DialogueImportResult, type LipResult, type VoiceLine,
} from './dialogueExportModel';

function download(name: string, parts: BlobPart[], type: string) {
  const url = URL.createObjectURL(new Blob(parts, { type }));
  const a = document.createElement('a');
  a.href = url;
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

const base64Bytes = (b64: string): Uint8Array => Uint8Array.from(atob(b64), c => c.charCodeAt(0));

interface PanelProps { plugin: string; questFormKey: string; onImported: () => void }

function ImportPreview({ preview, onApply }: { preview: DialogueImportResult; onApply: () => void }) {
  const skipped = preview.errors.length + preview.issues.length;
  return (
    <div>
      <p>{preview.applied} {preview.applied === 1 ? 'line' : 'lines'} would change, {preview.unchanged} unchanged,{' '}
        {skipped} skipped.</p>
      {skipped > 0 && (
        <ul className="dlg-problem" aria-label="Import problems">
          {preview.errors.map((message, i) => <li key={`e${i}`}>{message}</li>)}
          {preview.issues.map((issue, i) => <li key={i}>Line {issue.line}: {issue.message}</li>)}
        </ul>
      )}
      <button type="button" disabled={preview.applied === 0} onClick={onApply}>Apply import</button>
    </div>
  );
}

function VoiceReport({ voice, onMakeLip }: { voice: VoiceLine[]; onMakeLip: (line: VoiceLine) => void }) {
  const missing = voice.filter(l => !voiceFound(l)).length;
  return (
    <div>
      <p>{voice.length} {voice.length === 1 ? 'line' : 'lines'}, {missing} missing a voice file.</p>
      <table aria-label="Voice files">
        <thead><tr><th>Topic</th><th>Line</th><th>Voice type</th><th>Expected file</th><th>Status</th><th /></tr></thead>
        <tbody>
          {voice.map(l => (
            <tr key={`${l.infoFormKey}#${l.response}`} className={voiceFound(l) ? undefined : 'dlg-problem'}>
              <td>{l.topic}</td>
              <td title={l.text}>{l.response}</td>
              <td>{l.voiceType}</td>
              <td><code>{l.fuzPath}</code></td>
              <td>{voiceFound(l) ? 'Found' : 'Missing'}</td>
              <td><button type="button" onClick={() => onMakeLip(l)}>Generate lip</button></td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

export default function DialogueExportPanel({ plugin, questFormKey, onImported }: PanelProps) {
  const backend = getBackend();
  const [wholePlugin, setWholePlugin] = useState(false);
  const [status, setStatus] = useState<string | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [pending, setPending] = useState<{ text: string; name: string; preview: DialogueImportResult } | null>(null);
  const [voice, setVoice] = useState<VoiceLine[] | null>(null);
  const fileInput = useRef<HTMLInputElement>(null);
  const generation = useRef(0);
  const scope = wholePlugin ? '' : questFormKey;

  const run = async (work: () => Promise<void>) => {
    setError(null);
    try { await work(); } catch (e) { setError(errorText(e)); }
  };

  const exportText = () => run(async () => {
    if (!backend) return;
    const result = parseHost<DialogueExportResult>(await backend.ExportDialogue(plugin, scope));
    const name = `dialogueExport_${plugin}${wholePlugin ? '' : `_${questFormKey.split(':')[0]}`}.txt`;
    download(name, [result.text], 'text/tab-separated-values');
    setStatus(`Exported ${result.rows} ${result.rows === 1 ? 'line' : 'lines'} to ${name}. ${result.missingVoice} without a voice file.`);
  });

  const chooseFile = (file: File | undefined) => run(async () => {
    generation.current += 1;
    setPending(null);
    if (!backend || !file) return;
    const text = await file.text();
    const preview = parseHost<DialogueImportResult>(await backend.ImportDialogue(plugin, text, false));
    setPending({ text, name: file.name, preview });
    setStatus(null);
  });

  const applyImport = () => run(async () => {
    if (!backend || !pending) return;
    const started = generation.current;
    const done = parseHost<DialogueImportResult>(await backend.ImportDialogue(plugin, pending.text, true));
    setStatus(`Imported ${done.applied} changed ${done.applied === 1 ? 'line' : 'lines'} from ${pending.name}. Save the plugin to keep them.`);
    onImported();
    if (generation.current !== started) return;
    setPending(null);
    if (fileInput.current) fileInput.current.value = '';
  });

  const checkVoice = () => run(async () => {
    if (!backend) return;
    const report = parseHost<{ lines: VoiceLine[] }>(await backend.GetVoiceReport(plugin, scope));
    setVoice(report.lines);
  });

  const makeLip = (line: VoiceLine) => run(async () => {
    if (!backend) return;
    const lip = parseHost<LipResult>(await backend.GenerateLip(plugin, line.infoFormKey, line.response, 0));
    download(lip.fileName, [base64Bytes(lip.lipBase64) as BlobPart], 'application/octet-stream');
    setStatus(`Saved ${lip.fileName}: ${lip.frames} frames for ${lip.seconds.toFixed(1)} s (${lip.durationSource}). Use Audio, Make Fuz to pack it with the WAV.`);
  });

  return (
    <section className="dlg-pane" aria-label="Export and voice">
      <div className="dlg-pane-head"><h4>Export and voice</h4></div>
      <fieldset className="dlg-form">
        <legend>Export dialogue</legend>
        <label><input type="radio" name="dlg-export-scope" checked={!wholePlugin} onChange={() => setWholePlugin(false)} /> This quest</label>
        <label><input type="radio" name="dlg-export-scope" checked={wholePlugin} onChange={() => setWholePlugin(true)} /> Whole plugin</label>
        <button type="button" onClick={() => void exportText()}>Export tab-separated file</button>
        <button type="button" onClick={() => void checkVoice()}>Check voice files</button>
      </fieldset>
      <ReadOnlyFieldset>
        <fieldset className="dlg-form">
          <legend>Import edited text</legend>
          <input ref={fileInput} type="file" accept=".txt,.tsv,text/plain" aria-label="Dialogue export file"
            onChange={e => void chooseFile(e.target.files?.[0])} />
          {pending && <ImportPreview preview={pending.preview} onApply={() => void applyImport()} />}
        </fieldset>
      </ReadOnlyFieldset>
      {error && <p role="alert" className="dlg-problem">{error}</p>}
      {status && <p role="status" className="dlg-muted">{status}</p>}
      {voice && <VoiceReport voice={voice} onMakeLip={line => void makeLip(line)} />}
    </section>
  );
}
