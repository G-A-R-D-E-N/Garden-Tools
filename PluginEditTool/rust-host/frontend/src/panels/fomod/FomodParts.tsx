import { useEffect, useState } from 'react';
import { FolderOpen, Folder, File as FileIcon, Plus, Trash2, X } from 'lucide-react';
import type {
  FomodDependency, FomodDependencyKind, FomodDirectoryEntry, FomodFileItem, FomodHost,
} from '../../core/hosts/fomod';
import { emptyDependency, emptyFile, removeAt, replaceAt } from './fomodModel';
import { errorText } from '../../core/errors';

const IMAGE_EXTENSION = /\.(png|jpe?g|gif|bmp)$/i;

export type PickKind = 'file' | 'folder' | 'image';

export function FilePicker({ host, folder, kind, onPick, onClose }: {
  host: FomodHost;
  folder: string;
  kind: PickKind;
  onPick: (relative: string) => void;
  onClose: () => void;
}) {
  const [dir, setDir] = useState('');
  const [entries, setEntries] = useState<FomodDirectoryEntry[]>([]);
  const [truncated, setTruncated] = useState(false);
  const [error, setError] = useState('');

  useEffect(() => {
    let live = true;
    host.ListDirectory(folder, dir)
      .then(listing => {
        if (!live) return;
        setEntries(listing.entries);
        setTruncated(listing.truncated);
        setError('');
      })
      .catch(err => { if (live) setError(errorText(err)); });
    return () => { live = false; };
  }, [host, folder, dir]);

  const join = (name: string) => (dir ? `${dir}\\${name}` : name);
  const up = () => setDir(dir.includes('\\') ? dir.slice(0, dir.lastIndexOf('\\')) : '');
  const shown = entries.filter(entry => entry.isDirectory || (kind === 'image' ? IMAGE_EXTENSION.test(entry.name) : kind === 'file'));

  return (
    <div className="fomod-picker" role="dialog" aria-label="Pick from the mod folder">
      <div className="fomod-picker-head">
        <span className="fomod-picker-path">{dir ? `\\${dir}` : '\\'}</span>
        <button type="button" onClick={up} disabled={!dir}>Up</button>
        {kind === 'folder' && <button type="button" onClick={() => onPick(dir)} disabled={!dir}>Use this folder</button>}
        <button type="button" aria-label="Close picker" onClick={onClose}><X size={14} /></button>
      </div>
      {error && <div className="fomod-error">{error}</div>}
      <ul className="fomod-picker-list">
        {shown.map(entry => (
          <li key={entry.name}>
            <button type="button" onClick={() => (entry.isDirectory ? setDir(join(entry.name)) : onPick(join(entry.name)))}>
              {entry.isDirectory ? <Folder size={14} /> : <FileIcon size={14} />} {entry.name}
            </button>
          </li>
        ))}
        {shown.length === 0 && !error && <li className="fomod-muted">Nothing to pick here.</li>}
      </ul>
      {truncated && <div className="fomod-muted">The list was cut off at 2000 entries.</div>}
    </div>
  );
}

export function PathField({ label, value, onChange, host, folder, kind, placeholder }: {
  label: string;
  value: string;
  onChange: (value: string) => void;
  host: FomodHost;
  folder: string;
  kind: PickKind;
  placeholder?: string;
}) {
  const [picking, setPicking] = useState(false);
  return (
    <div className="fomod-field">
      <span className="fomod-field-label">{label}</span>
      <input aria-label={label} value={value} placeholder={placeholder} onChange={event => onChange(event.target.value)} />
      <button type="button" aria-label={`Browse for ${label}`} disabled={!folder} onClick={() => setPicking(true)}>
        <FolderOpen size={14} />
      </button>
      {picking && (
        <FilePicker host={host} folder={folder} kind={kind}
          onPick={relative => { onChange(relative); setPicking(false); }} onClose={() => setPicking(false)} />
      )}
    </div>
  );
}

export function ImagePreview({ host, folder, path }: { host: FomodHost; folder: string; path: string }) {
  const [uri, setUri] = useState('');
  const [error, setError] = useState('');

  useEffect(() => {
    let live = true;
    if (!folder || !path || !IMAGE_EXTENSION.test(path)) {
      setUri('');
      setError('');
      return undefined;
    }
    host.ReadImage(folder, path)
      .then(image => { if (live) { setUri(image.dataUri); setError(''); } })
      .catch(err => { if (live) { setUri(''); setError(errorText(err)); } });
    return () => { live = false; };
  }, [host, folder, path]);

  if (error) return <div className="fomod-error">{error}</div>;
  return uri ? <img className="fomod-image" src={uri} alt={`Preview of ${path}`} /> : null;
}

