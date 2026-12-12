import { useCallback, useEffect, useRef, useState, useSyncExternalStore, type FormEvent } from 'react';
import Markdown from 'react-markdown';
import { Eraser, EyeOff, Minus, Send } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import { getKnowledge, type Knowledge } from './knowledge';
import { getOpenRecordContext, subscribeOpenRecordContext } from './openRecordContext';
import { useAssistantPrefs } from './prefs';
import { askAssistant, buildAskRequest, fetchAssistantStatus } from './provider';
import { searchPassages, type Hit } from './search';
import type { AssistantStatus } from '../core/backend';
import { OPEN_LESSON_EVENT } from '../tutorial/openLesson';
import './Assistant.css';

const EXCERPT_CHARS = 420;
const STARTERS = ['assistant.starterEsl', 'assistant.starterClean', 'assistant.starterPrevis'] as const;

interface LessonLink {
  id: string;
  title: string;
}

interface Message {
  id: number;
  role: 'user' | 'bot';
  text: string;
  lessons?: LessonLink[];
  note?: string;
}

function excerpt(text: string): string {
  const flat = text.trim();
  if (flat.length <= EXCERPT_CHARS) return flat;
  const cut = flat.slice(0, EXCERPT_CHARS);
  const stop = cut.lastIndexOf('. ');
  return `${(stop > EXCERPT_CHARS / 2 ? cut.slice(0, stop + 1) : cut).trim()}…`;
}

function lessonLinks(hits: Hit[], knowledge: Knowledge): LessonLink[] {
  const seen = new Set<string>();
  const links: LessonLink[] = [];
  for (const { passage } of hits) {
    const lesson = passage.lessonId ? knowledge.lessons.get(passage.lessonId) : undefined;
    if (lesson && !seen.has(lesson.id)) {
      seen.add(lesson.id);
      links.push({ id: lesson.id, title: lesson.title });
    }
  }
  return links;
}

function isPopout(): boolean {
  return window.location.hash.startsWith('#/popout/');
}

