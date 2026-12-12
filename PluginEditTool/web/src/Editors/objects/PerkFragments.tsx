import { useCallback, useEffect, useRef, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import FragmentCodeForm, { type FragmentFolders, type FragmentSlot, type FragmentWrite } from '../FragmentCodeForm';
import { friendlyError } from '../friendlyErrors';
import type { RecordEditor } from '../record/useRecordEditor';
import { perkFragmentFunction } from './objectData';

export interface PerkEffect {
  type: string; rank: number; priority: number; entryPoint?: number; function?: number;
  parameters?: { entryId?: number; buttonLabel?: string };
}
export interface PerkFragment { id: number; script: string; function: string }
export interface PerkEffects { effects: PerkEffect[]; fragmentScript?: string | null; fragments?: PerkFragment[] }

function effectLabel(effect: PerkEffect, at: number, entryId: number) {
  const button = effect.parameters?.buttonLabel ? `: ${effect.parameters.buttonLabel}` : '';
  return `Effect ${at + 1}, rank ${effect.rank + 1}, entry point ${effect.entryPoint ?? 0}${button} (entry ID ${entryId})`;
}

function perkSlots(entries: PerkEffects): FragmentSlot[] {
  const fragments = entries.fragments ?? [];
  const slots: FragmentSlot[] = [];
  entries.effects.forEach((effect, at) => {
    const entryId = effect.parameters?.entryId;
    if (effect.type !== 'entry_point' || entryId === undefined || slots.some(slot => slot.id === String(entryId))) return;
    slots.push({
      id: String(entryId), label: effectLabel(effect, at, entryId),
      functionName: perkFragmentFunction(entryId), bound: fragments.find(f => f.id === entryId),
    });
  });
  return slots;
}

export default function PerkFragmentsPanel({ editor }: { editor: RecordEditor }) {
  const [entries, setEntries] = useState<PerkEffects | null>(null);
  const [problem, setProblem] = useState('');
  const [error, setError] = useState('');
  const [folders, setFolders] = useState<FragmentFolders>({ outputDir: '', importsDir: '' });
  const latest = useRef(0);
  const load = useCallback(async () => {
    const b = getBackend();
    if (!b) { setProblem('No backend bridge.'); return; }
    const mine = ++latest.current;
    try {
      const raw = await b.GetPerkEffects(editor.plugin, editor.formKey);
      if (mine !== latest.current) return;
      setEntries((typeof raw === 'string' ? JSON.parse(raw) : raw) as PerkEffects);
      setProblem('');
    } catch (e) {
      if (mine === latest.current) setProblem(friendlyError(errorText(e)).text);
    }
  }, [editor.plugin, editor.formKey]);
  useEffect(() => { void Promise.resolve().then(load); }, [load, editor.snap]);
  if (problem) return <p className="rec-warning">{problem}</p>;
  if (!entries) return <span className="rec-muted">Reading the perk…</span>;
  const fragments = entries.fragments ?? [];
  const slots = perkSlots(entries);
  const orphans = fragments.filter(f => !slots.some(slot => slot.id === String(f.id)));
  const backend = getBackend();
  const write = backend
    ? async (fragment: FragmentWrite): Promise<boolean> => {
      setError('');
      try {
        await backend.SetPerkFragmentCode(editor.plugin, editor.formKey, Number(fragment.slot), fragment.scriptName,
          fragment.outputDir, fragment.importsDir, fragment.code);
        void editor.reload();
        return true;
      } catch (e) {
        setError(friendlyError(errorText(e)).text);
        return false;
      } finally {
        await load();
      }
    }
    : null;
  const listed = [
    ...slots.filter(slot => slot.bound).map(slot => ({ key: slot.id, text: `${slot.label}: ${slot.bound?.script} · ${slot.bound?.function}` })),
    ...orphans.map(f => ({ key: `gone-${f.id}`, text: `Entry ID ${f.id} (no longer on the perk): ${f.script} · ${f.function}` })),
  ];
  return (
    <div className="rec-fragments" role="group" aria-label="Perk fragments">
      {error && <span className="rec-error" role="alert">{error}</span>}
      {listed.length === 0
        ? <p className="rec-muted">No script fragment is attached to this perk.</p>
        : <ul className="fragment-list" aria-label="Attached fragments">{listed.map(row => <li key={row.key}>{row.text}</li>)}</ul>}
      {slots.length === 0
        ? <p className="rec-muted">Add an entry point effect with an entry ID first, such as Add Activate Choice. A fragment is bound to the entry ID of its entry point.</p>
        : (
          <FragmentCodeForm key={editor.formKey} slots={slots} initialSlot={slots[0].id}
            defaultScript={entries.fragmentScript || `PRKF_${editor.formKey.split(':')[0]}`} owner="perk" noKmyQuest
            placeholder="akTargetRef is the reference the entry point acts on and akActor has the perk, for example: akTargetRef.Activate(akActor)"
            helpTopic="object-perk-fragment" folders={folders} onFolders={setFolders} write={write} />
        )}
    </div>
  );
}
