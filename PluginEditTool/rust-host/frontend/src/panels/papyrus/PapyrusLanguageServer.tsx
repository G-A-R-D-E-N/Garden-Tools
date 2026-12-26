import { useState } from 'react';
import { PlugZap } from 'lucide-react';

type LspCommand = { command: string; args: string[] };

const quoted = (part: string) => {
  if (/[$`"';|&<>()!*?]/.test(part)) return `'${part.replace(/'/g, "'\\''")}'`;
  return /\s/.test(part) ? `"${part}"` : part;
};

export function PapyrusLanguageServer() {
  const [open, setOpen] = useState(false);
  const [command, setCommand] = useState<LspCommand | null>(null);
  const [refusal, setRefusal] = useState('');

  const toggle = async () => {
    if (open) { setOpen(false); return; }
    setOpen(true);
    const host = window.chrome?.webview?.hostObjects?.settings;
    if (!host?.GetPapyrusLspCommand) { setRefusal('This host does not provide the language server.'); return; }
    try {
      setCommand(JSON.parse(await host.GetPapyrusLspCommand()) as LspCommand);
      setRefusal('');
    } catch (caught) {
      setRefusal(caught instanceof Error ? caught.message : String(caught));
    }
  };

  const line = command ? [command.command, ...command.args].map(quoted).join(' ') : '';

  return (
    <div className="papyrus-lsp">
      <button type="button" className="papyrus-mode" aria-expanded={open} onClick={() => void toggle()}>
        <PlugZap size={14} /> Language server
      </button>
      {open && (
        <div className="papyrus-lsp-card" role="dialog" aria-label="Papyrus language server">
          <p>Point an external editor at this command to get Papyrus diagnostics, completion, hover and go to definition over stdio.</p>
          {refusal && <div className="papyrus-warn" role="alert">{refusal}</div>}
          {line && (
            <>
              <textarea aria-label="Language server command" readOnly rows={3} value={line} onFocus={event => event.target.select()} />
              <button type="button" className="papyrus-mode" onClick={() => void navigator.clipboard.writeText(line)}>Copy command</button>
              <p>Extra script folders: add <code>--papyrus-import &lt;folder&gt;</code> once per folder.</p>
            </>
          )}
        </div>
      )}
    </div>
  );
}
