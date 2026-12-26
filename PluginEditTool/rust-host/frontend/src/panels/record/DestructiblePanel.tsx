import { useState } from 'react';
import './DestructiblePanel.css';
import { destructibleActions } from './destructibleActions';
import { CreateRecordBar, DestructibleHead, DestructibleMessages, DestructibleOpenBars } from './DestructibleBars';
import { DestructibleHeader, DestructibleResistances, DestructibleStages } from './DestructibleGroup';
import { useDestructibleGroup } from './useDestructibleGroup';

export interface DestructiblePanelProps {
  onClose?: () => void;
  embedded?: boolean;
  pluginName?: string;
  initialFormId?: string;
  onChanged?: () => void;
}

export default function DestructiblePanel({
  onClose,
  embedded = false,
  pluginName,
  initialFormId,
  onChanged,
}: DestructiblePanelProps) {
  const [path, setPath] = useState(pluginName ?? '');
  const [formId, setFormId] = useState(initialFormId ?? '000800');
  const activePath = embedded && pluginName ? pluginName : path;
  const activeFormId = embedded && initialFormId ? initialFormId : formId;
  const [member, setMember] = useState('DSTA');
  const { group, dirty, opened, error, busy, draft, send, create } =
    useDestructibleGroup(embedded, pluginName, initialFormId);

  const present = group?.status === 'Present';
  const resistances = group?.resistances ?? [];
  const actions = destructibleActions({ send, activePath, activeFormId, group, draft, member, onChanged });

  const content = (
    <div className={embedded ? 'dest-panel dest-panel--embedded' : 'dest-panel'} onClick={e => e.stopPropagation()}>
      <DestructibleHead embedded={embedded} opened={opened} dirty={dirty} activeFormId={activeFormId} onClose={onClose} />

      <DestructibleOpenBars embedded={embedded} fields={{ path, setPath, formId, setFormId }}
        status={{ busy, opened, dirty }} actions={actions} />

      {!embedded && (
        <CreateRecordBar disabled={busy || !opened}
          onCreate={(signature, editorId) => create(signature, editorId, setFormId)} />
      )}

      <DestructibleMessages error={error} refused={present ? null : group} />

      {present && group?.header && (
        <DestructibleHeader header={group.header} draft={draft} busy={busy} onApply={actions.applyHeader} />
      )}

      {present && resistances.length > 0 && (
        <DestructibleResistances resistances={resistances} draft={draft} busy={busy} onApply={actions.applyResistance} />
      )}

      {present && (
        <DestructibleStages stages={group?.stages ?? []} draft={draft} busy={busy}
          pick={{ member, setMember }} actions={actions} />
      )}
    </div>
  );

  return embedded ? content : <div className="papyrus-overlay" onClick={onClose}>{content}</div>;
}
