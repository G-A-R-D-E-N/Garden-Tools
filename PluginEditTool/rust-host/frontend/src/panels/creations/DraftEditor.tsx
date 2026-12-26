import { useEffect, useState } from 'react';
import { Copy, Save } from 'lucide-react';
import type { Creation, CreationsHost, DraftKindId } from '../../core/hosts/creations';
import { holdUnsaved } from '../../core/unsavedWork';
import { useTemplates, type RunHostCall } from './useCreations';

const KINDS: ReadonlyArray<{ id: DraftKindId; label: string }> = [
  { id: 'discord', label: 'Discord' },
  { id: 'reddit', label: 'Reddit' },
  { id: 'wiki', label: 'Wiki' },
];

const DISCORD_MESSAGE_LIMIT = 2000;

interface Props {
  host: CreationsHost | undefined;
  picked: Creation[];
  busy: boolean;
  run: RunHostCall;
  setError: (message: string) => void;
}

export default function DraftEditor({ host, picked, busy, run, setError }: Props) {
  const templates = useTemplates(host, setError);
  const [kind, setKind] = useState<DraftKindId>('discord');
  const [draft, setDraft] = useState('');
  const [unknown, setUnknown] = useState<string[]>([]);
  const [draftEdited, setDraftEdited] = useState(false);
  const dirty = draftEdited || KINDS.some(({ id }) => templates.dirty(id));
  useEffect(() => (dirty ? holdUnsaved('creations', 'Creation Posts edits') : undefined), [dirty]);

  const template = templates.text(kind);
  const stored = templates.stored(kind);
  const idle = !!host && !busy;

  const chooseKind = (next: DraftKindId) => {
    setKind(next);
    setDraft('');
    setDraftEdited(false);
    setUnknown([]);
  };

  const render = () => run(async () => {
    if (!host) return;
    const reply = await host.RenderDrafts(kind, template, picked);
    setDraft(reply.text);
    setDraftEdited(false);
    setUnknown(reply.unknown);
  });

  const copy = () => run(async () => {
    await navigator.clipboard.writeText(draft);
    return 'Draft copied.';
  });

  const save = () => run(async () => {
    if (!host) return;
    const path = await host.BrowseForSave(kind);
    if (!path) return;
    const saved = await host.SaveDraft(path, draft);
    setDraftEdited(false);
    return `Draft saved to ${saved.path}`;
  });

  const saveTemplate = (value: string, done: string) => run(async () => {
    await templates.save(kind, value);
    return done;
  });

  return (
    <div className="creations-drafts">
      <div className="creations-row">
        <select value={kind} onChange={e => chooseKind(e.target.value as DraftKindId)} aria-label="Draft kind" disabled={busy}>
          {KINDS.map(k => <option key={k.id} value={k.id}>{k.label}</option>)}
        </select>
        <button className="sidebar-action-btn" disabled={!idle || template.trim() === ''}
          onClick={() => saveTemplate(template, 'Template saved.')}>Save template</button>
        <button className="sidebar-action-btn" disabled={!idle || !stored}
          onClick={() => saveTemplate('', 'Template reset to the default.')}>Reset to default</button>
        <button className="papyrus-run" disabled={!idle || picked.length === 0} onClick={render}>
          Draft {picked.length} picked
        </button>
      </div>
      <textarea className="creations-text" value={template} spellCheck={false} aria-label="Template"
        onChange={e => templates.edit(kind, e.target.value)} />
      <div className="archive-meta">
        One block per picked Creation. Fields: {templates.placeholders.map(p => `{${p}}`).join(' ')}
      </div>

      {unknown.length > 0 && <div className="papyrus-warn">Not a field, left as typed: {unknown.join(' ')}</div>}
      <textarea className="creations-text creations-draft" value={draft} aria-label="Draft" readOnly={busy}
        placeholder="Pick Creations, then draft." onChange={e => { setDraft(e.target.value); setDraftEdited(true); }} />
      <div className="creations-row">
        <button className="sidebar-action-btn" disabled={!draft || busy} onClick={copy}><Copy size={13} /> Copy</button>
        <button className="sidebar-action-btn" disabled={!draft || !idle} onClick={save}><Save size={13} /> Save to file…</button>
        <span className="archive-meta">{draft.length.toLocaleString('en-US')} characters</span>
        {kind === 'discord' && draft.length > DISCORD_MESSAGE_LIMIT && (
          <span className="creations-over">Over the {DISCORD_MESSAGE_LIMIT} character Discord message limit.</span>
        )}
      </div>
    </div>
  );
}
