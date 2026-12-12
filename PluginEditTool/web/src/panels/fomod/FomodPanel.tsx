import { useState } from 'react';
import { ArrowDown, ArrowUp, FolderOpen, Package, Plus, Trash2 } from 'lucide-react';
import { getFomod } from '../../core/backend';
import type {
  FomodDocument, FomodFinding, FomodGroup, FomodInfo, FomodModuleConfig, FomodPlugin, FomodStep,
} from '../../core/hosts/fomod';
import { DependencyEditor, FileList, ImagePreview, PathField } from './FomodParts';
import InstallerPreviewView from './InstallerPreviewView';
import {
  GROUP_TYPES, ORDERS, PLUGIN_TYPES, type Sel, emptyConditionalInstall, emptyDependency, emptyGroup, emptyPlugin,
  emptyStep, moveItem, removeAt, replaceAt, selectionFromPath, withDefaults,
} from './fomodModel';
import { errorText } from '../../core/errors';
import './FomodPanel.css';

const sameSel = (a: Sel, b: Sel) => JSON.stringify(a) === JSON.stringify(b);

function TextField({ label, value, onChange, multiline }: {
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

function SelectField({ label, value, options, onChange }: {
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

export default function FomodPanel({ onClose }: { onClose: () => void }) {
  const host = getFomod();
  const [folder, setFolder] = useState('');
  const [folderInput, setFolderInput] = useState(() => localStorage.getItem('fomod.folder') ?? '');
  const [readErrors, setReadErrors] = useState<string[]>([]);
  const [doc, setDoc] = useState<FomodDocument | null>(null);
  const [savedDoc, setSavedDoc] = useState<FomodDocument | null>(null);
  const [sel, setSel] = useState<Sel>({ kind: 'info' });
  const [findings, setFindings] = useState<FomodFinding[]>([]);
  const [notes, setNotes] = useState<string[]>([]);
  const [status, setStatus] = useState('');
  const [problem, setProblem] = useState('');
  const [xml, setXml] = useState<{ info: string; module: string } | null>(null);
  const [busy, setBusy] = useState(false);

  if (!host) {
    return (
      <div className="fomod-panel">
        <div className="fomod-warning">FOMOD bridge not available. Restart FO4IDE.</div>
        <button type="button" onClick={onClose}>Close</button>
      </div>
    );
  }

  const run = async (task: () => Promise<void>) => {
    setBusy(true);
    setProblem('');
    try {
      await task();
    } catch (error) {
      setProblem(errorText(error));
    } finally {
      setBusy(false);
    }
  };

  const open = (path: string) => run(async () => {
    const result = await host.Read(path);
    setFolder(path);
    setFolderInput(path);
    setReadErrors(result.errors);
    localStorage.setItem('fomod.folder', path);
    const loaded = withDefaults(result.document);
    setDoc(loaded);
    setSavedDoc(loaded);
    setNotes(result.notes);
    setFindings([]);
    setXml(null);
    setSel({ kind: 'info' });
    if (result.errors.length > 0) setProblem(result.errors.join(' '));
    setStatus(result.infoExists || result.moduleExists ? 'FOMOD loaded.' : 'No FOMOD in this folder yet. Fill it in and save.');
  });

  const browse = () => run(async () => {
    const picked = await host.BrowseForFolder('Pick the mod folder');
    if (picked) await open(picked);
  });

  const summary = (counts: { errors: number; warnings: number }) => `${counts.errors} errors, ${counts.warnings} warnings.`;

  const validate = () => run(async () => {
    if (!doc) return;
    const result = await host.Validate(folder, doc);
    setFindings(result.findings);
    setStatus(`Checked: ${summary(result.counts)}`);
  });

  const preview = () => run(async () => {
    if (!doc) return;
    const result = await host.Write(folder, doc, true);
    setFindings(result.findings);
    setXml({ info: result.infoXml ?? '', module: result.moduleXml ?? '' });
    setStatus(`Preview only, nothing written. ${summary(result.counts)}`);
  });

  const save = () => run(async () => {
    if (!doc) return;
    if (readErrors.length > 0) {
      throw new Error(`Not saved: the existing installer files could not be read (${readErrors.join(' ')}). Fix them and open the folder again, or use Start new config to replace them.`);
    }
    const result = await host.Write(folder, doc, false);
    setFindings(result.findings);
    setXml(null);
    setSavedDoc(doc);
    setStatus(`Saved ${result.written.length} files${result.backups.length ? `, ${result.backups.length} backed up as .bak` : ''}. ${summary(result.counts)}`);
  });

  const edit = (fn: (current: FomodDocument) => FomodDocument) => {
    if (!doc) return;
    setDoc(fn(doc));
  };
  const editInfo = (fn: (info: FomodInfo) => FomodInfo) => edit(d => ({ ...d, info: fn(d.info as FomodInfo) }));
  const editModule = (fn: (m: FomodModuleConfig) => FomodModuleConfig) =>
    edit(d => ({ ...d, module: fn(d.module as FomodModuleConfig) }));
  const editStep = (s: number, fn: (step: FomodStep) => FomodStep) =>
    editModule(m => ({ ...m, steps: replaceAt(m.steps, s, fn(m.steps[s])) }));
  const editGroup = (s: number, g: number, fn: (group: FomodGroup) => FomodGroup) =>
    editStep(s, step => ({ ...step, groups: replaceAt(step.groups, g, fn(step.groups[g])) }));
  const editPlugin = (s: number, g: number, p: number, fn: (plugin: FomodPlugin) => FomodPlugin) =>
    editGroup(s, g, group => ({ ...group, plugins: replaceAt(group.plugins, p, fn(group.plugins[p])) }));

  const dirty = doc !== savedDoc;
  const config = doc?.module ?? null;

  const rowButtons = (label: string, count: number, index: number, move: (delta: number) => void, remove: () => void) => (
    <span className="fomod-row-buttons">
      <button type="button" aria-label={`Move ${label} up`} disabled={index === 0} onClick={() => move(-1)}><ArrowUp size={12} /></button>
      <button type="button" aria-label={`Move ${label} down`} disabled={index === count - 1} onClick={() => move(1)}><ArrowDown size={12} /></button>
      <button type="button" aria-label={`Delete ${label}`} onClick={remove}><Trash2 size={12} /></button>
    </span>
  );

  const node = (target: Sel, text: string) => (
    <button type="button" className="fomod-node" aria-pressed={sameSel(sel, target)} onClick={() => setSel(target)}>{text}</button>
  );

  const tree = config && (
    <nav className="fomod-tree" aria-label="Installer tree">
      {node({ kind: 'info' }, 'Mod info')}
      {node({ kind: 'module' }, 'Installer settings and required files')}
      {config.steps.map((step, s) => (
        <div className="fomod-tree-step" key={s}>
          <div className="fomod-tree-line">
            {node({ kind: 'step', s }, step.name || `Step ${s + 1}`)}
            {rowButtons(`step ${s + 1}`, config.steps.length, s,
              delta => { editModule(m => ({ ...m, steps: moveItem(m.steps, s, delta) })); setSel({ kind: 'step', s: s + delta }); },
              () => { editModule(m => ({ ...m, steps: removeAt(m.steps, s) })); setSel({ kind: 'module' }); })}
          </div>
          {step.groups.map((group, g) => (
            <div className="fomod-tree-group" key={g}>
              <div className="fomod-tree-line">
                {node({ kind: 'group', s, g }, group.name || `Group ${g + 1}`)}
                {rowButtons(`group ${g + 1} of step ${s + 1}`, step.groups.length, g,
                  delta => { editStep(s, st => ({ ...st, groups: moveItem(st.groups, g, delta) })); setSel({ kind: 'group', s, g: g + delta }); },
                  () => { editStep(s, st => ({ ...st, groups: removeAt(st.groups, g) })); setSel({ kind: 'step', s }); })}
              </div>
              {group.plugins.map((plugin, p) => (
                <div className="fomod-tree-plugin" key={p}>
                  <div className="fomod-tree-line">
                    {node({ kind: 'plugin', s, g, p }, plugin.name || `Option ${p + 1}`)}
                    {rowButtons(`option ${p + 1} of group ${g + 1} of step ${s + 1}`, group.plugins.length, p,
                      delta => { editGroup(s, g, gr => ({ ...gr, plugins: moveItem(gr.plugins, p, delta) })); setSel({ kind: 'plugin', s, g, p: p + delta }); },
                      () => { editGroup(s, g, gr => ({ ...gr, plugins: removeAt(gr.plugins, p) })); setSel({ kind: 'group', s, g }); })}
                  </div>
                </div>
              ))}
              <button type="button" className="fomod-add" aria-label={`Add option to group ${g + 1} of step ${s + 1}`}
                onClick={() => { editGroup(s, g, gr => ({ ...gr, plugins: [...gr.plugins, emptyPlugin()] })); setSel({ kind: 'plugin', s, g, p: group.plugins.length }); }}>
                <Plus size={12} /> Option
              </button>
            </div>
          ))}
          <button type="button" className="fomod-add" aria-label={`Add group to step ${s + 1}`}
            onClick={() => { editStep(s, st => ({ ...st, groups: [...st.groups, emptyGroup()] })); setSel({ kind: 'group', s, g: step.groups.length }); }}>
            <Plus size={12} /> Group
          </button>
        </div>
      ))}
      <button type="button" className="fomod-add" onClick={() => { editModule(m => ({ ...m, steps: [...m.steps, emptyStep()] })); setSel({ kind: 'step', s: config.steps.length }); }}>
        <Plus size={12} /> Add step
      </button>
      {node({ kind: 'conditional' }, 'Conditional installs')}
      {node({ kind: 'preview' }, 'Installer preview')}
    </nav>
  );

  const editor = () => {
    if (!doc || !config) return null;
    const info = doc.info as FomodInfo;
    switch (sel.kind) {
      case 'info':
        return (
          <div className="fomod-form">
            <h3>Mod info</h3>
            <TextField label="Name" value={info.name} onChange={name => editInfo(i => ({ ...i, name }))} />
            <TextField label="Author" value={info.author} onChange={author => editInfo(i => ({ ...i, author }))} />
            <TextField label="Version" value={info.version} onChange={version => editInfo(i => ({ ...i, version }))} />
            <TextField label="Website" value={info.website} onChange={website => editInfo(i => ({ ...i, website }))} />
            <TextField label="Description" multiline value={info.description} onChange={description => editInfo(i => ({ ...i, description }))} />
          </div>
        );
      case 'module':
        return (
          <div className="fomod-form">
            <h3>Installer settings</h3>
            <TextField label="Installer title" value={config.moduleName} onChange={moduleName => editModule(m => ({ ...m, moduleName }))} />
            <SelectField label="Step order" value={config.stepOrder || 'Explicit'} options={ORDERS} onChange={stepOrder => editModule(m => ({ ...m, stepOrder }))} />
            <PathField label="Header image" value={config.moduleImage?.path ?? ''} host={host} folder={folder} kind="image"
              onChange={path => editModule(m => ({
                ...m,
                moduleImage: path === '' ? null : { showImage: '', showFade: '', height: '', ...m.moduleImage, path },
              }))} />
            <ImagePreview host={host} folder={folder} path={config.moduleImage?.path ?? ''} />
            <FileList label="Required files" files={config.requiredFiles} host={host} folder={folder}
              onChange={requiredFiles => editModule(m => ({ ...m, requiredFiles }))} />
            <fieldset className="fomod-group">
              <legend>Installer needs</legend>
              {config.moduleDependencies
                ? (
                  <>
                    <DependencyEditor label="Installer needs" value={config.moduleDependencies}
                      onChange={moduleDependencies => editModule(m => ({ ...m, moduleDependencies }))} />
                    <button type="button" onClick={() => editModule(m => ({ ...m, moduleDependencies: null }))}>Remove condition</button>
                  </>
                )
                : <button type="button" onClick={() => editModule(m => ({ ...m, moduleDependencies: { ...emptyDependency('group') } }))}>Add condition</button>}
            </fieldset>
          </div>
        );
      case 'conditional':
        return (
          <div className="fomod-form">
            <h3>Conditional installs</h3>
            <p className="fomod-muted">Extra files installed when the chosen options set the flags below.</p>
            {config.conditionalInstalls.map((install, i) => (
              <fieldset className="fomod-group" key={i}>
                <legend>Install {i + 1}</legend>
                <DependencyEditor label={`Install ${i + 1} when`} value={install.when}
                  onChange={when => editModule(m => ({ ...m, conditionalInstalls: replaceAt(m.conditionalInstalls, i, { ...install, when }) }))} />
                <FileList label={`Install ${i + 1} files`} files={install.files} host={host} folder={folder}
                  onChange={files => editModule(m => ({ ...m, conditionalInstalls: replaceAt(m.conditionalInstalls, i, { ...install, files }) }))} />
                <button type="button" aria-label={`Remove install ${i + 1}`}
                  onClick={() => editModule(m => ({ ...m, conditionalInstalls: removeAt(m.conditionalInstalls, i) }))}>
                  <Trash2 size={14} /> Remove install
                </button>
              </fieldset>
            ))}
            <button type="button" onClick={() => editModule(m => ({ ...m, conditionalInstalls: [...m.conditionalInstalls, emptyConditionalInstall()] }))}>
              <Plus size={14} /> Add conditional install
            </button>
          </div>
        );
      case 'step': {
        const step = config.steps[sel.s];
        if (!step) return null;
        return (
          <div className="fomod-form">
            <h3>Step</h3>
            <TextField label="Step name" value={step.name} onChange={name => editStep(sel.s, st => ({ ...st, name }))} />
            <SelectField label="Group order" value={step.order || 'Explicit'} options={ORDERS} onChange={order => editStep(sel.s, st => ({ ...st, order }))} />
            <fieldset className="fomod-group">
              <legend>Show this step only when</legend>
              {step.visible
                ? (
                  <>
                    <DependencyEditor label="Visible when" value={step.visible} onChange={visible => editStep(sel.s, st => ({ ...st, visible }))} />
                    <button type="button" onClick={() => editStep(sel.s, st => ({ ...st, visible: null }))}>Always show</button>
                  </>
                )
                : <button type="button" onClick={() => editStep(sel.s, st => ({ ...st, visible: emptyDependency() }))}>Add condition</button>}
            </fieldset>
          </div>
        );
      }
      case 'group': {
        const group = config.steps[sel.s]?.groups[sel.g];
        if (!group) return null;
        return (
          <div className="fomod-form">
            <h3>Group</h3>
            <TextField label="Group name" value={group.name} onChange={name => editGroup(sel.s, sel.g, gr => ({ ...gr, name }))} />
            <SelectField label="Group type" value={group.type} options={GROUP_TYPES} onChange={type => editGroup(sel.s, sel.g, gr => ({ ...gr, type }))} />
            <SelectField label="Option order" value={group.order || 'Explicit'} options={ORDERS} onChange={order => editGroup(sel.s, sel.g, gr => ({ ...gr, order }))} />
          </div>
        );
      }
      case 'plugin': {
        const plugin = config.steps[sel.s]?.groups[sel.g]?.plugins[sel.p];
        if (!plugin) return null;
        const set = (fn: (p: FomodPlugin) => FomodPlugin) => editPlugin(sel.s, sel.g, sel.p, fn);
        const descriptor = plugin.typeDescriptor;
        const setDescriptor = (patch: Partial<typeof descriptor>) => set(p => ({ ...p, typeDescriptor: { ...p.typeDescriptor, ...patch } }));
        return (
          <div className="fomod-form">
            <h3>Option</h3>
            <TextField label="Option name" value={plugin.name} onChange={name => set(p => ({ ...p, name }))} />
            <TextField label="Option description" multiline value={plugin.description} onChange={description => set(p => ({ ...p, description }))} />
            <PathField label="Option image" value={plugin.image} host={host} folder={folder} kind="image" onChange={image => set(p => ({ ...p, image }))} />
            <ImagePreview host={host} folder={folder} path={plugin.image} />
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
            <fieldset className="fomod-group">
              <legend>Flags set when chosen</legend>
              {plugin.flags.map((flag, i) => (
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
            <FileList label="Option files" files={plugin.files} host={host} folder={folder} onChange={files => set(p => ({ ...p, files }))} />
          </div>
        );
      }
      case 'preview':
        return <InstallerPreviewView key={JSON.stringify(config)} config={config} host={host} folder={folder} />;
      default:
        return null;
    }
  };

  return (
    <div className="fomod-panel">
      <header className="fomod-header">
        <Package size={18} />
        <h2>FOMOD Builder</h2>
        <input aria-label="Mod folder" className="fomod-folder" value={folderInput} placeholder="Mod folder"
          onChange={event => setFolderInput(event.target.value)} />
        <button type="button" disabled={busy || !folderInput} onClick={() => open(folderInput)}>Open</button>
        <button type="button" disabled={busy} onClick={browse}><FolderOpen size={14} /> Browse</button>
        <button type="button" onClick={onClose}>Close</button>
      </header>
      {problem && <div className="fomod-error" role="alert">{problem}</div>}
      {status && <div className="fomod-status">{status}{dirty ? ' (unsaved changes)' : ''}</div>}
      {notes.map(note => <div className="fomod-muted" key={note}>{note}</div>)}
      {doc && (
        <>
          <div className="fomod-actions">
            <button type="button" disabled={busy} onClick={validate}>Validate</button>
            <button type="button" disabled={busy} onClick={preview}>Preview XML</button>
            <button type="button" disabled={busy} onClick={save}>Save</button>
            {readErrors.length > 0 && (
              <button type="button" disabled={busy} onClick={() => { setReadErrors([]); setProblem(''); setStatus('Starting a new config. Save replaces the unreadable files.'); }}>Start new config</button>
            )}
          </div>
          <div className="fomod-body">
            {tree}
            <div className="fomod-editor">{editor()}</div>
          </div>
          {xml && (
            <div className="fomod-xml">
              <h4>info.xml</h4>
              <pre aria-label="info.xml preview">{xml.info}</pre>
              <h4>ModuleConfig.xml</h4>
              <pre aria-label="ModuleConfig.xml preview">{xml.module}</pre>
            </div>
          )}
          <section className="fomod-findings" aria-label="Validation">
            <h4>Validation</h4>
            {findings.length === 0
              ? <div className="fomod-muted">No findings. Run Validate to check the installer.</div>
              : (
                <ul>
                  {findings.map((finding, i) => (
                    <li key={i} className={`fomod-finding fomod-${finding.severity}`}>
                      <button type="button" onClick={() => setSel(selectionFromPath(finding.path))}>
                        <strong>{finding.severity}</strong> {finding.message}
                      </button>
                      <code>{finding.path}</code>
                    </li>
                  ))}
                </ul>
              )}
          </section>
        </>
      )}
    </div>
  );
}