export default function Assistant() {
  const { t } = useTranslation();
  const [prefs, setPrefs] = useAssistantPrefs();
  const [open, setOpen] = useState(false);
  const [messages, setMessages] = useState<Message[]>([]);
  const [draft, setDraft] = useState('');
  const [busy, setBusy] = useState(false);
  const [includeRecord, setIncludeRecord] = useState(false);
  const [status, setStatus] = useState<AssistantStatus | null>(null);
  const nextId = useRef(1);
  const busyRef = useRef(false);
  const generationRef = useRef(0);
  const inputRef = useRef<HTMLInputElement>(null);
  const robotRef = useRef<HTMLButtonElement>(null);
  const logRef = useRef<HTMLDivElement>(null);
  const record = useSyncExternalStore(subscribeOpenRecordContext, getOpenRecordContext);

  const add = useCallback((message: Omit<Message, 'id'>) => {
    setMessages(prev => [...prev, { ...message, id: nextId.current++ }]);
  }, []);

  useEffect(() => {
    if (!open) return;
    inputRef.current?.focus();
    let cancelled = false;
    void fetchAssistantStatus().then(next => { if (!cancelled) setStatus(next); });
    return () => { cancelled = true; };
  }, [open]);

  useEffect(() => {
    const log = logRef.current;
    if (log) log.scrollTop = log.scrollHeight;
  }, [messages, busy]);

  const minimise = useCallback(() => {
    setOpen(false);
    robotRef.current?.focus();
  }, []);

  const ask = useCallback(async (raw: string) => {
    const question = raw.trim();
    if (!question || busyRef.current) return;
    const generation = generationRef.current;
    const knowledge = getKnowledge();
    const hits = searchPassages(question, knowledge.passages);
    const links = lessonLinks(hits, knowledge);
    const recordContext = includeRecord && record ? `${record.title} [${record.formKey}]` : null;
    setDraft('');
    setIncludeRecord(false);
    add({ role: 'user', text: question });

    const offline = hits.length
      ? `${t('assistant.offlineIntro')}\n\n${hits.map(h => `**${h.passage.title}**\n\n${excerpt(h.passage.text)}`).join('\n\n')}`
      : t('assistant.noMatch');

    add({ role: 'bot', text: offline, lessons: links });
    if (!prefs.useAi) return;
    busyRef.current = true;
    setBusy(true);
    let current: AssistantStatus | null;
    let reply: Awaited<ReturnType<typeof askAssistant>>;
    try {
      current = await fetchAssistantStatus();
      if (generation !== generationRef.current) return;
      setStatus(current);
      if (current?.configured !== true) {
        add({ role: 'bot', text: '', note: current?.hint || t('assistant.noProviderHint') });
        return;
      }
      reply = await askAssistant(buildAskRequest(question, hits, recordContext));
    } finally {
      busyRef.current = false;
      setBusy(false);
    }
    if (generation !== generationRef.current) return;
    if (reply.answer) {
      add({ role: 'bot', text: reply.answer, note: t('assistant.aiNote', { provider: reply.provider ?? current.provider }) });
    } else if (reply.configured === false) {
      add({ role: 'bot', text: '', note: reply.hint || t('assistant.noProviderHint') });
    } else {
      add({ role: 'bot', text: '', note: t('assistant.aiFailed', { error: reply.error ?? '' }) });
    }
  }, [add, includeRecord, prefs.useAi, record, t]);

  const openLesson = useCallback((link: LessonLink) => {
    window.dispatchEvent(new CustomEvent(OPEN_LESSON_EVENT, { detail: { id: link.id } }));
  }, []);

  const onSubmit = (event: FormEvent) => {
    event.preventDefault();
    void ask(draft);
  };

  if (!prefs.visible || isPopout()) return null;

  const aiOn = prefs.useAi && status?.configured === true;

  return (
    <div className="assistant-root">
      {open && (
        <section
          id="assistant-window"
          className="assistant-window"
          role="dialog"
          aria-label={t('assistant.title')}
          onKeyDown={e => { if (e.key === 'Escape') minimise(); }}
        >
          <header className="assistant-header">
            <span className="assistant-title"><span aria-hidden="true">🤖</span> {t('assistant.title')}</span>
            <button type="button" className="assistant-icon" onClick={() => { generationRef.current++; setMessages([]); }}
              title={t('assistant.clear')} aria-label={t('assistant.clear')}><Eraser size={14} /></button>
            <button type="button" className="assistant-icon" onClick={() => { setOpen(false); setPrefs({ visible: false }); }}
              title={t('assistant.hide')} aria-label={t('assistant.hide')}><EyeOff size={14} /></button>
            <button type="button" className="assistant-icon" onClick={minimise}
              title={t('assistant.minimise')} aria-label={t('assistant.minimise')}><Minus size={14} /></button>
          </header>

          <div className="assistant-log" role="log" aria-live="polite" ref={logRef}>
            {messages.length === 0 && (
              <div className="assistant-msg bot">
                <p>{t('assistant.greeting')}</p>
                <div className="assistant-chips">
                  {STARTERS.map(key => (
                    <button key={key} type="button" className="assistant-chip" onClick={() => void ask(t(key))}>{t(key)}</button>
                  ))}
                </div>
              </div>
            )}
            {messages.map(m => (
              <div key={m.id} className={`assistant-msg ${m.role}`}>
                {m.role === 'user' ? <p>{m.text}</p> : m.text && (
                  <Markdown components={{ a: ({ href, children }) => <a href={href} target="_blank" rel="noreferrer">{children}</a> }}>
                    {m.text}
                  </Markdown>
                )}
                {m.lessons?.map(link => (
                  <button key={link.id} type="button" className="assistant-lesson" onClick={() => openLesson(link)}>
                    {t('assistant.openLesson', { title: link.title })}
                  </button>
                ))}
                {m.note && <p className="assistant-note">{m.note}</p>}
              </div>
            ))}
            {busy && <div className="assistant-msg bot assistant-thinking">{t('assistant.thinking')}</div>}
          </div>

          <form className="assistant-form" onSubmit={onSubmit}>
            {aiOn && record && (
              <label className="assistant-context">
                <input type="checkbox" checked={includeRecord} onChange={e => setIncludeRecord(e.target.checked)} />
                <span>{t('assistant.includeRecord', { title: record.title })}</span>
              </label>
            )}
            <div className="assistant-input-row">
              <input
                ref={inputRef}
                value={draft}
                onChange={e => setDraft(e.target.value)}
                placeholder={t('assistant.placeholder')}
                aria-label={t('assistant.placeholder')}
                maxLength={1000}
              />
              <button type="submit" className="assistant-send" disabled={busy || !draft.trim()}
                title={t('assistant.send')} aria-label={t('assistant.send')}><Send size={14} /></button>
            </div>
          </form>
        </section>
      )}
      <button
        ref={robotRef}
        type="button"
        className={`assistant-robot${open ? ' open' : ''}`}
        onClick={() => setOpen(v => !v)}
        aria-label={open ? t('assistant.minimise') : t('assistant.open')}
        aria-expanded={open}
        aria-controls="assistant-window"
        title={t('assistant.open')}
      >
        <span aria-hidden="true">🤖</span>
      </button>
    </div>
  );
}
