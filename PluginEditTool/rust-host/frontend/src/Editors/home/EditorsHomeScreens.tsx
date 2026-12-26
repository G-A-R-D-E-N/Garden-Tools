import QuestEditor from '../QuestEditor';
import DialogueEditor from '../DialogueEditor';
import SceneEditor from '../SceneEditor';
import StoryManagerEditor from '../StoryManagerEditor';
import EnvironmentEditor from '../EnvironmentEditor';
import RaceEditor from '../RaceEditor';
import SoundEditor from '../SoundEditor';
import PackageEditor from '../PackageEditor';
import MessageEditor from '../MessageEditor';
import AnimationsEditor from '../AnimationsEditor';
import FurnitureEditor from '../FurnitureEditor';
import MaterialSwapEditor from '../MaterialSwapEditor';
import LocationEditor from '../LocationEditor';
import ObjectsEditor from '../ObjectsEditor';
import NewQuestWizard from '../wizard/NewQuestWizard';
import type { PickedRecord } from '../../panels/record/RecordPicker';
import type { EditorKind } from './EditorsHomeCards';

interface ScreensProps {
  screen: EditorKind | null;
  createdQuest: PickedRecord | null;
  onBack: () => void;
  onCreated: (quest: PickedRecord) => void;
  envLoads: number;
}

export default function EditorsHomeScreens({ screen, createdQuest, onBack, onCreated, envLoads }: ScreensProps) {
  return (
    <>
      {screen === 'wizard' && (
        <NewQuestWizard onBack={onBack} onCreated={onCreated} />
      )}
      {screen === 'quest' && <QuestEditor onBack={onBack} initialQuest={createdQuest} envLoads={envLoads} />}
      {screen === 'dialogue' && <DialogueEditor onBack={onBack} />}
      {screen === 'scene' && <SceneEditor onBack={onBack} />}
      {screen === 'story' && <StoryManagerEditor onBack={onBack} />}
      {screen === 'environment' && <EnvironmentEditor onBack={onBack} />}
      {screen === 'race' && <RaceEditor onBack={onBack} />}
      {screen === 'sound' && <SoundEditor onBack={onBack} />}
      {screen === 'package' && <PackageEditor onBack={onBack} />}
      {screen === 'text' && <MessageEditor onBack={onBack} />}
      {screen === 'animation' && <AnimationsEditor onBack={onBack} />}
      {screen === 'furniture' && <FurnitureEditor onBack={onBack} />}
      {screen === 'material' && <MaterialSwapEditor onBack={onBack} />}
      {screen === 'location' && <LocationEditor onBack={onBack} />}
      {screen === 'objects' && <ObjectsEditor onBack={onBack} />}
    </>
  );
}
