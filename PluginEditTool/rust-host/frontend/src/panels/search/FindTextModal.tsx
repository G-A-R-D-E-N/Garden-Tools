import { useEffect, useRef, useState, type ReactNode } from 'react';
import { fieldLabel, type FindAnswer } from './findText';
import { useFindText } from './useFindText';
import './FindTextModal.css';

interface Props {
  onClose: () => void;
  onOpenRecord: (formKey: string, plugin: string) => void;
}

function Notes<T>({ answer }: { answer: FindAnswer<T> }) {
  const skipped = [
    answer.skippedOversized ? `${answer.skippedOversized} too large` : '',
    answer.skippedUnreadable ? `${answer.skippedUnreadable} unreadable` : '',
  ].filter(Boolean).join(', ');
  return (
    <>
      {answer.error && <div className="ft-note ft-error">{answer.error}</div>}
      {answer.cancelled && <div className="ft-note">Stopped early; these are the matches found so far.</div>}
      {answer.truncated && <div className="ft-note">Showing the first {answer.hits.length} matches. Narrow the text to see the rest.</div>}
      {skipped && <div className="ft-note">Not searched: {skipped}.</div>}
    </>
  );
}

function Section<T>({ title, answer, children }: { title: string; answer: FindAnswer<T> | null; children: ReactNode }) {
  return (
    <section className="ft-section" aria-label={title}>
      <div className="ft-section-title">{title}{answer && !answer.error ? ` (${answer.hits.length})` : ''}</div>
      {answer === null ? <div className="ft-note">Searching…</div> : (
        <>
          <Notes answer={answer} />
          {!answer.error && answer.hits.length === 0 && !answer.cancelled && <div className="ft-note">No matches.</div>}
          {children}
        </>
      )}
    </section>
  );
}

export default function FindTextModal({ onClose, onOpenRecord }: Props) {
  const { state, start, cancel } = useFindText();
  const [text, setText] = useState('');
  const input = useRef<HTMLInputElement>(null);
  useEffect(() => { input.current?.focus(); }, []);

  const submit = () => { void start(text); };
  const searched = state.running || state.records !== null || state.sources !== null;

  return (
    <div className="ft-overlay" onClick={onClose}>
      <div className="ft-modal" role="dialog" aria-label="Find Text" onClick={e => e.stopPropagation()}
           onKeyDown={e => { if (e.key === 'Escape') { cancel(); onClose(); } }}>
        <div className="ft-header">
          <span>Find Text</span>
          <button className="broken-refs-close" aria-label="Close" onClick={onClose}>✕</button>
        </div>
        <form className="ft-form" onSubmit={e => { e.preventDefault(); submit(); }}>
          <input
            ref={input}
            value={text}
            onChange={e => setText(e.target.value)}
            placeholder="EditorIDs, names, descriptions, strings, Papyrus sources"
            aria-label="Text to find"
            maxLength={256}
          />
          <button type="submit" disabled={!text.trim()}>Find</button>
          <button type="button" onClick={cancel} disabled={!state.running}>Stop</button>
        </form>
        <div className="ft-body">
          {!searched && <div className="ft-note">Searches every record in the load order and every Papyrus source folder.</div>}
          {searched && (
            <>
              <Section title="Records" answer={state.records}>
                {state.records?.hits.map((hit, index) => (
                  <button key={index} className="ft-row" title={`Open ${hit.EditorID || hit.FormKey}`}
                          onClick={() => { onOpenRecord(hit.FormKey, hit.Plugin); onClose(); }}>
                    <span className="ft-type">{hit.Type}</span>
                    <span className="ft-id">{hit.EditorID || hit.FormKey}</span>
                    <span className="ft-excerpt">{fieldLabel(hit.Field)}: {hit.Excerpt}</span>
                    <span className="ft-plugin">{hit.Plugin}</span>
                  </button>
                ))}
              </Section>
              <Section title="Papyrus sources" answer={state.sources}>
                {state.sources?.hits.map((hit, index) => (
                  <div key={index} className="ft-row ft-source" title={hit.Path}>
                    <span className="ft-type">{hit.Script}:{hit.Line}</span>
                    <span className="ft-excerpt">{hit.Text}</span>
                  </div>
                ))}
              </Section>
            </>
          )}
        </div>
      </div>
    </div>
  );
}
