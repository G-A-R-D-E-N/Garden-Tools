import { useCallback, useEffect, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import { getAppInterop, getArchive, type FolderFilesResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import { clearModChanges, removeModChange, type ModChangeEntry } from '../../core/modChangeLedger';
import { recordFolderFiles, recordLoadedPlugins, recordPickedFile, type LoadedPluginRow } from './exportModel';

export function useExportChanges(
  changes: readonly ModChangeEntry[],
  modName: string,
  setModName: Dispatch<SetStateAction<string>>,
  setError: (error: string) => void,
) {
  const [pluginPathMap, setPluginPathMap] = useState<Record<string, string>>({});
  const removedPluginIds = useRef(new Set<string>());

  const sync = useCallback(async () => {
    const appInterop = getAppInterop();
    if (!appInterop) return;
    try {
      const raw = await appInterop.GetPlugins();
      const parsed = JSON.parse(raw) as LoadedPluginRow[];
      if (!Array.isArray(parsed)) {
        setError('Could not read loaded plugins: unexpected reply from the plugin list.');
        return;
      }
      const { paths, firstCustomName } = recordLoadedPlugins(parsed, removedPluginIds.current);
      setPluginPathMap(paths);
      if (firstCustomName) {
        setModName(prev => (prev.trim() ? prev : firstCustomName));
      }
    } catch (e) {
      setError('Could not read loaded plugins: ' + errorText(e));
    }
  }, [setError, setModName]);

  useEffect(() => {
    let active = true;
    void Promise.resolve().then(() => {
      if (active) void sync();
    });
    return () => { active = false; };
  }, [sync]);

  const remove = (id: string) => {
    if (id.startsWith('plugin:')) removedPluginIds.current.add(id);
    removeModChange(id);
  };

  const clear = () => {
    for (const c of changes) {
      if (c.id.startsWith('plugin:')) removedPluginIds.current.add(c.id);
    }
    clearModChanges();
  };

  const addFile = async () => {
    const archive = getArchive();
    if (!archive) return;
    const picked = await archive.BrowseForFile(
      'Add file to mod export',
      'Mod files (*.esp;*.esl;*.nif;*.dds;*.bgsm;*.bgem;*.hkx;*.psc;*.pex;*.fuz;*.wav;*.xwm;*.lip)|*.esp;*.esl;*.nif;*.dds;*.bgsm;*.bgem;*.hkx;*.psc;*.pex;*.fuz;*.wav;*.xwm;*.lip|All files|*.*',
    );
    if (!picked) return;
    const suggested = recordPickedFile(picked);
    if (!modName.trim() && suggested) setModName(suggested);
  };

  const addFolder = async () => {
    const archive = getArchive();
    if (!archive || typeof archive.ListFolderFiles !== 'function') return;
    const folder = await archive.BrowseForFolder('Select mod assets folder to add');
    if (!folder) return;
    try {
      const raw = await archive.ListFolderFiles(folder, '');
      const parsed = JSON.parse(raw) as FolderFilesResult;
      if (parsed.error) {
        setError(parsed.error);
        return;
      }
      recordFolderFiles(parsed.files ?? []);
      setError('');
    } catch (e) {
      setError('Could not scan folder: ' + errorText(e));
    }
  };

  return { pluginPathMap, sync, remove, clear, addFile, addFolder };
}

export type ExportChanges = ReturnType<typeof useExportChanges>;
