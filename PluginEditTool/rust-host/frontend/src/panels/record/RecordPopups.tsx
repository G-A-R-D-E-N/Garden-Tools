import { Lock, X } from 'lucide-react';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import type { useRecordActions } from './recordActions';
import { ConditionsEditor, RecordContextMenu, RecordPicker } from './RecordViewPanels';
import type { RecordTab, usePopups, useRecordMenu } from './useRecordViewState';

export function RecordNotice({ popups, onCopyOverride }: { popups: ReturnType<typeof usePopups>; onCopyOverride: () => void }) {
  const { notice, setNotice } = popups;
  if (!notice) return null;
  return (
    <div className="rv-notice" role="alert">
      <Lock size={12} />
      <span className="rv-notice-text">{notice.text}</span>
      {notice.kind === 'plugin' && (
        <button className="rv-notice-action" onClick={() => { setNotice(null); onCopyOverride(); }}>
          Copy as override into patch
        </button>
      )}
      <button className="rv-notice-close" aria-label="Dismiss" onClick={() => setNotice(null)}><X size={12} /></button>
    </div>
  );
}

export default function RecordPopups({ matrix, menus, popups, actions, onEdit, onShowTab, onPick, onConditionsSaved }: {
  matrix: ConflictMatrix;
  menus: ReturnType<typeof useRecordMenu>;
  popups: ReturnType<typeof usePopups>;
  actions: ReturnType<typeof useRecordActions>;
  onEdit: (row: ConflictFieldRow, col: number) => void;
  onShowTab: (tab: RecordTab) => void;
  onPick: (row: ConflictFieldRow, col: number, formKey: string) => void;
  onConditionsSaved: (message: string) => Promise<void>;
}) {
  const { menu, setMenu, elementActions } = menus;
  const { picker, setPicker, conditions, setConditions } = popups;
  return (
    <>
      {menu && (
        <RecordContextMenu menu={menu} matrix={matrix} elementActions={elementActions} actions={actions}
          onEdit={onEdit}
          onEditConditions={(plugin, path) => {
            setMenu(null);
            setConditions({ plugin, path, label: matrix.EditorID || matrix.FormKey });
          }}
          onShowTab={tab => { setMenu(null); onShowTab(tab); }} />
      )}

      {picker && (
        <RecordPicker
          title={picker.row.DisplayLabel}
          refType={picker.row.RefType}
          refTypes={picker.row.RefTypes}
          onPick={fk => { const p = picker; setPicker(null); onPick(p.row, p.col, fk); }}
          onClose={() => setPicker(null)}
        />
      )}

      {conditions && (
        <ConditionsEditor
          plugin={conditions.plugin}
          record={matrix.FormKey}
          path={conditions.path}
          label={conditions.label}
          onClose={() => setConditions(null)}
          onSaved={onConditionsSaved}
        />
      )}
    </>
  );
}
