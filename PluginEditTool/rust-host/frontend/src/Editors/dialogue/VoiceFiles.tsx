import { useEffect, useRef, useState } from 'react';
import { getAudio, getBackend, getNif } from '../../core/backend';
import { errorText } from '../../core/errors';
import { parseAssetSources, type SourceRow } from '../../assetBrowser/sources/assetSources';

interface VoiceTypeOption {
  editorId: string;
}

interface PathRow {
  path: string;
  extension: string;
  source: SourceRow | null | undefined;
  failure?: string;
}

const EXTENSIONS = ['fuz', 'hkx'];

async function listVoiceTypes(): Promise<VoiceTypeOption[]> {
  const backend = getBackend();
  if (!backend) return [];
  const rows = JSON.parse(await backend.GetRecordsOfType('VTYP', '', 5000, 0)) as { EditorID?: string }[];
  const seen = new Set<string>();
  const out: VoiceTypeOption[] = [];
  for (const row of rows) {
    if (row.EditorID && !seen.has(row.EditorID)) {
      seen.add(row.EditorID);
      out.push({ editorId: row.EditorID });
    }
  }
  return out.sort((a, b) => a.editorId.localeCompare(b.editorId));
}

async function expectedPath(plugin: string, info: string, voiceType: string, index: number, extension: string) {
  const backend = getBackend();
  if (!backend) throw new Error('The backend is not connected.');
  const raw = await backend.GetVoicePath(plugin, info, voiceType, undefined, extension);
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as { error?: string; paths?: string[] };
  if (parsed.error) throw new Error(parsed.error);
  const path = parsed.paths?.[index];
  if (!path) throw new Error('This reply has no voice file for that line.');
  return path;
}

async function resolve(path: string): Promise<SourceRow | null> {
  const nif = getNif();
  if (!nif?.ResolveAsset) return null;
  return parseAssetSources(await nif.ResolveAsset(path, false, 50))?.winner ?? null;
}

interface Props {
  plugin: string;
  info: string;
  index: number;
}

function useVoiceLookup(open: boolean, { plugin, info, index }: Props, voiceType: string) {
  const [types, setTypes] = useState<VoiceTypeOption[] | null>(null);
  const [rows, setRows] = useState<PathRow[]>([]);
  const [problem, setProblem] = useState('');
  const generation = useRef(0);

  useEffect(() => {
    if (!open || types) return;
    let live = true;
    listVoiceTypes().then(list => { if (live) setTypes(list); },
      e => { if (live) setProblem(errorText(e)); });
    return () => { live = false; };
  }, [open, types]);

  useEffect(() => {
    const mine = ++generation.current;
    setRows([]);
    setProblem('');
    if (!open || !voiceType) return;
    (async () => {
      try {
        const next: PathRow[] = [];
        let failed = '';
        for (const extension of EXTENSIONS) {
          try {
            const path = await expectedPath(plugin, info, voiceType, index, extension);
            next.push({ path, extension, source: undefined });
          } catch (e) {
            failed = errorText(e);
          }
        }
        if (generation.current !== mine) return;
        setRows(next);
        setProblem(failed);
        const resolved = await Promise.allSettled(next.map(row => resolve(row.path)));
        if (generation.current !== mine) return;
        setRows(next.map((row, i) => {
          const found = resolved[i];
          return found.status === 'fulfilled' ? { ...row, source: found.value } : { ...row, source: null, failure: errorText(found.reason) };
        }));
      } catch (e) {
        if (generation.current === mine) setProblem(errorText(e));
      }
    })();
  }, [open, plugin, info, index, voiceType]);

  return { types, rows, problem };
}

async function playVoice(path: string): Promise<void> {
  const nif = getNif();
  const audio = getAudio();
  if (!nif?.ResolveAsset || !audio?.PreviewSound) throw new Error('Playback is not available here.');
  const found = JSON.parse(await nif.ResolveAsset(path, true, 50)) as { ExtractedTo?: string; error?: string };
  if (!found.ExtractedTo) throw new Error(found.error ?? 'The voice file was not found.');
  const preview = JSON.parse(await audio.PreviewSound(found.ExtractedTo)) as { dataUrl?: string; error?: string };
  if (!preview.dataUrl) throw new Error(preview.error ?? 'The voice file could not be decoded.');
  await new Audio(preview.dataUrl).play();
}

export default function VoiceFiles({ plugin, info, index }: Props) {
  const [open, setOpen] = useState(false);
  const [voiceType, setVoiceType] = useState('');
  const [note, setNote] = useState('');
  const { types, rows, problem } = useVoiceLookup(open, { plugin, info, index }, voiceType);

  const play = async (path: string) => {
    setNote('');
    try {
      await playVoice(path);
    } catch (e) {
      setNote(errorText(e));
    }
  };

  return (
    <section className="dlg-group dlg-voice" aria-label="Voice files">
      <button type="button" aria-expanded={open} onClick={() => setOpen(v => !v)}>Voice files</button>
      {open && (
        <div className="dlg-voice-body">
          <label htmlFor="dlg-voice-type">Voice type</label>
          <select id="dlg-voice-type" value={voiceType} onChange={e => setVoiceType(e.target.value)}>
            <option value="">Pick a voice type</option>
            {(types ?? []).map(t => <option key={t.editorId} value={t.editorId}>{t.editorId}</option>)}
          </select>
          {problem && <p role="alert" className="dlg-problem">{problem}</p>}
          {rows.length > 0 && (
            <ul className="dlg-voice-list">
              {rows.map(row => (
                <li key={row.extension}>
                  <code>{row.path}</code>{' '}
                  <span>
                    {row.failure ? `Could not check: ${row.failure}`
                      : row.source === undefined ? 'Checking…'
                        : row.source ? `Found in ${row.source.label} (${row.source.detail})` : 'Not found'}
                  </span>
                  {row.extension === 'fuz' && row.source && (
                    <button type="button" onClick={() => void play(row.path)}>Play</button>
                  )}
                </li>
              ))}
            </ul>
          )}
          {note && <p role="alert" className="dlg-problem">{note}</p>}
        </div>
      )}
    </section>
  );
}
