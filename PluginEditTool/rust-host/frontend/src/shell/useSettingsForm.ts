import { useEffect, useState } from 'react';
import type { DetectedToolLocations } from '../core/backend';
import { errorText } from '../core/errors';
import { autoPathOf, resolveLocation } from './locationState';
import { LOCATION_KEY, detectLocations, host, type PathKey, type SetSetting, type Settings } from './settingsModel';

function withDetected(prev: Settings, d: DetectedToolLocations) {
  const next = { ...prev };
  for (const k of Object.keys(LOCATION_KEY) as PathKey[]) {
    const loc = d[LOCATION_KEY[k]];
    if (!loc?.detected) continue;
    const v = prev[k] ?? '';
    if (!v.trim() || resolveLocation(loc, v)?.kind === 'missing') next[k] = loc.detected;
  }
  return next;
}

function usePathPickers(s: Settings | null, set: SetSetting) {
  const browse = async (key: keyof Settings, title: string) => {
    const h = host();
    if (!h || !s) return;
    const path = await h.BrowseFolder(title, (s[key] as string) || '');
    if (path) set(key, path);
  };

  const browseFile = async (key: keyof Settings, title: string, filter: string) => {
    const h = host();
    if (!h || !s) return;
    const path = await h.BrowseFile(title, filter, (s[key] as string) || '');
    if (path) set(key, path);
  };

  const addImport = async () => {
    const h = host();
    if (!h || !s) return;
    const dir = await h.BrowseFolder('Add a Papyrus source root', '');
    if (dir) set('PapyrusBaseImports', s.PapyrusBaseImports ? `${s.PapyrusBaseImports};${dir}` : dir);
  };

  return { browse, browseFile, addImport };
}

export function useSettingsForm() {
  const [s, setS] = useState<Settings | null>(null);
  const [status, setStatus] = useState('');
  const [anthropicDraft, setAnthropicDraft] = useState('');
  const [geminiDraft, setGeminiDraft] = useState('');
  const [detected, setDetected] = useState<DetectedToolLocations | null>(null);
  const [detectSummary, setDetectSummary] = useState('');

  useEffect(() => {
    (async () => {
      const h = host();
      if (!h) { setStatus('Settings bridge unavailable.'); return; }
      try { setS(JSON.parse(await h.GetSettings())); }
      catch (e) { setStatus('Failed to load settings: ' + errorText(e)); }
    })();
    detectLocations().then(setDetected);
  }, []);

  const set: SetSetting = (k, v) => setS(prev => (prev ? { ...prev, [k]: v } : prev));

  const autoDetectAll = async () => {
    const d = await detectLocations();
    if (!d) { setDetectSummary('Auto-detect unavailable.'); return; }
    setDetected(d);
    const locs = Object.values(d);
    const found = locs.filter(l => autoPathOf(l) || l.exists).length;
    setDetectSummary(`Detected ${found} of ${locs.length} locations`);
    setS(prev => (prev ? withDetected(prev, d) : prev));
  };

  const save = async () => {
    const h = host();
    if (!h || !s) return;
    setStatus('Saving…');
    try {
      const payload: Record<string, unknown> = { ...s };
      if (anthropicDraft.trim()) payload.AnthropicApiKey = anthropicDraft.trim();
      if (geminiDraft.trim()) payload.GeminiApiKey = geminiDraft.trim();
      setStatus(await h.SaveSettings(JSON.stringify(payload)));
    }
    catch (e) { setStatus('Save failed: ' + errorText(e)); }
  };

  const pickers = usePathPickers(s, set);

  return {
    s, setS, status, set, save, autoDetectAll, ...pickers, detected, detectSummary,
    anthropicDraft, setAnthropicDraft, geminiDraft, setGeminiDraft,
  };
}

export type SettingsForm = ReturnType<typeof useSettingsForm>;
