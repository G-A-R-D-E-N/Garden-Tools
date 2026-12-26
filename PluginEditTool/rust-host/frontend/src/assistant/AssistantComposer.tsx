import type { Dispatch, FormEvent, RefObject, SetStateAction } from 'react';
import { Send } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import type { OpenRecordContext } from './openRecordContext';

interface AssistantComposerProps {
  aiOn: boolean;
  record: OpenRecordContext | null;
  includeRecord: boolean;
  setIncludeRecord: Dispatch<SetStateAction<boolean>>;
  draft: string;
  setDraft: Dispatch<SetStateAction<string>>;
  busy: boolean;
  inputRef: RefObject<HTMLInputElement | null>;
  onSubmit: (event: FormEvent) => void;
}

export default function AssistantComposer({
  aiOn, record, includeRecord, setIncludeRecord, draft, setDraft, busy, inputRef, onSubmit,
}: AssistantComposerProps) {
  const { t } = useTranslation();
  return (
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
  );
}
