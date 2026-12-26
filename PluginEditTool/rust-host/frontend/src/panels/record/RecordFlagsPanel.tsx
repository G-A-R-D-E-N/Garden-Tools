import { useEffect, useState } from 'react';
import { getRecords, type RecordFlagBitsResult, type RecordFlagsResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import './RecordFlagsPanel.css';

const pickPlugin = (plugins: string[], wanted: string) => (plugins.includes(wanted) ? wanted : plugins[plugins.length - 1] ?? '');

function FlagPlugin({ plugins, activePlugin, onSelect }: { plugins: string[]; activePlugin: string; onSelect: (name: string) => void }) {
  if (plugins.length <= 1) return <span className="rfp-plugin">{activePlugin}</span>;
  return (
    <label className="rfp-plugin">
      Plugin
      <select value={activePlugin} onChange={e => onSelect(e.target.value)}>
        {plugins.map(p => <option key={p} value={p}>{p}</option>)}
      </select>
    </label>
  );
}

function FlagGrid({ data, writable, busy, toggle }: {
  data: RecordFlagsResult; writable: boolean; busy: boolean; toggle: (bit: number, value: boolean) => Promise<void>;
}) {
  return (
    <div className="rfp-grid">
      {data.rows.map(row => (
        <label key={row.bit} className={`rfp-flag${row.editable && writable ? '' : ' rfp-flag-locked'}`}
               title={row.editable ? `Bit ${row.bit}` : `Bit ${row.bit}: changed by dedicated operations only`}>
          <input type="checkbox" checked={row.set} disabled={busy || !writable || !row.editable}
                 onChange={e => { void toggle(row.bit, e.target.checked); }} />
          {row.name}
        </label>
      ))}
    </div>
  );
}

export default function RecordFlagsPanel({ formKey, plugins, initialPlugin, editablePlugins, onChanged }: {
  formKey: string;
  plugins: string[];
  initialPlugin: string;
  editablePlugins: string[];
  onChanged?: () => void | Promise<void>;
}) {
  const [plugin, setPlugin] = useState(() => pickPlugin(plugins, initialPlugin));
  const [data, setData] = useState<RecordFlagsResult | null>(null);
  const [error, setError] = useState('');
  const [note, setNote] = useState('');
  const [busy, setBusy] = useState(false);
  const [tick, setTick] = useState(0);
  const records = getRecords();
  const activePlugin = pickPlugin(plugins, plugin);
  const writable = editablePlugins.includes(activePlugin);

  useEffect(() => {
    if (!records || !activePlugin) return;
    let cancelled = false;
    void (async () => {
      try {
        const parsed = JSON.parse(await records.GetRecordFlags(activePlugin, formKey)) as RecordFlagsResult;
        if (cancelled) return;
        setData(parsed);
        setError('');
      } catch (e) {
        if (cancelled) return;
        setData(null);
        setError(errorText(e));
      }
    })();
    return () => { cancelled = true; };
  }, [records, activePlugin, formKey, tick]);

  const toggle = async (bit: number, value: boolean) => {
    if (!records || !activePlugin) return;
    setBusy(true);
    setNote('');
    try {
      const reply = JSON.parse(await records.SetRecordFlagBits(activePlugin, [formKey], bit, value)) as RecordFlagBitsResult;
      setNote([...reply.skipped.map(s => s.reason), reply.message].join('; '));
      setTick(n => n + 1);
      if (reply.changed > 0) await onChanged?.();
    } catch (e) {
      setNote(errorText(e));
      setTick(n => n + 1);
    } finally { setBusy(false); }
  };

  if (!records) return <div className="rfp-empty">The editor host is not available.</div>;

  return (
    <div className="rfp">
      <div className="rfp-head">
        <FlagPlugin plugins={plugins} activePlugin={activePlugin} onSelect={name => { setNote(''); setPlugin(name); }} />
        {data && <span className="rfp-raw">flags 0x{data.flags.toString(16).toUpperCase().padStart(8, '0')}</span>}
        {!writable && <span className="rfp-ro">read-only plugin</span>}
      </div>
      {error && <div className="rfp-error">{error}</div>}
      {data && <FlagGrid data={data} writable={writable} busy={busy} toggle={toggle} />}
      {note && <div className="rfp-note">{note}</div>}
    </div>
  );
}
