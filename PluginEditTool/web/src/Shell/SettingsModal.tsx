import { useEffect, useState, type ReactNode } from 'react';
import { X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import { resetToSystemLanguage, setAppLanguage } from '../i18n';
import { detectSystemLanguage, SUPPORTED_LANGUAGES, type SupportedLanguage } from '../i18n/languages';
import './SettingsModal.css';
import { errorText } from '../core/errors';
import type { DetectedToolLocations, UpdateCheckResult } from '../core/backend';
import PathField from './PathField';
import { autoPathOf, resolveLocation } from './locationState';
import PapyrusImportsEditor from './PapyrusImportsEditor';
import UpdatesSection from './UpdatesSection';
import AssistantSettings from '../assistant/AssistantSettings';

interface Settings {
  AiProvider: string;
  hasAnthropicApiKey: boolean;
  Model: string;
  hasGeminiApiKey: boolean;
  GeminiModel: string;
  ClaudeCodePath: string;
  OllamaUrl: string;
  OllamaModel: string;
  OutputFolder: string;
  Fallout4Path?: string;
  DataFolder: string;
  Mo2InstancePath?: string;
  NewPluginFolder?: string;
  PrevisOutputFolder?: string;
  CkWikiPath: string;
  PapyrusCompilerPath: string;
  PapyrusBaseImports: string;
  FfmpegPath: string;
  XwmaEncodePath: string;
  Archive2Path: string;
  ReadLargePluginsIntoMemory?: boolean;
  AutoCheckUpdates?: boolean;
  UpdateRepository?: string;
}

type PathKey = 'Fallout4Path' | 'DataFolder' | 'Mo2InstancePath' | 'NewPluginFolder' | 'PrevisOutputFolder' |
  'CkWikiPath' | 'FfmpegPath' | 'XwmaEncodePath' | 'PapyrusCompilerPath' | 'Archive2Path';

const LOCATION_KEY: Record<PathKey, keyof DetectedToolLocations> = {
  Fallout4Path: 'fallout4Path',
  DataFolder: 'dataFolder',
  Mo2InstancePath: 'mo2Instance',
  NewPluginFolder: 'newPluginFolder',
  PrevisOutputFolder: 'previsOutputFolder',
  CkWikiPath: 'ckWikiPath',
  FfmpegPath: 'ffmpegPath',
  XwmaEncodePath: 'xwmaEncodePath',
  PapyrusCompilerPath: 'papyrusCompilerPath',
  Archive2Path: 'archive2Path',
};

const host = () => window.chrome?.webview?.hostObjects?.settings;

async function detectLocations(): Promise<DetectedToolLocations | null> {
  const h = host();
  if (!h?.DetectToolLocations) return null;
  try { return JSON.parse(await h.DetectToolLocations()) as DetectedToolLocations; }
  catch { return null; }
}

const MODELS = [
  { id: 'claude-sonnet-4-6', label: 'Claude Sonnet 4.6 -- Recommended (best balance)' },
  { id: 'claude-opus-4-8', label: 'Claude Opus 4.8 -- Most capable' },
  { id: 'claude-haiku-4-5', label: 'Claude Haiku 4.5 -- Fastest / cheapest' },
];

const GEMINI_MODELS = [
  { id: 'gemini-2.0-flash', label: 'Gemini 2.0 Flash -- Recommended (fast, tool-use)' },
  { id: 'gemini-2.5-pro', label: 'Gemini 2.5 Pro -- Most capable' },
  { id: 'gemini-1.5-pro', label: 'Gemini 1.5 Pro' },
];

const SECTIONS = [
  { id: 'language', title: 'Language' },
  { id: 'ai', title: 'AI Provider' },
  { id: 'game', title: 'Game & Mod Organizer' },
  { id: 'output', title: 'Output Folders' },
  { id: 'tools', title: 'External Tools' },
  { id: 'papyrus', title: 'Papyrus & Scripting' },
  { id: 'updates', title: 'Updates' },
];

const EXE = (name: string) => `${name}|${name}.exe|Executables|*.exe`;

function Section({ id, children }: { id: string; children: ReactNode }) {
  const title = SECTIONS.find(x => x.id === id)?.title;
  return (
    <section id={`settings-${id}`} className="settings-card">
      <h3>{title}</h3>
      {children}
    </section>
  );
}

interface SettingsModalProps {
  onClose: () => void;
  initialSection?: string;
  initialUpdateInfo?: UpdateCheckResult | null;
  onUpdateChecked?: (info: UpdateCheckResult) => void;
}

export default function SettingsModal({
  onClose,
  initialSection,
  initialUpdateInfo = null,
  onUpdateChecked,
}: SettingsModalProps) {
  const { t, i18n } = useTranslation();
  const [s, setS] = useState<Settings | null>(null);
  const [status, setStatus] = useState('');
  const [claudeTest, setClaudeTest] = useState('');
  const [anthropicDraft, setAnthropicDraft] = useState('');
  const [geminiDraft, setGeminiDraft] = useState('');
  const [detected, setDetected] = useState<DetectedToolLocations | null>(null);
  const [detectSummary, setDetectSummary] = useState('');
  const httpBridge = (window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean }).__FO4IDE_HTTP_BRIDGE__ ?? false;
  const canDetect = !!host()?.DetectToolLocations;

  useEffect(() => {
    (async () => {
      const h = host();
      if (!h) { setStatus('Settings bridge unavailable.'); return; }
      try { setS(JSON.parse(await h.GetSettings())); }
      catch (e) { setStatus('Failed to load settings: ' + errorText(e)); }
    })();
    detectLocations().then(setDetected);
  }, []);

  const set = (k: keyof Settings, v: string) => setS(prev => (prev ? { ...prev, [k]: v } : prev));

  const autoDetectAll = async () => {
    const d = await detectLocations();
    if (!d) { setDetectSummary('Auto-detect unavailable.'); return; }
    setDetected(d);
    const locs = Object.values(d);
    const found = locs.filter(l => autoPathOf(l) || l.exists).length;
    setDetectSummary(`Detected ${found} of ${locs.length} locations`);
    setS(prev => {
      if (!prev) return prev;
      const next = { ...prev };
      for (const k of Object.keys(LOCATION_KEY) as PathKey[]) {
        const loc = d[LOCATION_KEY[k]];
        if (!loc?.detected) continue;
        const v = prev[k] ?? '';
        if (!v.trim() || resolveLocation(loc, v)?.kind === 'missing') next[k] = loc.detected;
      }
      return next;
    });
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

  const testClaude = async () => {
    const h = host();
    if (!h || !s) return;
    setClaudeTest('Testing…');
    try { setClaudeTest(await h.TestClaude(s.ClaudeCodePath || '')); }
    catch (e) { setClaudeTest('✗ ' + errorText(e)); }
  };

  const pathField = (k: PathKey, label: string, hint: string, placeholder: string, title: string, filter?: string) => (
    <PathField
      label={label}
      hint={hint}
      value={s?.[k] ?? ''}
      placeholder={placeholder}
      location={detected?.[LOCATION_KEY[k]]}
      onChange={v => set(k, v)}
      onBrowse={() => (filter ? browseFile(k, title, filter) : browse(k, title))}
    />
  );

  const jump = (id: string) =>
    document.getElementById(`settings-${id}`)?.scrollIntoView?.({ behavior: 'smooth', block: 'start' });

  useEffect(() => {
    if (s && initialSection) jump(initialSection);
  }, [s, initialSection]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose(); };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onClose]);

  return (
    <div className="settings-overlay" onClick={onClose}>
      <div className="settings-modal" onClick={e => e.stopPropagation()}>
        <div className="settings-header">
          <h2>Settings</h2>
          <div className="settings-header-actions">
            {detectSummary && <span className="settings-summary">{detectSummary}</span>}
            <button className="settings-btn" onClick={autoDetectAll} disabled={!canDetect}
              title={canDetect ? 'Find the game, MO2 and tool locations automatically' : 'Auto-detect is not available in this build'}>
              Auto-Detect All
            </button>
            <button className="settings-close" onClick={onClose} title="Close"><X size={18} /></button>
          </div>
        </div>

        {!s ? (
          <div className="settings-body"><p className="settings-status">{status || 'Loading…'}</p></div>
        ) : (
          <>
            <div className="settings-layout">
              <nav className="settings-nav">
                {SECTIONS.map(x => (
                  <button key={x.id} className="settings-nav-item" onClick={() => jump(x.id)}>{x.title}</button>
                ))}
              </nav>

              <div className="settings-body">
                <Section id="language">
                  <label className="settings-field">
                    <span>{t('settings.languageLabel')}</span>
                    <select
                      aria-label={t('settings.languageLabel')}
                      value={SUPPORTED_LANGUAGES.find(l => l.code === i18n.language)?.code ?? 'en'}
                      onChange={e => setAppLanguage(e.target.value as SupportedLanguage)}
                    >
                      {SUPPORTED_LANGUAGES.map(lang => (
                        <option key={lang.code} value={lang.code}>
                          {lang.nativeLabel} ({lang.englishLabel})
                        </option>
                      ))}
                    </select>
                  </label>
                  <p className="settings-hint">{t('settings.languageHint')}</p>
                  <div className="settings-inline-actions">
                    <button
                      type="button"
                      className="settings-btn"
                      onClick={() => { resetToSystemLanguage(); }}
                    >
                      {t('common.useSystemLanguage', {
                        lang: SUPPORTED_LANGUAGES.find(l => l.code === detectSystemLanguage())?.nativeLabel ?? 'English',
                      })}
                    </button>
                  </div>
                </Section>

                <Section id="ai">
                  <label className="settings-field">
                    <span>AI Provider</span>
                    <select value={s.AiProvider} onChange={e => set('AiProvider', e.target.value)}>
                      <option value="anthropic">Claude (Anthropic API)</option>
                      <option value="claudecode">Claude Code (CLI)</option>
                      <option value="gemini">Gemini (Google API)</option>
                      <option value="ollama">Ollama (local)</option>
                    </select>
                  </label>

                  {(s.AiProvider === 'anthropic' || s.AiProvider === 'claudecode') && (() => {
                    const known = MODELS.some(m => m.id === s.Model);
                    return (
                      <label className="settings-field">
                        <span>Model</span>
                        <select
                          value={known ? s.Model : '__custom__'}
                          onChange={e => set('Model', e.target.value === '__custom__' ? '' : e.target.value)}
                        >
                          {MODELS.map(m => <option key={m.id} value={m.id}>{m.label}</option>)}
                          <option value="__custom__">Custom…</option>
                        </select>
                        {!known && (
                          <input value={s.Model} onChange={e => set('Model', e.target.value)}
                            placeholder="model id (e.g. claude-opus-4-8)" />
                        )}
                      </label>
                    );
                  })()}

                  {s.AiProvider === 'anthropic' && (
                    <label className="settings-field">
                      <span>Anthropic API Key {s.hasAnthropicApiKey ? <em>(configured ✓)</em> : <em>(not set)</em>}</span>
                      <input type="password" value={anthropicDraft}
                        onChange={e => setAnthropicDraft(e.target.value)}
                        placeholder={s.hasAnthropicApiKey ? 'leave blank to keep the current key' : 'sk-ant-…'} />
                    </label>
                  )}

                  {s.AiProvider === 'gemini' && (
                    <>
                      {(() => {
                        const known = GEMINI_MODELS.some(m => m.id === s.GeminiModel);
                        return (
                          <label className="settings-field">
                            <span>Gemini Model</span>
                            <select
                              value={known ? s.GeminiModel : '__custom__'}
                              onChange={e => set('GeminiModel', e.target.value === '__custom__' ? '' : e.target.value)}
                            >
                              {GEMINI_MODELS.map(m => <option key={m.id} value={m.id}>{m.label}</option>)}
                              <option value="__custom__">Custom…</option>
                            </select>
                            {!known && (
                              <input value={s.GeminiModel} onChange={e => set('GeminiModel', e.target.value)}
                                placeholder="model id (e.g. gemini-2.0-flash)" />
                            )}
                          </label>
                        );
                      })()}
                      <label className="settings-field">
                        <span>Gemini API Key {s.hasGeminiApiKey ? <em>(configured ✓)</em> : <em>(not set)</em>}</span>
                        <input type="password" value={geminiDraft}
                          onChange={e => setGeminiDraft(e.target.value)}
                          placeholder={s.hasGeminiApiKey ? 'leave blank to keep the current key' : 'AIza…'} />
                      </label>
                    </>
                  )}

                  {s.AiProvider === 'claudecode' && (
                    <>
                      <label className="settings-field">
                        <span>Claude Code Path</span>
                        <input value={s.ClaudeCodePath} onChange={e => set('ClaudeCodePath', e.target.value)} placeholder="claude" />
                      </label>
                      {!httpBridge && (
                        <div className="settings-inline">
                          <button className="settings-btn" onClick={testClaude}>Test CLI</button>
                          <span className="settings-test">{claudeTest}</span>
                        </div>
                      )}
                    </>
                  )}

                  {s.AiProvider === 'ollama' && (
                    <>
                      <label className="settings-field">
                        <span>Ollama URL</span>
                        <input value={s.OllamaUrl} onChange={e => set('OllamaUrl', e.target.value)} />
                      </label>
                      <label className="settings-field">
                        <span>Ollama Model</span>
                        <input value={s.OllamaModel} onChange={e => set('OllamaModel', e.target.value)} />
                      </label>
                    </>
                  )}
                  <AssistantSettings />
                </Section>

                <Section id="game">
                  {pathField('Fallout4Path', 'Fallout 4 Folder', 'Game install folder. Blank auto-detects.',
                    'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Fallout 4', 'Choose the Fallout 4 install folder')}
                  {pathField('DataFolder', 'Data Folder', 'Vanilla/Data folder used by Load Game / Mods. Blank auto-detects.',
                    '', 'Choose the game Data folder to load plugins from')}
                  {pathField('Mo2InstancePath', 'MO2 Instance', 'Folder holding mods/ and profiles/. Load Game / Mods remembers it.',
                    '', 'Choose the MO2 instance folder (contains mods/ and profiles/)')}
                  <div className="settings-field">
                    <div className="settings-field-head">
                      <label htmlFor="settings-read-large">Read large plugins into memory</label>
                      <input
                        id="settings-read-large"
                        type="checkbox"
                        checked={!!s.ReadLargePluginsIntoMemory}
                        onChange={e => set('ReadLargePluginsIntoMemory', e.target.checked as never)}
                        style={{ width: 'auto', flex: 'none' }}
                      />
                    </div>
                    <span className="settings-hint">
                      Saved with your settings only: no plugin load or save reads it yet, so turning it on changes nothing. Off by default.
                    </span>
                  </div>
                </Section>

                <Section id="output">
                  <div className="settings-field">
                    <div className="settings-field-head"><label htmlFor="settings-output-folder">Output Folder</label></div>
                    <div className="settings-input-row">
                      <input id="settings-output-folder" value={s.OutputFolder} onChange={e => set('OutputFolder', e.target.value)} />
                      <button className="settings-btn" onClick={() => browse('OutputFolder', 'Choose output folder for AI-authored plugins')}>Browse</button>
                    </div>
                    <span className="settings-hint">Where AI-authored plugins are written.</span>
                  </div>
                  {pathField('NewPluginFolder', 'New Plugin Folder',
                    'Where create_plugin writes new plugins. Full path outside the Data folder; blank uses the MO2 mods folder.',
                    '…\\mods\\FO4IDE New Plugins', 'Choose the folder new plugins are created in')}
                  {pathField('PrevisOutputFolder', 'Previs Output Folder',
                    'Where generated previs files are written. Blank uses the game Data folder.',
                    '…\\mods\\FO4IDE Previs', 'Choose the folder generated previs files are written to')}
                </Section>

                <Section id="tools">
                  {pathField('Archive2Path', 'Archive2', 'Blank auto-detects from the Fallout 4 or Creation Kit install.',
                    '…\\Tools\\Archive2\\Archive2.exe', 'Select Archive2.exe', EXE('Archive2'))}
                  {pathField('PapyrusCompilerPath', 'Papyrus Compiler', 'Blank auto-detects from the Fallout 4 install.',
                    '…\\Papyrus Compiler\\PapyrusCompiler.exe', 'Select PapyrusCompiler.exe', EXE('PapyrusCompiler'))}
                  {pathField('FfmpegPath', 'FFmpeg', 'Blank uses the bundled copy next to the exe.',
                    '…\\ffmpeg.exe', 'Select ffmpeg.exe', EXE('ffmpeg'))}
                  {pathField('XwmaEncodePath', 'xWMAEncode', 'Blank uses the bundled copy next to the exe.',
                    '…\\xWMAEncode.exe', 'Select xWMAEncode.exe', EXE('xWMAEncode'))}
                  {pathField('CkWikiPath', 'Creation Kit Wiki', 'Offline wiki mirror. Blank uses the copy bundled with the app.',
                    '…\\Creation Kit Wiki\\fallout4', 'Select the offline Creation Kit Wiki mirror folder')}
                </Section>

                <Section id="papyrus">
                  <PapyrusImportsEditor value={s.PapyrusBaseImports} onChange={v => set('PapyrusBaseImports', v)} onAdd={addImport} />
                </Section>

                <Section id="updates">
                  <UpdatesSection
                    autoCheckUpdates={s.AutoCheckUpdates ?? true}
                    updateRepository={s.UpdateRepository ?? ''}
                    onAutoCheckChange={enabled => setS(prev => (prev ? { ...prev, AutoCheckUpdates: enabled } : prev))}
                    onRepositoryChange={repo => set('UpdateRepository', repo)}
                    initialUpdateInfo={initialUpdateInfo}
                    onUpdateChecked={onUpdateChecked}
                  />
                </Section>
              </div>
            </div>

            <div className="settings-footer">
              <span className="settings-status">{status}</span>
              <div className="settings-actions">
                <button className="settings-btn" onClick={onClose}>Cancel</button>
                <button className="settings-btn primary" onClick={save}>Save</button>
              </div>
            </div>
          </>
        )}
      </div>
    </div>
  );
}