export function FileList({ label, files, onChange, host, folder }: {
  label: string;
  files: FomodFileItem[];
  onChange: (files: FomodFileItem[]) => void;
  host: FomodHost;
  folder: string;
}) {
  const edit = (index: number, patch: Partial<FomodFileItem>) =>
    onChange(replaceAt(files, index, { ...files[index], ...patch }));
  return (
    <fieldset className="fomod-group">
      <legend>{label}</legend>
      {files.map((file, index) => (
        <div className="fomod-file-row" key={index}>
          <label className="fomod-check">
            <input type="checkbox" checked={file.folder} onChange={event => edit(index, { folder: event.target.checked })} />
            Folder
          </label>
          <PathField label={`${label} source ${index + 1}`} value={file.source} host={host} folder={folder}
            kind={file.folder ? 'folder' : 'file'} onChange={source => edit(index, { source })} />
          <input aria-label={`${label} destination ${index + 1}`} value={file.destination} placeholder="Same as source"
            onChange={event => edit(index, { destination: event.target.value, hasDestination: event.target.value !== '' })} />
          <input aria-label={`${label} priority ${index + 1}`} className="fomod-priority" type="number" value={file.priority}
            onChange={event => edit(index, { priority: Number(event.target.value) || 0 })} />
          <button type="button" aria-label={`Remove ${label} ${index + 1}`} onClick={() => onChange(removeAt(files, index))}>
            <Trash2 size={14} />
          </button>
        </div>
      ))}
      <button type="button" onClick={() => onChange([...files, emptyFile()])}><Plus size={14} /> Add file or folder</button>
    </fieldset>
  );
}

const KINDS: FomodDependencyKind[] = ['flag', 'file', 'game', 'fomm', 'group'];
const KIND_LABELS: Record<FomodDependencyKind, string> = {
  flag: 'Flag is', file: 'Plugin is', game: 'Game version', fomm: 'Mod manager version', group: 'Group of conditions',
};

export function DependencyEditor({ label, value, onChange }: {
  label: string;
  value: FomodDependency;
  onChange: (value: FomodDependency) => void;
}) {
  const set = (patch: Partial<FomodDependency>) => onChange({ ...value, ...patch });
  return (
    <div className="fomod-dependency">
      <select aria-label={`${label} kind`} value={value.kind}
        onChange={event => onChange(emptyDependency(event.target.value as FomodDependencyKind))}>
        {KINDS.map(kind => <option key={kind} value={kind}>{KIND_LABELS[kind]}</option>)}
      </select>
      {(value.kind === 'flag' || value.kind === 'file') && (
        <input aria-label={`${label} name`} value={value.name}
          placeholder={value.kind === 'file' ? 'Plugin.esp' : 'flag name'} onChange={event => set({ name: event.target.value })} />
      )}
      {value.kind === 'file' ? (
        <select aria-label={`${label} state`} value={value.value} onChange={event => set({ value: event.target.value })}>
          <option>Active</option>
          <option>Inactive</option>
          <option>Missing</option>
        </select>
      ) : value.kind !== 'group' && (
        <input aria-label={`${label} value`} value={value.value}
          placeholder={value.kind === 'flag' ? 'value' : 'version'} onChange={event => set({ value: event.target.value })} />
      )}
      {value.kind === 'group' && (
        <div className="fomod-dependency-children">
          <select aria-label={`${label} operator`} value={value.op} onChange={event => set({ op: event.target.value })}>
            <option value="And">All of</option>
            <option value="Or">Any of</option>
          </select>
          {value.children.map((child, index) => (
            <div className="fomod-dependency-child" key={index}>
              <DependencyEditor label={`${label} ${index + 1}`} value={child}
                onChange={next => set({ children: replaceAt(value.children, index, next) })} />
              <button type="button" aria-label={`Remove ${label} ${index + 1}`}
                onClick={() => set({ children: removeAt(value.children, index) })}><Trash2 size={14} /></button>
            </div>
          ))}
          <button type="button" onClick={() => set({ children: [...value.children, emptyDependency()] })}>
            <Plus size={14} /> Add condition
          </button>
        </div>
      )}
    </div>
  );
}

export function TextField({ label, value, onChange, multiline }: {
  label: string;
  value: string;
  onChange: (value: string) => void;
  multiline?: boolean;
}) {
  return (
    <label className="fomod-field">
      <span className="fomod-field-label">{label}</span>
      {multiline
        ? <textarea aria-label={label} value={value} rows={4} onChange={event => onChange(event.target.value)} />
        : <input aria-label={label} value={value} onChange={event => onChange(event.target.value)} />}
    </label>
  );
}

export function SelectField({ label, value, options, onChange }: {
  label: string;
  value: string;
  options: readonly string[];
  onChange: (value: string) => void;
}) {
  const all = options.includes(value) ? options : [value, ...options];
  return (
    <label className="fomod-field">
      <span className="fomod-field-label">{label}</span>
      <select aria-label={label} value={value} onChange={event => onChange(event.target.value)}>
        {all.map(option => <option key={option} value={option}>{option || '(not set)'}</option>)}
      </select>
    </label>
  );
}
