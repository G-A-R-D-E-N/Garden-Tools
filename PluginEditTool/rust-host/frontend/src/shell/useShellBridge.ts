import { useCallback, useEffect, useRef, useState, type Dispatch, type MutableRefObject, type SetStateAction } from 'react';
import { debugChecksEnabled } from '../panels/debug/debugChecksClient';
import { emitPluginChanged } from '../panels/plugin/pluginChangedBus';
import { emitPopoutWindow, parsePopoutWindowEvent } from '../popout/cellPopoutProtocol';
import type { UpdateCheckResult } from '../core/backend';
import type { RecordTab } from '../panels/record/RecordView';
import type { McpLiveMsg } from './RecordsWorkspace';
import { rejectionMessage } from './rejectionMessage';

interface HostMessage {
  Type?: string;
  Text?: string;
  Value?: number;
  Target?: string;
  Method?: string;
  Plugin?: string;
}

export function useStartupChecks() {
  const [debugChecksOn, setDebugChecksOn] = useState(false);
  const [updateInfo, setUpdateInfo] = useState<UpdateCheckResult | null>(null);
  const [updateDismissed, setUpdateDismissed] = useState(false);

  useEffect(() => { void debugChecksEnabled().then(setDebugChecksOn); }, []);

  useEffect(() => {
    let cancelled = false;
    (async () => {
      const updater = window.chrome?.webview?.hostObjects?.updater;
      if (!updater?.CheckForUpdates) return;
      try {
        const settingsHost = window.chrome?.webview?.hostObjects?.settings;
        if (settingsHost?.GetSettings) {
          const parsed = JSON.parse(await settingsHost.GetSettings()) as { AutoCheckUpdates?: boolean };
          if (parsed.AutoCheckUpdates === false) return;
        }
        const checked = JSON.parse(await updater.CheckForUpdates()) as UpdateCheckResult;
        if (!cancelled && checked.updateAvailable) setUpdateInfo(checked);
      } catch {
        if (!cancelled) setUpdateInfo(null);
      }
    })();
    return () => { cancelled = true; };
  }, []);

  return { debugChecksOn, updateInfo, setUpdateInfo, updateDismissed, setUpdateDismissed };
}

export function useShellLayout() {
  const [railVisible, setRailVisible] = useState(true);
  const [chatVisible, setChatVisible] = useState(() => localStorage.getItem('chatVisible') === '1');
  const [chatWidth, setChatWidth] = useState(() => Number(localStorage.getItem('chatWidth') || 320));
  const [isDark, setIsDark] = useState(() => localStorage.getItem('theme') !== 'light');

  const toggleChat = useCallback(() => {
    setChatVisible(v => {
      const next = !v;
      localStorage.setItem('chatVisible', next ? '1' : '0');
      return next;
    });
  }, []);

  const onChatResizeStart = useCallback((e: React.MouseEvent) => {
    e.preventDefault();
    const startX = e.clientX;
    const startW = chatWidth;
    const onMove = (mv: MouseEvent) => {
      const w = Math.max(240, Math.min(800, startW + (startX - mv.clientX)));
      setChatWidth(w);
      localStorage.setItem('chatWidth', String(w));
    };
    const onUp = () => {
      document.removeEventListener('mousemove', onMove);
      document.removeEventListener('mouseup', onUp);
      document.body.style.cursor = '';
      document.body.style.userSelect = '';
    };
    document.addEventListener('mousemove', onMove);
    document.addEventListener('mouseup', onUp);
    document.body.style.cursor = 'col-resize';
    document.body.style.userSelect = 'none';
  }, [chatWidth]);

  useEffect(() => {
    document.documentElement.setAttribute('data-theme', isDark ? 'dark' : 'light');
    localStorage.setItem('theme', isDark ? 'dark' : 'light');
  }, [isDark]);

  return { railVisible, setRailVisible, chatVisible, toggleChat, chatWidth, onChatResizeStart, isDark, setIsDark };
}

interface HostBridgeParams {
  setStatus: Dispatch<SetStateAction<string>>;
  setProgress: Dispatch<SetStateAction<number | null>>;
  setErrorStr: Dispatch<SetStateAction<string>>;
  setRecordTab: Dispatch<SetStateAction<RecordTab>>;
  openRecordRef: MutableRefObject<{ matrix: { FormKey: string } } | null>;
  reloadMatrixRef: MutableRefObject<() => Promise<void>>;
  reconnectRef: MutableRefObject<() => void>;
  openByFormKeyRef: MutableRefObject<(formKey: string, pluginName: string) => Promise<unknown>>;
}

