import type { DialogApi } from '../../core/useDialogs';
import type { RecordExtraContext } from './recordExtraActions';

export interface RecordActionContext extends RecordExtraContext {
  editablePlugins: string[];
  onPluginsChanged?: () => void;
  onStructureChanged?: (formKey: string) => void;
  onOpenRecord?: (formKey: string, plugin: string) => void;
  askConfirm: DialogApi['confirm'];
  askPrompt: DialogApi['prompt'];
  askForTarget: DialogApi['pickPlugin'];
  showCompare: DialogApi['compare'];
  showMerge: DialogApi['mergePlugins'];
  showCheckErrors: DialogApi['checkErrors'];
}
