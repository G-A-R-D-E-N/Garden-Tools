import { useEffect, useRef, useState } from 'react';
import type { NifHost } from '../../core/backend';
import type { MeshToolsHandle } from './MeshTools';
import NifBlockList from './NifBlockList';
import NifToolSections from './NifToolSections';
import NifEditorFooter from './NifEditorFooter';
import { useNifFieldEdits } from './useNifFieldEdits';
import { saveNifEditor } from './nifEditorSave';
import type { NifTree } from './nifTree';

export type { TreeField, TreeBlock, NifTree } from './nifTree';

export default function NifEditor(
  { tree, nif, nifPath, stagedCopy = false, onSaved, onDirtyChange, appendLog }: {
    tree: NifTree;
    nif: NifHost;
    nifPath: string;
    stagedCopy?: boolean;
    onSaved: (result: string) => void;
    onDirtyChange: (dirty: boolean) => void;
    appendLog: (line: string) => void;
  }
) {
  const [saving, setSaving] = useState(false);
  const [saveError, setSaveError] = useState('');
  const [meshDirty, setMeshDirty] = useState(false);
  const [meshBusy, setMeshBusy] = useState(false);
  const meshToolsRef = useRef<MeshToolsHandle>(null);
  const fields = useNifFieldEdits(tree, saving);
  const { dirtyCount, setVal, revertAll } = fields;
  const dirty = dirtyCount > 0 || meshDirty;

  useEffect(() => {
    onDirtyChange(dirty);
    return () => onDirtyChange(false);
  }, [dirty, onDirtyChange]);

  const browseTex = async (id: number, key: string) => {
    const p = await nif.BrowseForFile('Select a DDS texture', 'DDS texture (*.dds)|*.dds|All files|*.*');
    if (p) setVal(id, key, p);
  };

  const doSave = (saveAs: boolean) => saveNifEditor({
    nif, nifPath, tree, stagedCopy, dirty, saving, setSaving, setSaveError, fields, meshToolsRef, onSaved, appendLog,
  }, saveAs);

  return (
    <div className="nif-editor">
      <div className="nif-editor-scroll">
        <fieldset className="nif-editor-fields" disabled={saving}>
          <NifBlockList tree={tree} fields={fields} onBrowseTex={browseTex} />
        </fieldset>

        <NifToolSections tree={tree} nif={nif} nifPath={nifPath} saving={saving} meshToolsRef={meshToolsRef}
          appendLog={appendLog} onSaved={onSaved} setMeshDirty={setMeshDirty} setMeshBusy={setMeshBusy} />
      </div>

      <NifEditorFooter nifPath={nifPath} stagedCopy={stagedCopy} dirty={dirty} dirtyCount={dirtyCount} meshDirty={meshDirty}
        saving={saving} meshBusy={meshBusy} saveError={saveError}
        onRevert={() => { revertAll(); meshToolsRef.current?.reset(); }} onSave={doSave} />
    </div>
  );
}
