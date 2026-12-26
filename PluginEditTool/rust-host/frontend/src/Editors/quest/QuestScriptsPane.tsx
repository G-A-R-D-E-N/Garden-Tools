import { useEffect, useState } from 'react';
import { getPapyrus, type PapyrusHost } from '../../core/backend';

const LOADED_ONLY = 'Read from the loaded load order. Unsaved edits are not included.';

const readProperties = (papyrus: PapyrusHost, formKey: string) => papyrus.GetQuestProperties(formKey);
const readDialogue = (papyrus: PapyrusHost, formKey: string) => papyrus.GetQuestDialogueSummary(formKey);

function useQuestRead<T>(formKey: string, read: (papyrus: PapyrusHost, formKey: string) => Promise<T>) {
  const [state, setState] = useState<{ data: T | null; error: string }>({ data: null, error: '' });
  useEffect(() => {
    let cancelled = false;
    const load = async () => {
      const papyrus = getPapyrus();
      if (!papyrus) throw new Error('No backend bridge.');
      return read(papyrus, formKey);
    };
    load().then(
      data => { if (!cancelled) setState({ data, error: '' }); },
      e => { if (!cancelled) setState({ data: null, error: e instanceof Error ? e.message : String(e) }); });
    return () => { cancelled = true; };
  }, [formKey, read]);
  return state;
}

export function QuestPropertiesPane({ formKey, onOpenScript }: { formKey: string; onOpenScript?: (script: string) => void }) {
  const { data, error } = useQuestRead(formKey, readProperties);
  const [filter, setFilter] = useState('');
  if (error) return <p className="quest-error" role="alert">{error}</p>;
  if (!data) return <p className="quest-note">Loading script properties...</p>;
  if (data.length === 0) return <p className="quest-note">No script properties on this quest.</p>;
  const needle = filter.trim().toLowerCase();
  const rows = data.filter(row => !needle || `${row.script} ${row.name}`.toLowerCase().includes(needle));
  return (
    <div className="quest-pane">
      <p className="quest-note">{LOADED_ONLY}</p>
      <input type="text" aria-label="Filter by script or property name" placeholder="Filter by script or property name"
        value={filter} onChange={e => setFilter(e.target.value)} />
      <table className="quest-table">
        <thead><tr><th>Owner</th><th>Script</th><th>Property</th><th>Value</th></tr></thead>
        <tbody>
          {rows.map((row, at) => (
            <tr key={at}>
              <td>{row.alias >= 0 ? `${row.owner} #${row.alias}` : row.owner}</td>
              <td>
                {onOpenScript && row.script
                  ? <button type="button" className="sidebar-action-btn" title="Decompile this script"
                    onClick={() => onOpenScript(row.script)}>{row.script}</button>
                  : row.script}
              </td>
              <td>{row.name}</td>
              <td>{row.valueSummary}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

export function QuestDialoguePane({ formKey }: { formKey: string }) {
  const { data, error } = useQuestRead(formKey, readDialogue);
  if (error) return <p className="quest-error" role="alert">{error}</p>;
  if (!data) return <p className="quest-note">Loading dialogue and scenes...</p>;
  return (
    <div className="quest-pane">
      <p className="quest-note">{LOADED_ONLY}</p>
      <h4>Dialogue topics</h4>
      {data.topics.length === 0 && <p className="quest-note">No dialogue topics belong to this quest.</p>}
      <ul aria-label="Dialogue topics">
        {data.topics.map(topic => (
          <li key={topic.formKey}>{topic.editorId || topic.formKey} -- {topic.subtypeName}, {topic.infoCount} infos</li>
        ))}
      </ul>
      <h4>Scenes</h4>
      {data.scenes.length === 0 && <p className="quest-note">No scenes belong to this quest.</p>}
      <ul aria-label="Scenes">
        {data.scenes.map(scene => (
          <li key={scene.formKey}>
            {scene.editorId || scene.formKey} -- {scene.phaseCount} phases, {scene.actorCount} actors, {scene.actionCount} actions
          </li>
        ))}
      </ul>
    </div>
  );
}
