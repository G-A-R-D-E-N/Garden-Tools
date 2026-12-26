import { useState } from 'react';
import type { MaterialHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { useDialogs } from '../../core/useDialogs';

const SOURCE_FILTER = 'Material or mesh (*.bgsm;*.nif)|*.bgsm;*.nif|All files|*.*';
const SHOWN_ITEMS = 100;
const baseName = (p: string) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() || p;

interface UpgradeItem {
  source: string;
  status: 'ready' | 'upgraded' | 'skipped' | 'failed';
  detail: string;
  outputs: string[];
}

interface UpgradeReply {
  dryRun: boolean;
  found: number;
  ready: number;
  upgraded: number;
  skipped: number;
  failed: number;
  warnings: string[];
  items: UpgradeItem[];
}

interface PathFieldProps {
  label: string;
  value: string;
  onChange: (value: string) => void;
  buttons: { text: string; pick: () => Promise<string> }[];
  onError: (error: string) => void;
}

function PathField({ label, value, onChange, buttons, onError }: PathFieldProps) {
  const browse = async (pick: () => Promise<string>) => {
    try {
      const picked = await pick();
      if (picked) onChange(picked);
    } catch (e) { onError(errorText(e)); }
  };
  return (
    <div className="papyrus-field">
      <span>{label}</span>
      <div className="papyrus-input-row">
        <input aria-label={label} value={value} onChange={e => onChange(e.target.value)} />
        {buttons.map(button => (
          <button key={button.text} className="sidebar-action-btn" aria-label={`${button.text} ${label}`}
                  onClick={() => void browse(button.pick)}>{button.text}</button>
        ))}
      </div>
    </div>
  );
}

function UpgradeResult({ reply }: { reply: UpgradeReply }) {
  const done = reply.dryRun ? `${reply.ready} ready` : `${reply.upgraded} upgraded`;
  return (
    <div>
      <div className="nif-geo-info" role="status">
        {reply.dryRun ? 'Dry run: ' : ''}{reply.found} found, {done}, {reply.skipped} skipped, {reply.failed} failed
      </div>
      {reply.warnings.map((warning, index) => (
        <div key={index} className="papyrus-warn">{warning}</div>
      ))}
      {reply.items.slice(0, SHOWN_ITEMS).map((item, index) => (
        <div key={index} className="nif-geo-info" title={item.source}>
          {baseName(item.source)}: {item.status}{item.detail ? ` - ${item.detail}` : ''}
          {item.outputs.length ? ` (writes ${item.outputs.join(', ')})` : ''}
        </div>
      ))}
      {reply.found > SHOWN_ITEMS && <div className="nif-geo-info">Only the first {SHOWN_ITEMS} are listed.</div>}
    </div>
  );
}

export default function PbrUpgrade({ material, confirm, appendLog, initialSource }: {
  material: MaterialHost;
  confirm: ReturnType<typeof useDialogs>['confirm'];
  appendLog: (line: string) => void;
  initialSource: string;
}) {
  const [source, setSource] = useState(initialSource);
  const [output, setOutput] = useState('');
  const [dataFolder, setDataFolder] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [result, setResult] = useState<{ inputs: string; reply: UpgradeReply } | null>(null);
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const inputs = JSON.stringify([source, output, dataFolder, overwrite]);
  const planned = result && result.inputs === inputs && result.reply.dryRun ? result.reply.ready : 0;
  const ready = Boolean(source.trim());

  const run = async (dryRun: boolean) => {
    const reply = JSON.parse(await material.UpgradePbr(
      source.trim(), output.trim(), dataFolder.trim(), dryRun, overwrite)) as UpgradeReply;
    setResult({ inputs, reply });
    return reply;
  };

  const guarded = async (action: () => Promise<void>) => {
    setBusy(true); setError('');
    try { await action(); } catch (e) { setError('PBR upgrade failed: ' + errorText(e)); }
    finally { setBusy(false); }
  };

  const apply = async () => {
    const message = `${planned} item(s) will be written to ${output.trim()}. The result needs Fallout 4 Fusion Shaders (F4FS).`;
    if (!await confirm({ title: 'Upgrade to PBR?', confirmLabel: 'Upgrade', message })) return;
    const reply = await run(false);
    appendLog(`• upgraded ${reply.upgraded}, skipped ${reply.skipped}, failed ${reply.failed}`);
  };

  return (
    <div className="papyrus-form">
      <div className="nif-view-hint">
        Upgrades version 2 materials, and the meshes that use them, to PBR: version 22 BGSM files, new _r and _l
        textures, and NIF texture set slots 8 and 9. The result needs Fallout 4 Fusion Shaders (F4FS); Fallout 4
        on its own cannot render it. Sources must be inside a materials or meshes folder and are not changed.
      </div>
      <PathField label="Source material, mesh or folder" value={source} onChange={setSource} onError={setError} buttons={[
        { text: 'File…', pick: () => material.BrowseForFile('Select a BGSM or NIF', SOURCE_FILTER) },
        { text: 'Folder…', pick: () => material.BrowseForFolder('Folder of materials and meshes') },
      ]} />
      <PathField label="Output folder" value={output} onChange={setOutput} onError={setError} buttons={[
        { text: 'Browse…', pick: () => material.BrowseForFolder('Folder for the upgraded files') },
      ]} />
      <PathField label="Extra Data folder (optional)" value={dataFolder} onChange={setDataFolder} onError={setError} buttons={[
        { text: 'Browse…', pick: () => material.BrowseForFolder('Data folder with more textures or BA2 archives') },
      ]} />
      <div className="papyrus-opts">
        <label><input type="checkbox" checked={overwrite} onChange={e => setOverwrite(e.target.checked)} /> Replace existing outputs</label>
      </div>
      <div className="papyrus-input-row">
        <button className="sidebar-action-btn" onClick={() => void guarded(async () => { await run(true); })}
                disabled={busy || !ready}>Dry run</button>
        <button className="sidebar-action-btn" onClick={() => void guarded(apply)}
                disabled={busy || !ready || !output.trim() || planned === 0}>Upgrade</button>
      </div>
      {error && <div className="papyrus-warn" role="alert">{error}</div>}
      {result && <UpgradeResult reply={result.reply} />}
    </div>
  );
}
