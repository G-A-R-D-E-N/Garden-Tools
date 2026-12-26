import AssistantSettings from '../assistant/AssistantSettings';
import Section from './SettingsSection';
import type { CliTools } from './useCliTools';
import type { SettingsForm } from './useSettingsForm';
import type { SetSetting, Settings } from './settingsModel';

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

interface FieldProps {
  s: Settings;
  set: SetSetting;
}

export default function SettingsAiSection({ s, form, cli }: { s: Settings; form: SettingsForm; cli: CliTools }) {
  const { set, anthropicDraft, setAnthropicDraft, geminiDraft, setGeminiDraft } = form;
  return (
    <Section id="ai">
      <label className="settings-field">
        <span>AI Provider</span>
        <select value={s.AiProvider} onChange={e => set('AiProvider', e.target.value)}>
          <option value="anthropic">Claude (Anthropic API)</option>
          <option value="claudecode">Claude Code (CLI)</option>
          <option value="opencode">OpenCode (CLI)</option>
          <option value="gemini">Gemini (Google API)</option>
          <option value="ollama">Ollama (local)</option>
        </select>
      </label>

      {(s.AiProvider === 'anthropic' || s.AiProvider === 'claudecode') && (
        <ModelSelect label="Model" models={MODELS} value={s.Model} onChange={v => set('Model', v)}
          placeholder="model id (e.g. claude-opus-4-8)" />
      )}

      {s.AiProvider === 'anthropic' && (
        <ApiKeyField label="Anthropic API Key" configured={s.hasAnthropicApiKey} value={anthropicDraft}
          onChange={setAnthropicDraft} emptyPlaceholder="sk-ant-…" />
      )}

      {s.AiProvider === 'gemini' && (
        <>
          <ModelSelect label="Gemini Model" models={GEMINI_MODELS} value={s.GeminiModel} onChange={v => set('GeminiModel', v)}
            placeholder="model id (e.g. gemini-2.0-flash)" />
          <ApiKeyField label="Gemini API Key" configured={s.hasGeminiApiKey} value={geminiDraft}
            onChange={setGeminiDraft} emptyPlaceholder="AIza…" />
        </>
      )}

      {s.AiProvider === 'claudecode' && <ClaudeCodeFields s={s} set={set} cli={cli} />}
      {s.AiProvider === 'opencode' && <OpenCodeFields s={s} set={set} cli={cli} />}
      {s.AiProvider === 'ollama' && <OllamaFields s={s} set={set} />}
      <AssistantSettings />
    </Section>
  );
}

function ModelSelect({ label, models, value, onChange, placeholder }: {
  label: string;
  models: { id: string; label: string }[];
  value: string;
  onChange: (value: string) => void;
  placeholder: string;
}) {
  const known = models.some(m => m.id === value);
  return (
    <label className="settings-field">
      <span>{label}</span>
      <select
        value={known ? value : '__custom__'}
        onChange={e => onChange(e.target.value === '__custom__' ? '' : e.target.value)}
      >
        {models.map(m => <option key={m.id} value={m.id}>{m.label}</option>)}
        <option value="__custom__">Custom…</option>
      </select>
      {!known && (
        <input value={value} onChange={e => onChange(e.target.value)} placeholder={placeholder} />
      )}
    </label>
  );
}

function ApiKeyField({ label, configured, value, onChange, emptyPlaceholder }: {
  label: string;
  configured: boolean;
  value: string;
  onChange: (value: string) => void;
  emptyPlaceholder: string;
}) {
  return (
    <label className="settings-field">
      <span>{label} {configured ? <em>(configured ✓)</em> : <em>(not set)</em>}</span>
      <input type="password" value={value}
        onChange={e => onChange(e.target.value)}
        placeholder={configured ? 'leave blank to keep the current key' : emptyPlaceholder} />
    </label>
  );
}

function ClaudeCodeFields({ s, set, cli }: FieldProps & { cli: CliTools }) {
  const { testClaude, claudeTest } = cli;
  const httpBridge = (window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean }).__FO4IDE_HTTP_BRIDGE__ ?? false;
  return (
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
  );
}

function OpenCodeFields({ s, set, cli }: FieldProps & { cli: CliTools }) {
  const {
    loginOpenCode, installOpenCodeMcp, openCodeInstalling, refreshOpenCode, openCodeLoading, testOpenCode,
    openCodeAuth, openCodeTest,
  } = cli;
  return (
    <>
      <label className="settings-field">
        <span>OpenCode Path</span>
        <input value={s.OpenCodePath ?? ''} onChange={e => set('OpenCodePath', e.target.value)} placeholder="opencode" />
      </label>
      <div className="settings-inline">
        <button type="button" className="settings-btn" onClick={loginOpenCode}>Sign in with OpenCode</button>
        <button type="button" className="settings-btn" onClick={installOpenCodeMcp} disabled={openCodeInstalling}>
          {openCodeInstalling ? 'Installing…' : 'Install MCP in OpenCode'}
        </button>
        <button type="button" className="settings-btn" onClick={() => void refreshOpenCode()} disabled={openCodeLoading}>
          {openCodeLoading ? 'Loading…' : 'Refresh models'}
        </button>
        <button type="button" className="settings-btn" onClick={testOpenCode}>Test CLI</button>
      </div>
      {(openCodeAuth?.summary || openCodeTest) && (
        <div className="settings-hint">
          {openCodeAuth?.summary ? `${openCodeAuth.loggedIn ? '✓ ' : ''}${openCodeAuth.summary}` : ''}
          {openCodeAuth?.summary && openCodeTest ? ' · ' : ''}
          {openCodeTest}
        </div>
      )}
      <OpenCodeModelField s={s} set={set} models={cli.openCodeModels} />
    </>
  );
}

function OpenCodeModelField({ s, set, models: openCodeModels }: FieldProps & { models: string[] }) {
  const currentModel = s.OpenCodeModel ?? '';
  const known = openCodeModels.length > 0 && openCodeModels.includes(currentModel);
  return (
    <label className="settings-field">
      <span>OpenCode Model (used for Chat &amp; MCP config)</span>
      {openCodeModels.length > 0 && (
        <select
          value={known ? currentModel : '__custom__'}
          onChange={e => set('OpenCodeModel', e.target.value === '__custom__' ? '' : e.target.value)}
        >
          <option value="__custom__">Custom / default…</option>
          {openCodeModels.map(id => <option key={id} value={id}>{id}</option>)}
        </select>
      )}
      {(!known || openCodeModels.length === 0) && (
        <input
          value={currentModel}
          onChange={e => set('OpenCodeModel', e.target.value)}
          placeholder="provider/model (e.g. anthropic/claude-sonnet-4-5)"
        />
      )}
    </label>
  );
}

function OllamaFields({ s, set }: FieldProps) {
  return (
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
  );
}
