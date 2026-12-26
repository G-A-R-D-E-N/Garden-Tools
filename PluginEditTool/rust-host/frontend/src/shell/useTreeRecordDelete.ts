import { useDialogs } from '../core/useDialogs';
import { errorMessage } from '../core/errors';
import type { RecordNode } from './ExplorerTree';

export function useTreeRecordDelete(onError: (message: string) => void, onDeleted: (formKey: string, plugin: string) => void) {
  const { confirm } = useDialogs();
  return async (path: string, node: RecordNode) => {
    const app = window.chrome?.webview?.hostObjects?.appInterop;
    const back = window.chrome?.webview?.hostObjects?.backend;
    if (!app || !back) { onError('Record bridge unavailable.'); return; }
    try {
      const formKey = await app.OpenRecord(path);
      if (!formKey) { onError(`Couldn't resolve a FormKey for ${node.Key}.`); return; }
      const plugin = path.split(/[\\/]/)[0];
      if (!await confirm({ title: 'Remove record', danger: true, confirmLabel: 'Remove',
        message: `Remove ${node.Key} (${formKey}) from ${plugin}?` })) return;
      await back.DeleteRecord(plugin, formKey);
      onDeleted(formKey, plugin);
    } catch (err) { onError(errorMessage(err) ?? String(err)); }
  };
}
