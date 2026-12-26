import { useState } from 'react';
import { ChevronLeft } from 'lucide-react';
import { getBackend } from '../core/backend';
import HelpTip from './help/HelpTip';
import { useUndoStack } from './useUndoStack';
import { useWritableTarget } from './useWritableTarget';
import { useDialogueActions } from './dialogue/dialogueModel';
import { DialogueChat, DialogueDetails, DialogueScripts } from './dialogue/DialoguePanes';
import { DialogueHelpDrawer, DialoguePickers, type PickedRecord } from './dialogue/DialogueOverlays';
import DialogueWorkspace from './dialogue/DialogueWorkspace';
import { useDialogueQuest, useReplyConditions } from './dialogue/useDialogueQuest';
import { useDialogueView } from './dialogue/useDialogueView';
import './dialogue/DialogueScreen.css';
import { TOPIC_PAGE_SIZE } from './DialogueTree';

export { TOPIC_PAGE_SIZE };
export { DialogueChat, DialogueDetails, DialogueScripts };

export default function DialogueEditor({ onBack }: { onBack: () => void }) {
  const backend = getBackend();
  const [helpOpen, setHelpOpen] = useState(false);
  const [pickingQuest, setPickingQuest] = useState(false);
  const data = useDialogueQuest(backend);
  const { quest, loadedQuest, dialogue, loading, error } = data;
  const view = useDialogueView();
  const { push, reset, onKeyDown, scopeRef } = useUndoStack();
  const conditions = useReplyConditions(backend, data, push);
  const { conditionsFor, closeConditions } = conditions;
  const { readOnly } = useWritableTarget(quest?.plugin ?? '');

  const pickQuest = async (picked: PickedRecord) => {
    setPickingQuest(false);
    reset();
    closeConditions();
    view.clear();
    await data.load(picked);
  };

  const actions = useDialogueActions(backend, loadedQuest === quest ? quest?.plugin : undefined,
    loadedQuest === quest ? quest?.formKey : undefined, data.write, push);

  return (
    <section ref={scopeRef} tabIndex={-1} className="editor-screen" aria-labelledby="dialogue-editor-title"
      onKeyDown={readOnly ? undefined : onKeyDown}>
      <div className="editor-screen-body dlg-body">
        <header className="editor-screen-header">
          <button type="button" className="sidebar-action-btn" onClick={onBack}><ChevronLeft size={14} /> Back</button>
          <h3 id="dialogue-editor-title">Dialogue</h3>
          <button type="button" className="sidebar-action-btn" aria-expanded={helpOpen}
            onClick={() => setHelpOpen(open => !open)}>Help</button>
        </header>
        <p className="editor-purpose">
          Dialogue is what characters say. Pick a quest, then a topic, to see the conversation and edit each NPC line.
        </p>
        <div className="dlg-row">
          <span>Quest: {quest?.formKey ?? 'none picked yet'}</span>
          <HelpTip topicId="dialogue-quest" />
          <button type="button" onClick={() => setPickingQuest(true)}>{quest ? 'Change quest' : 'Pick a quest'}</button>
        </div>
        {error && (
          <div role="alert" className="dlg-problem">
            <p>{error.text}</p>
            {error.details && <details><summary>Details</summary><code>{error.details}</code></details>}
          </div>
        )}
        {!backend && <div className="editor-empty">The backend is not connected, so dialogue cannot be read.</div>}
        {backend && !quest && (
          <div className="editor-empty">Pick a quest to see its dialogue. Each quest owns its own branches, topics and replies.</div>
        )}
        {quest && loading && <div className="editor-empty">Reading the quest's dialogue.</div>}
        {quest && dialogue && actions && (
          <DialogueWorkspace quest={quest} dialogue={dialogue} labels={data.labels} actions={actions} view={view}
            onEditConditions={target => void conditions.openConditions(target)}
            onImported={() => void data.refresh(quest)} />
        )}
        <DialoguePickers
          pickingQuest={pickingQuest}
          onPickQuest={picked => void pickQuest(picked)}
          onCloseQuest={() => setPickingQuest(false)}
          conditions={conditionsFor && quest
            ? { sessionId: conditionsFor.sessionId, plugin: quest.plugin, record: conditionsFor.info.formKey }
            : null}
          onCloseConditions={sessionId => closeConditions(sessionId)}
          onSavedConditions={sessionId => void conditions.conditionsSaved(sessionId)}
        />
      </div>
      {helpOpen && <DialogueHelpDrawer onClose={() => setHelpOpen(false)} />}
    </section>
  );
}
