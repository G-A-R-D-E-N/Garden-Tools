import { useState } from 'react';
import { Database } from 'lucide-react';
import DataFileBrowser from './DataFileBrowser';
import {
  dataFilesAvailable, materializeDataFile, type DataFileRow, type DataFileSource, type OpenedDataFile,
} from './dataFilesClient';

export type DataFilePickerProps = {
  extensions: string[];
  kind: string;
  onOpen: (file: OpenedDataFile) => void | Promise<void>;
  onError?: (message: string) => void;
  disabled?: boolean;
  label?: string;
  defaultOpen?: boolean;
};

// Constraint: an archived pick arrives as an extracted copy, so the caller must keep its own save path away from it.
export default function DataFilePicker({ extensions, kind, onOpen, onError, disabled, label = 'From Data…', defaultOpen = false }: DataFilePickerProps) {
  const [open, setOpen] = useState(defaultOpen);
  const [busy, setBusy] = useState(false);
  if (!dataFilesAvailable()) return null;

  const pick = async (row: DataFileRow, source?: DataFileSource, overwrite?: boolean) => {
    setBusy(true);
    try {
      const file = await materializeDataFile(row.path, source, overwrite);
      setOpen(false);
      await onOpen(file);
    } catch (caught) {
      onError?.(caught instanceof Error ? caught.message : String(caught));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="dfb-picker">
      <button type="button" className="sidebar-action-btn" disabled={disabled} aria-expanded={open}
        title={`List every ${kind} in the loaded Data folder or MO2 profile`} onClick={() => setOpen(value => !value)}>
        <Database size={12} /> {label}
      </button>
      {open && <DataFileBrowser key={extensions.join(',')} extensions={extensions} kind={kind} onPick={pick} onPickSource={pick} onClose={() => setOpen(false)} disabled={busy} />}
    </div>
  );
}
