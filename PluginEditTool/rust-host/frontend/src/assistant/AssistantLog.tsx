import type { RefObject } from 'react';
import Markdown from 'react-markdown';
import { useTranslation } from 'react-i18next';
import { STARTERS, type LessonLink, type Message } from './assistantMessages';

interface AssistantLogProps {
  messages: Message[];
  busy: boolean;
  logRef: RefObject<HTMLDivElement | null>;
  onAsk: (raw: string) => Promise<void>;
  onOpenLesson: (link: LessonLink) => void;
}

function safeLinkHref(href: string | undefined): string | undefined {
  if (!href) return undefined;
  const raw = href.trim();
  const compact = [...raw]
    .filter((ch) => {
      const code = ch.charCodeAt(0);
      return code > 0x20 && code !== 0x7f;
    })
    .join('');
  if (/^[a-z][a-z0-9+.-]*:/i.test(compact)) {
    return /^(https?|mailto):/i.test(compact) ? raw : undefined;
  }
  if (raw.startsWith('//') || raw.startsWith('\\\\')) return undefined;
  return raw;
}

export default function AssistantLog({ messages, busy, logRef, onAsk, onOpenLesson }: AssistantLogProps) {
  const { t } = useTranslation();
  return (
    <div className="assistant-log" role="log" aria-live="polite" ref={logRef}>
      {messages.length === 0 && (
        <div className="assistant-msg bot">
          <p>{t('assistant.greeting')}</p>
          <div className="assistant-chips">
            {STARTERS.map(key => (
              <button key={key} type="button" className="assistant-chip" onClick={() => void onAsk(t(key))}>{t(key)}</button>
            ))}
          </div>
        </div>
      )}
      {messages.map(m => (
        <div key={m.id} className={`assistant-msg ${m.role}`}>
          {m.role === 'user' ? <p>{m.text}</p> : m.text && (
            <Markdown components={{
              a: ({ href, children }) => {
                const safe = safeLinkHref(href);
                return safe ? <a href={safe} target="_blank" rel="noreferrer">{children}</a> : <span>{children}</span>;
              },
              img: ({ alt }) => <span>{alt}</span>,
            }}>
              {m.text}
            </Markdown>
          )}
          {m.lessons?.map(link => (
            <button key={link.id} type="button" className="assistant-lesson" onClick={() => onOpenLesson(link)}>
              {t('assistant.openLesson', { title: link.title })}
            </button>
          ))}
          {m.note && <p className="assistant-note">{m.note}</p>}
        </div>
      ))}
      {busy && <div className="assistant-msg bot assistant-thinking">{t('assistant.thinking')}</div>}
    </div>
  );
}
