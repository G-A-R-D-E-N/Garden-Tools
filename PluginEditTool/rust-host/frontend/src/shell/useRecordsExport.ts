import { useState } from 'react';
import { getBackend, getMasters, type SearchHit } from '../core/backend';
import { errorMessage } from '../core/errors';
import { exportPluginRecords, exportSelectedRecords, saveRecordExport, type RecordExportDoc } from '../panels/record/recordExport';

export function useRecordsExport({
  recPicked,
  onSetError,
}: {
  recPicked: SearchHit[];
  onSetError: (value: string) => void;
}) {
  const [exportStatus, setExportStatus] = useState('');

  const runExport = async (
    fileName: string,
    read: (onProgress: (done: number, total: number) => void) => Promise<RecordExportDoc>,
  ) => {
    if (exportStatus) return;
    setExportStatus(`Exporting ${fileName}…`);
    try {
      const doc = await read((done, total) => setExportStatus(`Exporting ${fileName}: ${done} of ${total} records`));
      saveRecordExport(fileName, doc);
    } catch (err) {
      onSetError(`Could not export ${fileName}: ${errorMessage(err) ?? String(err)}`);
    } finally {
      setExportStatus('');
    }
  };

  const exportPlugin = (plugin: string) => {
    const backend = getBackend();
    if (!backend) { onSetError('Export needs the desktop app: the plugin backend is not available.'); return; }
    void runExport(`${plugin}.records.json`, p => exportPluginRecords(backend, getMasters(), plugin, p));
  };

  const exportSelected = () => {
    const backend = getBackend();
    if (!backend) { onSetError('Export needs the desktop app: the plugin backend is not available.'); return; }
    const plugins = new Set(recPicked.map(h => h.Plugin));
    const name = plugins.size === 1 ? `${[...plugins][0]} - selected records.json` : 'selected records.json';
    void runExport(name, p => exportSelectedRecords(backend,
      recPicked.map(h => ({ plugin: h.Plugin, formKey: h.FormKey, editorId: h.EditorID, type: h.Type })), p));
  };

  return { exportStatus, exportPlugin, exportSelected };
}
