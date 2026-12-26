import { useCallback, useEffect, useRef, useState, useSyncExternalStore } from 'react';
import { useTranslation } from 'react-i18next';
import { getKnowledge } from './knowledge';
import { getOpenRecordContext, subscribeOpenRecordContext } from './openRecordContext';
import { useAssistantPrefs } from './prefs';
import { fetchAssistantStatus } from './provider';
import { searchPassages } from './search';
import { excerpt, lessonLinks, openLessonLink, type Message } from './assistantMessages';
import { runAiTurn } from './assistantAiTurn';
import type { AssistantStatus } from '../core/backend';

export function useAssistantSession() {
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

  const clear = useCallback(() => {
    generationRef.current++;
    busyRef.current = false;
    setBusy(false);
    setMessages([]);
  }, []);

  const hide = useCallback(() => {
    setOpen(false);
    setPrefs({ visible: false });
  }, [setPrefs]);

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
    await runAiTurn({ add, generationRef, busyRef, setStatus, setBusy, t }, generation, question, hits, recordContext);
  }, [add, includeRecord, prefs.useAi, record, t]);

  const openLesson = openLessonLink;

  return {
    prefs, open, setOpen, messages, draft, setDraft, busy, includeRecord, setIncludeRecord, status,
    inputRef, robotRef, logRef, record, ask, minimise, clear, hide, openLesson,
  };
}
