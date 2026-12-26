import { Plus, Trash2 } from 'lucide-react';
import type { FomodHost, FomodPlugin } from '../../core/hosts/fomod';
import { DependencyEditor, FileList, ImagePreview, PathField, SelectField, TextField } from './FomodParts';
import { PLUGIN_TYPES, emptyDependency, removeAt, replaceAt } from './fomodModel';

type SetPlugin = (fn: (plugin: FomodPlugin) => FomodPlugin) => void;

function OptionType({ descriptor, set }: { descriptor: FomodPlugin['typeDescriptor']; set: SetPlugin }) {
  const setDescriptor = (patch: Partial<typeof descriptor>) => set(p => ({ ...p, typeDescriptor: { ...p.typeDescriptor, ...patch } }));
  return (
    <fieldset className="fomod-group">
      <legend>Option type</legend>
      <label className="fomod-check">
        <input type="checkbox" checked={descriptor.dynamic} onChange={event => setDescriptor({ dynamic: event.target.checked })} />
        Type depends on conditions
      </label>
      {descriptor.dynamic ? (
        <>
          <SelectField label="Default type" value={descriptor.defaultType} options={PLUGIN_TYPES} onChange={defaultType => setDescriptor({ defaultType })} />
          {descriptor.patterns.map((pattern, i) => (
            <div className="fomod-pattern" key={i}>
              <DependencyEditor label={`Pattern ${i + 1} when`} value={pattern.when}
                onChange={when => setDescriptor({ patterns: replaceAt(descriptor.patterns, i, { ...pattern, when }) })} />
              <SelectField label={`Pattern ${i + 1} type`} value={pattern.type} options={PLUGIN_TYPES}
                onChange={type => setDescriptor({ patterns: replaceAt(descriptor.patterns, i, { ...pattern, type }) })} />
              <button type="button" aria-label={`Remove pattern ${i + 1}`}
                onClick={() => setDescriptor({ patterns: removeAt(descriptor.patterns, i) })}><Trash2 size={14} /></button>
            </div>
          ))}
          <button type="button" onClick={() => setDescriptor({ patterns: [...descriptor.patterns, { when: emptyDependency(), type: 'Recommended' }] })}>
            <Plus size={14} /> Add pattern
          </button>
        </>
      ) : (
        <SelectField label="Type" value={descriptor.type} options={PLUGIN_TYPES} onChange={type => setDescriptor({ type })} />
      )}
    </fieldset>
  );
}

function OptionFlags({ flags, set }: { flags: FomodPlugin['flags']; set: SetPlugin }) {
  return (
    <fieldset className="fomod-group">
      <legend>Flags set when chosen</legend>
      {flags.map((flag, i) => (
        <div className="fomod-file-row" key={i}>
          <input aria-label={`Flag name ${i + 1}`} value={flag.name} placeholder="flag name"
            onChange={event => set(p => ({ ...p, flags: replaceAt(p.flags, i, { ...flag, name: event.target.value }) }))} />
          <input aria-label={`Flag value ${i + 1}`} value={flag.value} placeholder="value"
            onChange={event => set(p => ({ ...p, flags: replaceAt(p.flags, i, { ...flag, value: event.target.value }) }))} />
          <button type="button" aria-label={`Remove flag ${i + 1}`} onClick={() => set(p => ({ ...p, flags: removeAt(p.flags, i) }))}><Trash2 size={14} /></button>
        </div>
      ))}
      <button type="button" onClick={() => set(p => ({ ...p, flags: [...p.flags, { name: '', value: '1' }] }))}><Plus size={14} /> Add flag</button>
    </fieldset>
  );
}

export default function FomodOptionForm({ plugin, set, host, folder }: {
  plugin: FomodPlugin;
  set: SetPlugin;
  host: FomodHost;
  folder: string;
}) {
  return (
    <div className="fomod-form">
      <h3>Option</h3>
      <TextField label="Option name" value={plugin.name} onChange={name => set(p => ({ ...p, name }))} />
      <TextField label="Option description" multiline value={plugin.description} onChange={description => set(p => ({ ...p, description }))} />
      <PathField label="Option image" value={plugin.image} host={host} folder={folder} kind="image" onChange={image => set(p => ({ ...p, image }))} />
      <ImagePreview host={host} folder={folder} path={plugin.image} />
      <OptionType descriptor={plugin.typeDescriptor} set={set} />
      <OptionFlags flags={plugin.flags} set={set} />
      <FileList label="Option files" files={plugin.files} host={host} folder={folder} onChange={files => set(p => ({ ...p, files }))} />
    </div>
  );
}
