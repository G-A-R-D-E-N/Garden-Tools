import type { FormEvent } from 'react';
import { useTranslation } from 'react-i18next';
import AssistantComposer from './AssistantComposer';
import AssistantHeader from './AssistantHeader';
import HelperIcon from './HelperIcon';
import AssistantLog from './AssistantLog';
import { useAssistantSession } from './useAssistantSession';
import './Assistant.css';

function isPopout(): boolean {
  return window.location.hash.startsWith('#/popout/');
}

export default function Assistant() {
  const { t } = useTranslation();
  const session = useAssistantSession();
  const {
    prefs, open, setOpen, messages, draft, setDraft, busy, includeRecord, setIncludeRecord,
    status, inputRef, robotRef, logRef, record, ask, minimise, clear, hide, openLesson,
  } = session;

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
          <AssistantHeader onClear={clear} onHide={hide} onMinimise={minimise} />
          <AssistantLog messages={messages} busy={busy} logRef={logRef} onAsk={ask} onOpenLesson={openLesson} />
          <AssistantComposer
            aiOn={aiOn}
            record={record}
            includeRecord={includeRecord}
            setIncludeRecord={setIncludeRecord}
            draft={draft}
            setDraft={setDraft}
            busy={busy}
            inputRef={inputRef}
            onSubmit={onSubmit}
          />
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
        <HelperIcon size={26} />
      </button>
    </div>
  );
}
