import { useState, type ComponentProps } from 'react';
import ReactMarkdown, { defaultUrlTransform } from 'react-markdown';
import remarkGfm from 'remark-gfm';
import { ArrowLeft, ArrowRight, Check, CheckCircle2, Compass, GraduationCap, RotateCcw } from 'lucide-react';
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
  const pct = lessons.length > 0 ? Math.round((doneCount / lessons.length) * 100) : 0;

  const go = (nextIndex: number) => setIndex(Math.min(Math.max(nextIndex, 0), lessons.length - 1));
  const next = () => {
    if (lesson) progress.setLessonDone(lesson.id, true);
    go(index + 1);
  };

  const link = ({ href, children }: ComponentProps<'a'>) =>
    href?.startsWith(SHOW_ME_PREFIX) ? (
      <button type="button" className="button button-primary tutorial-show-me" onClick={() => onShowMe(href.slice(SHOW_ME_PREFIX.length))}>
        <Compass size={14} aria-hidden="true" />
        <span>{t('tutorial.showMe')}: {children}</span>
      </button>
    ) : (
      <a href={href} target="_blank" rel="noreferrer">{children}</a>
    );

  return (
    <div className="tutorial-panel" role="region" aria-label={t('tutorial.title')}>
      <header className="tutorial-topbar">
        <div className="tutorial-brand">
          <span className="tutorial-brand-icon" aria-hidden="true"><GraduationCap size={18} /></span>
          <div>
            <div className="tutorial-brand-title">{t('tutorial.title')}</div>
            <div className="tutorial-progress" role="status">{t('tutorial.progress', { done: doneCount, total: lessons.length })}</div>
          </div>
        </div>
        <div className="tutorial-topbar-meter">
          <progress className="tutorial-bar" max={lessons.length} value={doneCount} aria-hidden="true" />
          <span className="tutorial-pct">{pct}%</span>
        </div>
        <button type="button" className="button tutorial-reset" onClick={progress.reset} disabled={doneCount === 0}>
          <RotateCcw size={13} aria-hidden="true" />
          <span>{t('tutorial.reset')}</span>
        </button>
      </header>

      <div className="tutorial-workspace">
        <LessonList index={index} isDone={progress.isDone} onGo={go} />

        <main className="tutorial-stage">
          <article className="tutorial-reader">
            {lesson ? (
              <>
                <header className="tutorial-reader-head">
                  <div className="tutorial-head-meta">
                    <span className="tutorial-lesson-count">{t('tutorial.lessonOf', { current: index + 1, total: lessons.length })}</span>
                    {progress.isDone(lesson.id) && (
                      <span className="tutorial-done-pill">
                        <CheckCircle2 size={13} aria-hidden="true" /> Done
                      </span>
                    )}
                  </div>
                  <h1>{lesson.title}</h1>
                  <p className="tutorial-summary">{lesson.summary}</p>
                </header>

                <div className="tutorial-card">
                  <div className="tutorial-body">
                    <ReactMarkdown remarkPlugins={[remarkGfm]} urlTransform={urlTransform} components={{ a: link }}>
                      {lesson.body}
                    </ReactMarkdown>
                  </div>
                </div>

                <footer className="tutorial-nav">
                  <button type="button" className="button" onClick={() => go(index - 1)} disabled={index === 0}>
                    <ArrowLeft size={14} aria-hidden="true" />
                    <span>{t('tutorial.previous')}</span>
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
                    <span>{index === lessons.length - 1 ? t('tutorial.finish') : t('tutorial.next')}</span>
                    <ArrowRight size={14} aria-hidden="true" />
                  </button>
                </footer>
              </>
            ) : (
              <div className="tutorial-card">
                <p>{t('tutorial.empty')}</p>
              </div>
            )}
          </article>
        </main>
      </div>
    </div>
  );
}

function LessonList({ index, isDone, onGo }: {
  index: number; isDone: (id: string) => boolean; onGo: (index: number) => void;
}) {
  const { t } = useTranslation();
  return (
    <nav className="tutorial-list" aria-label={t('tutorial.lessons')}>
      <div className="tutorial-list-label">{t('tutorial.lessons')}</div>
      <ol>
        {lessons.map((l, i) => {
          const done = isDone(l.id);
          const active = i === index;
          return (
            <li key={l.id}>
              <button
                type="button"
                className={`tutorial-lesson-btn${active ? ' active' : ''}${done ? ' is-done' : ''}`}
                aria-current={active ? 'true' : undefined}
                onClick={() => onGo(i)}
              >
                <span className="tutorial-step-num" aria-hidden="true">
                  {done ? <Check size={12} /> : String(i + 1).padStart(2, '0')}
                </span>
                <span className="tutorial-lesson-title">{l.title}</span>
              </button>
            </li>
          );
        })}
      </ol>
    </nav>
  );
}
