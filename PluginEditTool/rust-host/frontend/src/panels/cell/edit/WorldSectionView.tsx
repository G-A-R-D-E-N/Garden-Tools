import WorldspaceForm from './WorldspaceForm';
import RegionEditor from '../regions/RegionEditor';
import WorldHeightmapPanel from './WorldHeightmapPanel';
import { callCellMethod } from '../patch/cellPatchTarget';
import type { CellHost, WorldPropertiesResult, WorldPropertyChanges } from '../../../core/backend';
import type { ConfirmRequest } from '../../../core/useDialogs';

export default function WorldSectionView({ properties, cell, confirm, ensurePatch, appendLog, regionReload, onEdit, mutateRegion }: {
  properties: WorldPropertiesResult;
  cell?: CellHost | null;
  confirm?: (req: ConfirmRequest) => Promise<boolean>;
  ensurePatch: () => Promise<string | null>;
  appendLog: (line: string) => void;
  regionReload: number;
  onEdit: (changes: WorldPropertyChanges) => Promise<string | null>;
  mutateRegion: (label: string, act: (c: CellHost, patch: string, sessionId?: number | null) => Promise<unknown>, reloadView?: boolean) => Promise<string | null>;
}) {
  return (
    <>
      <WorldspaceForm properties={properties} onEdit={onEdit} />
      {cell?.ExportWorldHeightmap && cell.ImportWorldHeightmap && confirm && (
        <WorldHeightmapPanel
          key={properties.formKey}
          worldspace={properties.formKey}
          cell={cell}
          confirm={confirm}
          ensurePatch={ensurePatch}
          applyEdit={mutateRegion}
          appendLog={appendLog}
        />
      )}
      {typeof cell?.GetWorldRegions === 'function' && (
        <RegionEditor
          worldspace={properties.formKey}
          reloadKey={regionReload}
          load={() => cell.GetWorldRegions(properties.formKey)}
          onSet={(regionKey, changes) => mutateRegion(`set region ${Object.keys(changes).join(', ')}`,
            (c, patch, sessionId) => callCellMethod(c, 'SetRegion', [regionKey, patch, changes], sessionId))}
          onCreate={editorId => mutateRegion(`create region ${editorId}`,
            (c, patch, sessionId) => callCellMethod(c, 'CreateRegion', [properties.formKey, patch, editorId], sessionId))}
        />
      )}
    </>
  );
}
