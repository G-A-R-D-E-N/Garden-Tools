import { useRef, useState } from 'react';
import type { VoiceHost, VoiceListing, VoiceRow } from '../../core/hosts/voice';
import { useStored, useTask } from './voiceHooks';
import { PathField, OverwriteBox, StatusLine } from './voiceShared';

const PAGE = 100;
const SUBTITLE_HINTS = {
  loaded: '',
  selectPlugin: 'Pick a plugin to see and search its subtitles.',
  noEnvironment: 'Load a Fallout 4 Data folder or MO2 profile to see subtitles.',
  notLoaded: 'This plugin is not in the loaded load order, so there are no subtitles.',
};

export default function BrowserTab({ voice }: { voice: VoiceHost }) {
  const [plugin, setPlugin] = useState('');
  const [voiceType, setVoiceType] = useState('');
  const [search, setSearch] = useState('');
  const [applied, setApplied] = useState({ plugin: '', voiceType: '', search: '' });
  const [listing, setListing] = useState<VoiceListing | null>(null);
  const [playback, setPlayback] = useState<{ path: string; url: string } | null>(null);
  const [outDir, setOutDir] = useStored('extractDir', '');
  const [format, setFormat] = useStored('extractFormat', 'wav');
  const [overwrite, setOverwrite] = useState(false);
  const request = useRef(0);
  const { busy, status, run } = useTask();

  const load = (query: { plugin: string; voiceType: string; offset: number; search?: string }) => run(async () => {
    const id = ++request.current;
    const term = (query.search ?? applied.search).trim();
    const next = await voice.ListVoiceFiles({ plugin: query.plugin, voiceType: query.voiceType, offset: query.offset, search: term, limit: PAGE });
    if (id !== request.current) return;
    setApplied({ plugin: query.plugin, voiceType: query.voiceType, search: term });
    setListing(next);
  });

  const play = (row: VoiceRow) => run(async () => {
    setPlayback(null);
    const preview = await voice.PreviewVoiceFile(row.path);
    setPlayback({ path: row.path, url: preview.dataUrl });
  });

  const extract = (row: VoiceRow) => run(async () => {
    const reply = await voice.ExtractVoiceFile(row.path, outDir.trim(), format === 'original' ? 'original' : 'wav', overwrite);
    return `Extracted ${reply.outputPath}`;
  });

  const rows = listing?.rows ?? [];
  const first = listing?.offset ?? 0;

  return (
    <div className="voice-single">
      <form className="voice-filters" onSubmit={e => { e.preventDefault(); void load({ plugin, voiceType, offset: 0, search }); }}>
        <select aria-label="Plugin" value={plugin} disabled={busy} onChange={e => {
          setPlugin(e.target.value);
          setVoiceType('');
          void load({ plugin: e.target.value, voiceType: '', offset: 0, search });
        }}>
          <option value="">All plugins</option>
          {listing?.plugins.map(p => <option key={p.name} value={p.name}>{p.name} ({p.count})</option>)}
        </select>
        <select aria-label="Voice type" value={voiceType} disabled={busy} onChange={e => {
          setVoiceType(e.target.value);
          void load({ plugin, voiceType: e.target.value, offset: 0, search });
        }}>
          <option value="">All voice types</option>
          {listing?.voiceTypes.map(v => <option key={v.name} value={v.name}>{v.name} ({v.count})</option>)}
        </select>
        <input aria-label="Search voice files" value={search} placeholder="Subtitle, path or form ID" onChange={e => setSearch(e.target.value)} />
        <button type="submit" className="sidebar-action-btn" disabled={busy}>{listing ? 'Search' : 'Load voice files'}</button>
      </form>
      <PathField label="Extract to folder" value={outDir} onChange={setOutDir} browse={{ kind: 'folder', title: 'Select the extract folder' }} />
      <div className="voice-actions">
        <select aria-label="Extract format" value={format} onChange={e => setFormat(e.target.value)}>
          <option value="wav">As WAV (plus LIP from FUZ)</option>
          <option value="original">Original file</option>
        </select>
        <OverwriteBox checked={overwrite} onChange={setOverwrite} />
      </div>
      {playback && (
        <div className="voice-actions">
          <audio aria-label="Voice preview" controls autoPlay src={playback.url} />
          <span className="voice-muted">{playback.path}</span>
        </div>
      )}
      <StatusLine status={status} />
      {listing && (
        <>
          <div className="voice-actions">
            <span className="voice-muted">
              {listing.total ? `${first + 1}-${first + rows.length} of ${listing.total}` : 'No voice files match.'}
              {listing.namelessArchives > 0 && ` (${listing.namelessArchives} archives without file names were not searched)`}
            </span>
            <button type="button" className="sidebar-action-btn" disabled={busy || first === 0}
                    onClick={() => load({ plugin: applied.plugin, voiceType: applied.voiceType, offset: Math.max(0, first - PAGE) })}>Previous</button>
            <button type="button" className="sidebar-action-btn" disabled={busy || first + rows.length >= listing.total}
                    onClick={() => load({ plugin: applied.plugin, voiceType: applied.voiceType, offset: first + PAGE })}>Next</button>
          </div>
          {listing.subtitles && SUBTITLE_HINTS[listing.subtitles] && (
            <div className="voice-muted">{SUBTITLE_HINTS[listing.subtitles]}</div>
          )}
          <div className="voice-table">
            <table>
              <thead><tr><th>Plugin</th><th>Voice type</th><th>Info form</th><th>Line</th><th>Subtitle</th><th>File</th><th>Source</th><th /></tr></thead>
              <tbody>
                {rows.map(row => (
                  <tr key={row.path}>
                    <td>{row.plugin}</td>
                    <td>{row.voiceType}</td>
                    <td>{row.formId ?? ''}</td>
                    <td>{row.response ?? ''}</td>
                    <td>{row.text ?? ''}</td>
                    <td title={row.path}>{row.path.split(/[\\/]/).pop()}</td>
                    <td>{row.archive ? 'Archive' : 'Loose'}</td>
                    <td>
                      <button type="button" className="sidebar-action-btn" disabled={busy} onClick={() => play(row)}>Play</button>
                      <button type="button" className="sidebar-action-btn" disabled={busy || !outDir.trim()} onClick={() => extract(row)}>Extract</button>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </>
      )}
    </div>
  );
}
