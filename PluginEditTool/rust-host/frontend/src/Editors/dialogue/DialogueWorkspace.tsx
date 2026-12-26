import WritableScope from '../WritableScope';
import { EditorTabPanel, EditorTabs, type EditorTab } from '../EditorTabs';
import { DialogueTree } from '../DialogueTree';
import { topicTitle, type DialogueActions, type DialogueData, type DialogueInfo } from './dialogueModel';
import DialogueExportPanel from './DialogueExportPanel';
import { DialogueChat, DialogueDetails, DialogueScripts } from './DialoguePanes';
import type { PickedRecord } from './DialogueOverlays';
import type { DialogueTab, useDialogueView } from './useDialogueView';

export default function DialogueWorkspace({ quest, dialogue, labels, actions, view, onEditConditions, onImported }: {
  quest: PickedRecord;
  dialogue: DialogueData;
  labels: Record<string, string>;
  actions: DialogueActions;
  view: ReturnType<typeof useDialogueView>;
  onEditConditions: (info: DialogueInfo) => void;
  onImported: () => void;
}) {
  const { topicKey, setTopicKey, line, setLine, tab, setTab, openTab } = view;
  const topic = dialogue.topics.find(t => t.formKey === topicKey) ?? null;
  const info = topic && line ? (topic.infos.find(i => i.formKey === line.info) ?? null) : null;
  const branch = topic ? dialogue.branches.find(b => b.formKey === topic.branch) : undefined;
  const replyNumber = topic && info ? topic.infos.indexOf(info) + 1 : 0;
  const crumbs = [
    quest.formKey,
    ...(topic ? [branch ? (branch.editorId || branch.formKey) : 'No branch', topicTitle(topic)] : []),
    ...(replyNumber > 0 ? [`Reply ${replyNumber}`] : []),
  ];
  const tabs: EditorTab[] = [
    { id: 'conversation', label: 'Conversation', count: topic ? topic.infos.length : undefined },
    { id: 'topics', label: 'Topics', count: dialogue.topics.length },
    { id: 'details', label: 'Details' },
    { id: 'scripts', label: 'Conditions & scripts' },
    { id: 'export', label: 'Export & voice' },
  ];

  return (
    <WritableScope plugin={quest.plugin} formKey={quest.formKey} showCopy={false}>
      <div className="dlg-workspace">
        <nav className="dlg-crumbs" aria-label="Location">{crumbs.join(' › ')}</nav>
        <EditorTabs tabs={tabs} active={tab} onChange={id => setTab(id as DialogueTab)}
          ariaLabel="Dialogue sections" idPrefix="dlg" />
        <div className="dlg-tab-scroll">
          <EditorTabPanel id="conversation" idPrefix="dlg" active={tab === 'conversation'}>
            <DialogueChat topic={topic} line={line} labels={labels} actions={actions}
              onSelectLine={ref => { setLine(ref); openTab('details'); }} />
          </EditorTabPanel>
          <EditorTabPanel id="topics" idPrefix="dlg" active={tab === 'topics'}>
            <DialogueTree dialogue={dialogue} active={tab === 'topics'} selectedTopic={topicKey} actions={actions}
              onSelectTopic={key => { setTopicKey(key); setLine(null); openTab('conversation'); }}
              onCreateTopic={key => { setTopicKey(key); setLine(null); }} />
          </EditorTabPanel>
          <EditorTabPanel id="details" idPrefix="dlg" active={tab === 'details'}>
            <DialogueDetails info={info} index={line?.index ?? 0} labels={labels} actions={actions}
              active={tab === 'details'} plugin={quest.plugin} />
          </EditorTabPanel>
          <EditorTabPanel id="scripts" idPrefix="dlg" active={tab === 'scripts'}>
            <DialogueScripts info={info} actions={actions} onEditConditions={onEditConditions} />
          </EditorTabPanel>
          <EditorTabPanel id="export" idPrefix="dlg" active={tab === 'export'}>
            <DialogueExportPanel plugin={quest.plugin} questFormKey={quest.formKey} onImported={onImported} />
          </EditorTabPanel>
        </div>
      </div>
    </WritableScope>
  );
}
