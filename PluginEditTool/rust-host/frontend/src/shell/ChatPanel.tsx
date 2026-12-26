import { useEffect, useState } from 'react';
import { ClipboardCopy, MessageSquare, Terminal, Check } from 'lucide-react';
import './ChatPanel.css';
import './NativeMcpPanel.css';
import OpenCodeCard from './OpenCodeCard';
import { errorText } from '../core/errors';

const MCP_COMMAND = 'fo4ide --mcp';

function defaultOpenCodeLauncher() {
  if (typeof navigator !== 'undefined' && /linux/i.test(navigator.userAgent || navigator.platform || '')) {
    return 'fo4ide';
  }
  return 'FO4RecordEditor.exe';
}

function buildOpenCodeSnippet(model: string) {
  const config: Record<string, unknown> = {
    $schema: 'https://opencode.ai/config.json',
  };
  if (model.trim()) config.model = model.trim();
  config.mcp = {
    fo4editor: {
      type: 'local',
      command: [defaultOpenCodeLauncher(), '--mcp', '--attach'],
      enabled: true,
      timeout: 360000,
    },
  };
  return JSON.stringify(config, null, 2);
}

export default function ChatPanel() {
  const [prompt, setPrompt] = useState('');
  const [copied, setCopied] = useState<'command' | 'opencode' | 'prompt' | ''>('');
  const [openCodeModel, setOpenCodeModel] = useState('');
  const [settingsError, setSettingsError] = useState(false);
  const [copyError, setCopyError] = useState('');

  useEffect(() => {
    const handler = (event: Event) => {
      const detail = (event as CustomEvent).detail;
      if (typeof detail === 'string' && detail.trim()) {
        setPrompt(detail.trim());
        setCopied('');
      }
    };
    window.addEventListener('fo4:ask-ai', handler);
    return () => window.removeEventListener('fo4:ask-ai', handler);
  }, []);

  const copy = async (kind: 'command' | 'opencode' | 'prompt', value: string) => {
    setCopyError('');
    try {
      await navigator.clipboard.writeText(value);
      setCopied(kind);
      window.setTimeout(() => setCopied(current => current === kind ? '' : current), 1200);
    } catch (err) {
      setCopied('');
      setCopyError(`Copy failed: ${errorText(err)}`);
    }
  };

  const copyOpenCodeConfig = async () => {
    let model = openCodeModel;
    const h = window.chrome?.webview?.hostObjects?.settings;
    if (h?.GetSettings) {
      try {
        const raw = JSON.parse(await h.GetSettings()) as { OpenCodeModel?: string };
        model = raw.OpenCodeModel ?? '';
        setOpenCodeModel(model);
        setSettingsError(false);
      } catch {
        setSettingsError(true);
        return;
      }
    }
    await copy('opencode', buildOpenCodeSnippet(model));
  };

  return (
    <div className="ai-panel">
      <div className="chat-toolbar">
        <MessageSquare size={15} />
        <span className="chat-native-title">AI via native MCP</span>
      </div>

      <div className="ai-content chat-native-content">
        <div className="ai-chat-bubble system">
          FO4IDE exposes its plugin, Papyrus, archive, material, audio, NIF, and other tools through the native stdio MCP server.
          Sign in with OpenCode below to pick the model used for chat and MCP.
        </div>

        {copyError && <div className="chat-native-note" role="alert">{copyError}</div>}

        <OpenCodeCard
          openCodeModel={openCodeModel}
          onModelChange={setOpenCodeModel}
          onSettingsErrorChange={setSettingsError}
        />

        <div className="chat-native-card">
          <div className="chat-native-card-title"><Terminal size={13} /> Start the MCP server</div>
          <code className="chat-native-command">{MCP_COMMAND}</code>
          <div style={{ display: 'flex', gap: 6, flexWrap: 'wrap' }}>
            <button type="button" className="chat-native-action" onClick={() => copy('command', MCP_COMMAND)}>
              {copied === 'command' ? <Check size={13} /> : <ClipboardCopy size={13} />}
              {copied === 'command' ? 'Copied' : 'Copy command'}
            </button>
            <button
              type="button"
              className="chat-native-action"
              onClick={() => void copyOpenCodeConfig()}
              disabled={settingsError}
            >
              {copied === 'opencode' ? <Check size={13} /> : <ClipboardCopy size={13} />}
              {copied === 'opencode' ? 'Copied OpenCode config' : 'Copy OpenCode config'}
            </button>
          </div>
          <div className="chat-native-note">
            Configure Claude, Codex, OpenCode, or another MCP client to launch that command over stdio.
          </div>
        </div>

        {prompt ? (
          <div className="chat-native-card">
            <div className="chat-native-card-title">Prompt from FO4IDE</div>
            <pre className="chat-native-prompt">{prompt}</pre>
            <button type="button" className="chat-native-action" onClick={() => copy('prompt', prompt)}>
              {copied === 'prompt' ? <Check size={13} /> : <ClipboardCopy size={13} />}
              {copied === 'prompt' ? 'Copied' : 'Copy prompt'}
            </button>
          </div>
        ) : (
          <div className="chat-native-note chat-native-empty">
            Record actions such as “Ask AI: what breaks?” will place their generated prompt here for an MCP-connected client.
          </div>
        )}
      </div>
    </div>
  );
}
