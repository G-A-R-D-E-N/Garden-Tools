import type { CellEditChanges, CellPairedEdit } from '../../../core/backend';

export interface ReferenceEditProps {
  patchChosen: boolean;
  onEdit: (changes: CellEditChanges, also?: CellPairedEdit[]) => Promise<boolean>;
  onChoosePatch?: () => void;
  blocked?: boolean;
}
