import RecordPicker, { type PickedRecord } from '../../panels/record/RecordPicker';
import ConditionsEditor from '../../panels/record/ConditionsEditor';
import HelpDrawer from '../help/HelpDrawer';
import { SCREEN_TOPICS } from '../help/helpContent';
import { CONDITIONS_PATH } from './dialogueModel';

export type { PickedRecord };

interface PickersProps {
  pickingQuest: boolean;
  onPickQuest: (picked: PickedRecord) => void;
  onCloseQuest: () => void;
  conditions: { plugin: string; record: string } | null;
  onCloseConditions: () => void;
  onSavedConditions: () => void;
}

export function DialoguePickers({ pickingQuest, onPickQuest, onCloseQuest, conditions,
  onCloseConditions, onSavedConditions }: PickersProps) {
  return (
    <>
      {pickingQuest && (
        <RecordPicker title="Quest" refType="Quest" refTypes="QUST"
          onPick={(formKey, plugin) => onPickQuest({ formKey, plugin })} onClose={onCloseQuest} />
      )}
      {conditions && (
        <ConditionsEditor plugin={conditions.plugin} record={conditions.record} path={CONDITIONS_PATH}
          label="Reply conditions" onClose={onCloseConditions} onSaved={onSavedConditions} />
      )}
    </>
  );
}

export function DialogueHelpDrawer({ onClose }: { onClose: () => void }) {
  return <HelpDrawer topicIds={SCREEN_TOPICS.dialogue} onClose={onClose} />;
}
