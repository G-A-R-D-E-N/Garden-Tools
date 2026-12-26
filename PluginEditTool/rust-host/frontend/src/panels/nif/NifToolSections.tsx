import { useMemo, type RefObject } from 'react';
import type { NifHost } from '../../core/backend';
import MeshTools, { type MeshToolsHandle } from './MeshTools';
import NifKeyTools from './NifKeyTools';
import NifPoseTools from './NifPoseTools';
import { isKeyBlockType } from './keyToolsClient';
import NifSkinTools, { NifWeightTools } from './NifSkinTools';
import type { NifTree } from './nifTree';

export default function NifToolSections({ tree, nif, nifPath, saving, meshToolsRef, appendLog, onSaved, setMeshDirty, setMeshBusy }: {
  tree: NifTree;
  nif: NifHost;
  nifPath: string;
  saving: boolean;
  meshToolsRef: RefObject<MeshToolsHandle | null>;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  setMeshDirty: (dirty: boolean) => void;
  setMeshBusy: (busy: boolean) => void;
}) {
  const shapes = useMemo(
    () => tree.blocks.filter(b => b.group === 'Shapes').map(b => ({ id: b.id, name: b.name })),
    [tree],
  );
  const skins = useMemo(
    () => tree.blocks.filter(b => b.type === 'BSSkin::Instance' || b.type === 'BSDismemberSkinInstance')
      .map(b => ({ id: b.id, type: b.type, name: b.name })),
    [tree],
  );
  const keyBlocks = useMemo(
    () => tree.blocks.filter(b => isKeyBlockType(b.type)).map(b => ({ id: b.id, type: b.type, name: b.name })),
    [tree],
  );

  return (
    <>
      <details className="nif-tool-section" open>
        <summary>Mesh operations</summary>
        <MeshTools
          ref={meshToolsRef}
          host={nif}
          nifPath={nifPath}
          expectedSource={tree.source ?? ''}
          shapes={shapes}
          appendLog={appendLog}
          onDirtyChange={setMeshDirty}
          onBusyChange={setMeshBusy}
        />
      </details>

      <details className="nif-tool-section" open>
        <summary>Skin &amp; influences</summary>
        <NifSkinTools
          key={nifPath}
          nif={nif}
          nifPath={nifPath}
          shapes={shapes}
          disabled={saving}
          expectedSource={tree.source ?? ''}
          appendLog={appendLog}
          onSaved={onSaved}
          onBusyChange={setMeshBusy}
        />
      </details>

      <details className="nif-tool-section" open>
        <summary>Weight painting &amp; sliders</summary>
        <NifWeightTools
          key={nifPath}
          nif={nif}
          nifPath={nifPath}
          shapes={shapes}
          disabled={saving}
          expectedSource={tree.source ?? ''}
          appendLog={appendLog}
          onSaved={onSaved}
          onBusyChange={setMeshBusy}
        />
      </details>

      {skins.length > 0 && (
        <details className="nif-tool-section" open>
          <summary>Pose library</summary>
          <NifPoseTools
            key={nifPath}
            nif={nif}
            nifPath={nifPath}
            skins={skins}
            disabled={saving}
            expectedSource={tree.source ?? ''}
            appendLog={appendLog}
            onSaved={onSaved}
            onBusyChange={setMeshBusy}
          />
        </details>
      )}

      {keyBlocks.length > 0 && (
        <details className="nif-tool-section" open>
          <summary>Animation keys</summary>
          <NifKeyTools
            key={nifPath}
            nif={nif}
            nifPath={nifPath}
            blocks={keyBlocks}
            disabled={saving}
            expectedSource={tree.source ?? ''}
            appendLog={appendLog}
            onSaved={onSaved}
            onBusyChange={setMeshBusy}
          />
        </details>
      )}
    </>
  );
}
