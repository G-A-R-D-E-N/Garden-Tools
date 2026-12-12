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
  return (
    <div className="cell-tools">
      <BatchSection {...props} />
      <CollectionSection {...props} />
      <MarkerSection {...props} />
      <PrimitiveSection {...props} />
      <SplineSection {...props} />
      <ObjectPaletteSection {...props} />
      <WorkshopSection {...props} />
      <BlueprintImportSection {...props} />
      <CleanupSection cellHost={props.host} plugin={props.plugin} cellKey={props.cellKey} edit={props.edit} appendLog={props.appendLog} />
    </div>
  );
}