function applyMcpWriteEvent(
  ev: McpLiveMsg,
  params: Pick<HostBridgeParams, 'openRecordRef' | 'reloadMatrixRef' | 'openByFormKeyRef' | 'setRecordTab'>,
  highlightTimerRef: MutableRefObject<ReturnType<typeof setTimeout> | null>,
  setAiHighlightField: Dispatch<SetStateAction<string>>,
  setAiHighlightSeq: Dispatch<SetStateAction<number>>,
) {
  if (!ev.IsWrite) return;
  if (ev.Record) {
    const cur = params.openRecordRef.current;
    if (cur && cur.matrix.FormKey === ev.Record) {
      void params.reloadMatrixRef.current();
    } else {
      void params.openByFormKeyRef.current(ev.Record, ev.Plugin);
    }
    if (ev.Field) {
      if (highlightTimerRef.current) clearTimeout(highlightTimerRef.current);
      setAiHighlightField(ev.Field);
      setAiHighlightSeq(s => s + 1);
      params.setRecordTab('grid');
      highlightTimerRef.current = setTimeout(() => setAiHighlightField(''), 3000);
    }
  } else if (params.openRecordRef.current) {
    void params.reloadMatrixRef.current();
  }
}

export function useHostMessageBridge(params: HostBridgeParams) {
  const { setStatus, setProgress, setErrorStr, setRecordTab, openRecordRef, reloadMatrixRef, reconnectRef, openByFormKeyRef } = params;
  const [mcpFeed, setMcpFeed] = useState<McpLiveMsg[]>([]);
  const [mcpActive, setMcpActive] = useState(false);
  const mcpActiveTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const [aiHighlightField, setAiHighlightField] = useState('');
  const highlightTimerRef = useRef<ReturnType<typeof setTimeout> | null>(null);
  const [aiHighlightSeq, setAiHighlightSeq] = useState(0);

  useEffect(() => {
    const handleRejection = (event: PromiseRejectionEvent) => {
      console.error('Unhandled promise rejection', event.reason);
      setErrorStr(rejectionMessage(event.reason));
    };
    window.addEventListener('unhandledrejection', handleRejection);

    const onMessage = (e: MessageEvent) => {
      const data = (typeof e.data === 'string' ? JSON.parse(e.data) : e.data) as HostMessage | null;
      if (!data?.Type) return;
      if (data.Type === 'SetStatus') setStatus(data.Text || '');
      else if (data.Type === 'SetProgress') setProgress((data.Value ?? 0) < 0 ? null : data.Value ?? null);
      else if (data.Type === 'PluginChanged') {
        emitPluginChanged({ Type: 'PluginChanged', Target: data.Target ?? '', Method: data.Method ?? '', Plugin: data.Plugin ?? '' });
      } else if (data.Type === 'EventStreamReconnected') {
        reconnectRef.current();
      } else if (data.Type === 'PopoutWindow') {
        const popout = parsePopoutWindowEvent(data);
        if (popout) emitPopoutWindow(popout);
      } else if (data.Type === 'McpLive') {
        const ev: McpLiveMsg = { ...(data as Omit<McpLiveMsg, 'ts' | 'isNew'>), ts: Date.now(), isNew: true };
        setMcpFeed(prev => [ev, ...prev].slice(0, 12));
        setMcpActive(true);
        if (mcpActiveTimerRef.current) clearTimeout(mcpActiveTimerRef.current);
        mcpActiveTimerRef.current = setTimeout(() => setMcpActive(false), 2000);
        applyMcpWriteEvent(ev, { openRecordRef, reloadMatrixRef, openByFormKeyRef, setRecordTab }, highlightTimerRef, setAiHighlightField, setAiHighlightSeq);
      }
    };

    window.chrome?.webview?.addEventListener('message', onMessage);
    return () => {
      window.removeEventListener('unhandledrejection', handleRejection);
      window.chrome?.webview?.removeEventListener('message', onMessage);
    };
  }, [setStatus, setProgress, setErrorStr, setRecordTab, openRecordRef, reloadMatrixRef, reconnectRef, openByFormKeyRef]);

  return { mcpFeed, setMcpFeed, mcpActive, aiHighlightField, aiHighlightSeq };
}
