import { useState } from 'react';
import { getMaterial, type MaterialField } from '../../core/backend';
import { baseName } from './nifPanelText';

export function useNifMaterial({ matPath, confirmDiscard, setBusy, appendLog }: {
  matPath: string;
  confirmDiscard: (dirty: boolean, message: string) => Promise<boolean>;
  setBusy: (busy: boolean) => void;
  appendLog: (line: string) => void;
}) {
  const [matFields, setMatFields] = useState<MaterialField[] | null>(null);
  const [matLoadedPath, setMatLoadedPath] = useState('');
  const [matDirty, setMatDirty] = useState(false);
  const [matFileName, setMatFileName] = useState('');
  const [matError, setMatError] = useState('');

  const loadMaterial = async (path?: string) => {
    const p = (path ?? matPath).trim();
    const m = getMaterial();
    if (!m || !p) return;
    if (!await confirmDiscard(matDirty && p !== matLoadedPath, `Loading ${baseName(p)} replaces the open material and discards its unsaved edits.`)) return;
    setBusy(true); setMatError('');
    try {
      const raw = await m.Inspect(p);
      const parsed = JSON.parse(raw) as { fileName?: string; version?: number; format?: string; fields?: MaterialField[]; error?: string };
      if (parsed.error) throw new Error(parsed.error);
      if (!parsed.fields) throw new Error('no fields');
      setMatFields(parsed.fields);
      setMatLoadedPath(p);
      setMatFileName(parsed.fileName ? `${parsed.fileName} (${parsed.format ?? 'BGSM'} v${parsed.version})` : '');
      appendLog(`• loaded material ${baseName(p)}`);
    } catch (e) {
      setMatFields(null);
      setMatError('Could not load material: ' + (e instanceof Error ? e.message : String(e)));
    } finally { setBusy(false); }
  };

  return { matFields, matLoadedPath, matDirty, setMatDirty, matFileName, matError, loadMaterial };
}
