import { useRef, useState } from 'react';
import type { VoiceHost } from '../../core/hosts/voice';
import { useStored, useTask } from './voiceHooks';
import { OverwriteBox, PathField, SOUND_FILTER, StatusLine } from './voiceShared';
import { SETTINGS, parseRates, weaponParams, type Kind } from './weaponSettings';

export default function WeaponTab({ voice }: { voice: VoiceHost }) {
  const [kind, setKind] = useState<Kind>('gun');
  const [source, setSource] = useStored('weaponSource', '');
  const [outDir, setOutDir] = useStored('weaponOutput', '');
  const [rates, setRates] = useStored('weaponRates', '');
  const [values, setValues] = useState<Record<Kind, Record<string, string>>>({ gun: {}, laser: {} });
  const [overwrite, setOverwrite] = useState(false);
  const [written, setWritten] = useState<string[]>([]);
  const [playback, setPlayback] = useState<{ path: string; url: string; playId: number } | null>(null);
  const playSeq = useRef(0);
  const { busy, status, run } = useTask();
  const parsedRates = parseRates(rates);

  const generate = () => run(async () => {
    const params = weaponParams(kind, values[kind]);
    const files: string[] = [];
    if (kind === 'laser') {
      const reply = await voice.Laser(source.trim(), JSON.stringify(params), outDir.trim(), overwrite);
      files.push(...reply.files.map(f => f.path));
      setPlayback(null);
    } else {
      for (const rpm of parsedRates ?? []) {
        const reply = await voice.GunFire(source.trim(), JSON.stringify({ ...params, rpm }), outDir.trim(), overwrite);
        if (files.length === 0) setPlayback(null);
        files.push(...reply.files.map(f => f.path));
        setWritten([...files]);
      }
    }
    setWritten(files);
    return `Wrote ${files.length} files`;
  });

  const play = (path: string) => run(async () => {
    const preview = await voice.ProcessSound(path, '{"effects":[]}');
    setPlayback({ path, url: preview.dataUrl, playId: ++playSeq.current });
  });

  return (
    <div className="audio-body">
      <div className="audio-form">
        <label className="audio-field">
          <span>Weapon type</span>
          <select value={kind} onChange={e => setKind(e.target.value as Kind)}>
            <option value="gun">Automatic gun fire (loop and tail)</option>
            <option value="laser">Laser beam (start, loop and end)</option>
          </select>
        </label>
        <PathField label={kind === 'gun' ? 'Single shot sound' : 'Beam sound'} value={source} onChange={setSource}
                   browse={{ kind: 'file', title: 'Select the source sound', filter: SOUND_FILTER }} />
        {kind === 'gun' && (
          <label className="audio-field">
            <span>Rates of fire (rounds per minute)</span>
            <input value={rates} placeholder="One or more, separated by commas" onChange={e => setRates(e.target.value)} />
          </label>
        )}
        <PathField label="Output folder" value={outDir} onChange={setOutDir} browse={{ kind: 'folder', title: 'Select the output folder' }} />
        <OverwriteBox checked={overwrite} onChange={setOverwrite} />
        <button type="button" className="audio-run" onClick={generate}
                disabled={busy || !source.trim() || !outDir.trim() || (kind === 'gun' && !parsedRates)}>
          Generate
        </button>
      </div>
      <div className="voice-single">
        <div className="voice-settings">
          {SETTINGS[kind].map(([key, label, fallback]) => (
            <label key={`${kind}.${key}`} className="voice-param">
              <span>{label}</span>
              <input type="number" step="any" placeholder={fallback} value={values[kind][key] ?? ''}
                     onChange={e => setValues(all => ({ ...all, [kind]: { ...all[kind], [key]: e.target.value } }))} />
            </label>
          ))}
        </div>
        <StatusLine status={status} />
        {playback && <audio key={playback.playId} aria-label="Generated sound preview" controls autoPlay src={playback.url} />}
        <ul className="voice-written">
          {written.map(path => (
            <li key={path}>
              <button type="button" className="sidebar-action-btn" disabled={busy} onClick={() => play(path)}>Play</button>
              <span>{path}</span>
            </li>
          ))}
        </ul>
      </div>
    </div>
  );
}
