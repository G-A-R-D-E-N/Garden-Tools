import { useCallback, useEffect, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import FragmentCodeForm, { type FragmentBinding, type FragmentFolders, type FragmentSlot, type FragmentWrite } from '../FragmentCodeForm';
import { friendlyError } from '../friendlyErrors';

interface PackageFragmentDto extends FragmentBinding {
  event: number;
  kind?: number;
}

interface Bindings {
  script?: string;
  fragments: PackageFragmentDto[];
}

const EVENTS = [
  { event: 0, label: 'Begin (when the package starts)', functionName: 'Fragment_Begin' },
  { event: 1, label: 'End (when the package ends)', functionName: 'Fragment_End' },
  { event: 2, label: 'Change (when the actor switches away)', functionName: 'Fragment_Change' },
] as const;

const parseBindings = (raw: string | object): Bindings => {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<Bindings> & { state?: string; failure?: string };
  if (parsed.state === 'unreadable') {
    throw new Error(`The script fragments on this package could not be read: ${parsed.failure || 'unknown format'}`);
  }
  // Constraint: the Rust host sends the VMAD flag bit (1, 2, 4) as kind, not the event index.
  const fragments = (parsed.fragments ?? []).map(row => ({ ...row, event: row.event ?? [1, 2, 4].indexOf(row.kind ?? 0) }));
  return { script: parsed.script, fragments };
};

export default function PackageFragments({ plugin, formKey, onChanged }: { plugin: string; formKey: string; onChanged: () => void }) {
  const [bindings, setBindings] = useState<Bindings | null>(null);
  const [error, setError] = useState('');
  const [folders, setFolders] = useState<FragmentFolders>({ outputDir: '', importsDir: '' });

  const load = useCallback(async () => {
    const b = getBackend();
    if (!b) return;
    try { setBindings(parseBindings(await b.GetPackageFragments(plugin, formKey))); }
    catch (e) { setError(friendlyError(errorText(e)).text); }
  }, [plugin, formKey]);
  useEffect(() => { void Promise.resolve().then(load); }, [load]);

  const b = getBackend();
  const write = b
    ? async (fragment: FragmentWrite): Promise<boolean> => {
      setError('');
      try {
        await b.SetPackageFragmentCode(plugin, formKey, Number(fragment.slot), fragment.scriptName, fragment.outputDir,
          fragment.importsDir, fragment.code, fragment.kmyQuest);
        onChanged();
        return true;
      } catch (e) {
        setError(friendlyError(errorText(e)).text);
        return false;
      } finally {
        await load();
      }
    }
    : null;

  if (!bindings) return <div className="rec-muted" role="status">{error || 'Loading...'}</div>;
  const slots: FragmentSlot[] = EVENTS.map(entry => ({
    id: String(entry.event), label: entry.label, functionName: entry.functionName,
    bound: bindings.fragments.find(f => f.event === entry.event),
  }));
  const bound = slots.filter(slot => slot.bound);
  return (
    <div className="rec-fragments">
      {error && <span className="rec-error" role="alert">{error}</span>}
      {bound.length === 0
        ? <p className="rec-muted">No script fragment is attached to this package.</p>
        : (
          <ul className="fragment-list" aria-label="Attached fragments">
            {bound.map(slot => <li key={slot.id}>{slot.label}: {slot.bound?.script} · {slot.bound?.function}</li>)}
          </ul>
        )}
      <FragmentCodeForm key={formKey} slots={slots} initialSlot="0" defaultScript={bindings.script ?? `PF_${formKey.split(':')[0]}`}
        owner="package" placeholder="akActor is the actor running the package, for example: akActor.EvaluatePackage()"
        helpTopic="package-fragment" folders={folders} onFolders={setFolders} write={write} />
    </div>
  );
}
