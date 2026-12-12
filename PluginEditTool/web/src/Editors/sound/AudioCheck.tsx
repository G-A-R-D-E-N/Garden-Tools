import { useState } from 'react';
import { errorText } from '../../core/errors';
import { nameWarnings, type SoundCheck, type SoundInspector } from './soundFormat';

export default function AudioCheck({ names, inspect }: { names: string[]; inspect: SoundInspector }) {
  const [results, setResults] = useState<Record<string, SoundCheck | 'busy'>>({});
  const check = async (name: string) => {
    setResults(prev => ({ ...prev, [name]: 'busy' }));
    let result: SoundCheck;
    try { result = await inspect(name); } catch (e) { result = { state: 'unreadable', warnings: [errorText(e)] }; }
    setResults(prev => ({ ...prev, [name]: result }));
  };
  if (names.length === 0) return <p className="rec-muted">No sound files are set on this descriptor.</p>;
  return (
    <div className="rec-audio" role="group" aria-label="Sound file checks">
      {names.map(name => {
        const result = results[name];
        const shown = result && result !== 'busy' ? result : null;
        const notes = shown ? shown.warnings : nameWarnings(name);
        return (
          <div key={name} className="rec-audio-row">
            <span className="rec-ref-label" title={name}>{name}</span>
            <button type="button" className="sidebar-action-btn" disabled={result === 'busy'} aria-label={`Check format of ${name}`}
              onClick={() => void check(name)}>{result === 'busy' ? 'Checking...' : 'Check format'}</button>
            {shown && 'info' in shown && (
              <span className="rec-muted">{shown.info.container}, {shown.info.sampleRate} Hz, {shown.info.bits}-bit, {shown.info.channels} channel(s)</span>
            )}
            {shown?.state === 'ok' && <span className="rec-muted" role="status">Matches the usual format.</span>}
            {notes.map(note => <span key={note} className="rec-warning" role="alert">{note}</span>)}
          </div>
        );
      })}
    </div>
  );
}
