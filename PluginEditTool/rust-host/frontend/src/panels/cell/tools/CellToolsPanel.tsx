import type { CellHost, CellPlacedReference } from '../../../core/backend';
import BatchSection, { type EditRunner } from './BatchSection';
import BlueprintImportSection from './BlueprintImportSection';
import CleanupSection from './CleanupSection';
import CollectionSection from './CollectionSection';
import MarkerSection from './MarkerSection';
import ObjectPaletteSection from './ObjectPaletteSection';
import PrimitiveSection, { SplineSection } from './PrimitiveSection';
import WorkshopSection from './WorkshopSection';
import type { CellPlacementApi } from '../viewport/CellViewport';
import { unsupportedPlacedEdit } from '../../../core/unportedMethods';
import './CellTools.css';

export interface CellToolsProps {
  host: CellHost | undefined;
  cellKey: string | undefined;
  plugin?: string;
  selected: CellPlacedReference | null;
  patchPlugin: string;
  edit: EditRunner;
  appendLog: (line: string) => void;
  placement?: { current: CellPlacementApi | null };
}

export default function CellToolsPanel(props: CellToolsProps) {
  const offered = (method: keyof CellHost) => !props.host || typeof props.host[method] === 'function';
  return (
    <div className="cell-tools">
      {offered('ApplyPlacedBatch') && <BatchSection {...props} />}
      {offered('CreateCollection') && <CollectionSection {...props} />}
      {offered('CreateAuthoredReference') && <><MarkerSection {...props} /><PrimitiveSection {...props} /></>}
      {!unsupportedPlacedEdit({ fields: {} }) && <SplineSection {...props} />}
      <ObjectPaletteSection {...props} />
      {offered('ApplyWorkshopSetup') && <WorkshopSection {...props} />}
      {offered('ImportSettlementBlueprint') && <BlueprintImportSection {...props} />}
      {offered('ApplyCellCleanup') && (
        <CleanupSection cellHost={props.host} plugin={props.plugin} cellKey={props.cellKey} edit={props.edit} appendLog={props.appendLog} />
      )}
    </div>
  );
}
