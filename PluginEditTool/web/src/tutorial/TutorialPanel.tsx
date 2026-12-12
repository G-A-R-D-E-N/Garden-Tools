import { useState, type ComponentProps } from 'react';
import ReactMarkdown, { defaultUrlTransform } from 'react-markdown';
import remarkGfm from 'remark-gfm';
import { Check, GraduationCap } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import { lessons } from './lessons';
import { SHOW_ME_PREFIX } from './showMe';
import { useTutorialProgress } from './useTutorialProgress';
import './Tutorial.css';

const urlTransform = (url: string) => (url.startsWith(SHOW_ME_PREFIX) ? url : defaultUrlTransform(url));

export default function TutorialPanel({ onShowMe, initialLessonId }: { onShowMe: (targetId: string) => void; initialLessonId?: string }) {
  const { t } = useTranslation();
  const progress = useTutorialProgress();
  const [index, setIndex] = useState(() => {
    const requested = lessons.findIndex(l => l.id === initialLessonId);
    return requested >= 0 ? requested : Math.max(0, lessons.findIndex(l => !progress.isDone(l.id)));
  });
  const lesson = lessons[index];
  const doneCount = lessons.filter(l => progress.isDone(l.id)).length;

  const go = (next: number) => setIndex(Math.min(Math.max(next, 0), lessons.length - 1));
  const next = () => {
    if (lesson) progress.setLessonDone(lesson.id, true);
    go(index + 1);
  };

  const link = ({ href, children }: ComponentProps<'a'>) =>
    href?.startsWith(SHOW_ME_PREFIX) ? (
      <button type="button" className="button button-primary tutorial-show-me" onClick={() => onShowMe(href.slice(SHOW_ME_PREFIX.length))}>
        {t('tutorial.showMe')}: {children}
      </button>
    ) : (
      <a href={href} target="_blank" rel="noreferrer">{children}</a>
    );

  return (
    <div className="tutorial-panel" role="region" aria-label={t('tutorial.title')}>
      <nav className="tutorial-list" aria-label={t('tutorial.lessons')}>
        <div className="tutorial-list-head">
          <GraduationCap size={16} />
          <span>{t('tutorial.title')}</span>
        </div>
        <div className="tutorial-progress" role="status">{t('tutorial.progress', { done: doneCount, total: lessons.length })}</div>
        <progress className="tutorial-bar" max={lessons.length} value={doneCount} aria-hidden="true" />
        <ol>
          {lessons.map((l, i) => (
            <li key={l.id}>
              <button
                type="button"
                className={`tutorial-lesson-btn${i === index ? ' active' : ''}`}
                aria-current={i === index ? 'true' : undefined}
                onClick={() => go(i)}
              >
                <span className="tutorial-check" aria-hidden="true">{progress.isDone(l.id) && <Check size={12} />}</span>
                <span>{l.title}</span>
              </button>
            </li>
          ))}
        </ol>
        <button type="button" className="button tutorial-reset" onClick={progress.reset} disabled={doneCount === 0}>
          {t('tutorial.reset')}
        </button>
      </nav>

      <article className="tutorial-reader">
        {lesson ? (
          <>
            <header className="tutorial-reader-head">
              <span className="tutorial-lesson-count">{t('tutorial.lessonOf', { current: index + 1, total: lessons.length })}</span>
              <h1>{lesson.title}</h1>
              <p className="tutorial-summary">{lesson.summary}</p>
            </header>
            <div className="tutorial-body">
              <ReactMarkdown remarkPlugins={[remarkGfm]} urlTransform={urlTransform} components={{ a: link }}>
                {lesson.body}
              </ReactMarkdown>
            </div>
            <footer className="tutorial-nav">
              <button type="button" className="button" onClick={() => go(index - 1)} disabled={index === 0}>
                {t('tutorial.previous')}
              </button>
              <button
                type="button"
                className="button"
                aria-pressed={progress.isDone(lesson.id)}
                onClick={() => progress.setLessonDone(lesson.id, !progress.isDone(lesson.id))}
              >
                {progress.isDone(lesson.id) ? t('tutorial.markNotDone') : t('tutorial.markDone')}
              </button>
              <button type="button" className="button button-primary" onClick={next}>
                {index === lessons.length - 1 ? t('tutorial.finish') : t('tutorial.next')}
              </button>
            </footer>
          </>
        ) : (
          <p>{t('tutorial.empty')}</p>
        )}
      </article>
    </div>
  );
}
