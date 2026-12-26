import { useEffect, useRef, useState } from 'react';
import { getBackend, type RecordStringEdit, type StringsHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import { ensureEditSession } from '../cell/patch/cellPatchTarget';

interface Selection { environment: number; plugin: string; language: string }

interface Surface {
  setBusy: (busy: boolean) => void;
  setError: (message: string) => void;
  reload: () => void;
}

const sameBinding = (a: RecordStringEdit, b: RecordStringEdit) =>
  a.recordPlugin.toLowerCase() === b.recordPlugin.toLowerCase() && a.localId === b.localId &&
  a.subrecord === b.subrecord && a.index === b.index;

export const recordEditId = (edit: RecordStringEdit) =>
  `${edit.localId.toString(16).toUpperCase().padStart(6, '0')}:${edit.recordPlugin}`;

export function useRecordStringEdits(
  strings: StringsHost | undefined, { environment, plugin, language }: Selection, surface: Surface,
  onLocalized: (plugin: string) => void,
) {
  const { confirm } = useDialogs();
  const context = `${environment}|${plugin}|${language}`;
  const [drafts, setDrafts] = useState<Record<string, RecordStringEdit[]>>({});
  const [done, setDone] = useState<{ context: string; text: string } | null>(null);
  const contextRef = useRef(context);
  useEffect(() => { contextRef.current = context; });
  const { setBusy, setError, reload } = surface;
  const edits = drafts[context] ?? [];

  const update = (key: string, change: (list: RecordStringEdit[]) => RecordStringEdit[]) =>
    setDrafts(all => ({ ...all, [key]: change(all[key] ?? []) }));

  const write = async (label: string, call: (host: StringsHost) => Promise<string>) => {
    if (!strings || !plugin) return;
    setBusy(true);
    setDone(null);
    try {
      const session = await ensureEditSession(getBackend(), plugin);
      if (session.error) throw new Error(session.error);
      const text = await call(strings);
      setDone({ context, text });
      if (contextRef.current !== context) { setBusy(false); return; }
      setError('');
      reload();
    } catch (e) {
      setBusy(false);
      setError(`${label}: ${errorText(e)}`);
    }
  };

  const stage = (edit: RecordStringEdit) =>
    update(context, list => [...list.filter(other => !sameBinding(other, edit)), edit]);

  const remove = (edit: RecordStringEdit) => update(context, list => list.filter(other => other !== edit));

  const apply = () => {
    if (edits.length === 0) return;
    void write(`Could not apply record edits to ${plugin}`, async host => {
      const reply = JSON.parse(await host.ApplyStringEdits(plugin, language, edits)) as { results?: { status?: string }[] };
      // The host replies with one result per edit, in the order sent.
      const outcomes = edits.map((edit, i) => ({ edit, status: reply.results?.[i]?.status ?? 'no status returned' }));
      const accepted = outcomes.filter(o => o.status === 'updated' || o.status === 'unchanged').map(o => o.edit);
      const refused = outcomes.filter(o => !accepted.includes(o.edit))
        .map(({ edit, status }) => `${recordEditId(edit)} ${edit.subrecord}[${edit.index}] (${status})`);
      update(context, list => list.filter(edit => !accepted.includes(edit)));
      return [
        `Applied ${accepted.length} record edit(s) to ${plugin} (${language}).`,
        'String tables are written to disk immediately; save the plugin to keep its records.',
        ...(refused.length ? [`Not applied, still staged: ${refused.join(', ')}.`] : []),
      ].join(' ');
    });
  };

  const localize = async () => {
    if (!await confirm({
      title: 'Localize plugin?', danger: true, confirmLabel: 'Localize',
      message: `Move the text inside ${plugin} into ${language} string tables? The string tables and the plugin both need saving afterwards.`,
    })) return;
    await write(`Could not localize ${plugin}`, async host => {
      const reply = JSON.parse(await host.LocalizePlugin(plugin, language)) as { status?: string; converted?: number };
      if (reply.status === 'converted' || reply.status === 'alreadyLocalized') onLocalized(plugin);
      return reply.status === 'converted'
        ? `Localized ${reply.converted ?? 0} string(s) in ${plugin}. Save the string tables, then the plugin.`
        : `Localize ${plugin}: ${reply.status ?? 'no status returned'}.`;
    });
  };

  return { edits, notice: done?.context === context ? done.text : '', stage, remove, apply, localize };
}

export type RecordStringEdits = ReturnType<typeof useRecordStringEdits>;
