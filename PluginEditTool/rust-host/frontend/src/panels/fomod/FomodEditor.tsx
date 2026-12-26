import { Plus, Trash2 } from 'lucide-react';
import type { FomodDocument, FomodHost, FomodInfo, FomodModuleConfig } from '../../core/hosts/fomod';
import FomodOptionForm from './FomodOptionForm';
import { DependencyEditor, FileList, ImagePreview, PathField, SelectField, TextField } from './FomodParts';
import InstallerPreviewView from './InstallerPreviewView';
import {
  GROUP_TYPES, ORDERS, type FomodEdits, type Sel, emptyConditionalInstall, emptyDependency, removeAt, replaceAt,
} from './fomodModel';

function InfoForm({ info, editInfo }: { info: FomodInfo; editInfo: FomodEdits['editInfo'] }) {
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
}

interface ConfigFormProps {
  config: FomodModuleConfig;
  editModule: FomodEdits['editModule'];
  host: FomodHost;
  folder: string;
}

function ModuleForm({ config, editModule, host, folder }: ConfigFormProps) {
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
}

function ConditionalForm({ config, editModule, host, folder }: ConfigFormProps) {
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
}

function StepForm({ config, s, editStep }: { config: FomodModuleConfig; s: number; editStep: FomodEdits['editStep'] }) {
  const step = config.steps[s];
  if (!step) return null;
  return (
    <div className="fomod-form">
      <h3>Step</h3>
      <TextField label="Step name" value={step.name} onChange={name => editStep(s, st => ({ ...st, name }))} />
      <SelectField label="Group order" value={step.order || 'Explicit'} options={ORDERS} onChange={order => editStep(s, st => ({ ...st, order }))} />
      <fieldset className="fomod-group">
        <legend>Show this step only when</legend>
        {step.visible
          ? (
            <>
              <DependencyEditor label="Visible when" value={step.visible} onChange={visible => editStep(s, st => ({ ...st, visible }))} />
              <button type="button" onClick={() => editStep(s, st => ({ ...st, visible: null }))}>Always show</button>
            </>
          )
          : <button type="button" onClick={() => editStep(s, st => ({ ...st, visible: emptyDependency() }))}>Add condition</button>}
      </fieldset>
    </div>
  );
}

function GroupForm({ config, s, g, editGroup }: { config: FomodModuleConfig; s: number; g: number; editGroup: FomodEdits['editGroup'] }) {
  const group = config.steps[s]?.groups[g];
  if (!group) return null;
  return (
    <div className="fomod-form">
      <h3>Group</h3>
      <TextField label="Group name" value={group.name} onChange={name => editGroup(s, g, gr => ({ ...gr, name }))} />
      <SelectField label="Group type" value={group.type} options={GROUP_TYPES} onChange={type => editGroup(s, g, gr => ({ ...gr, type }))} />
      <SelectField label="Option order" value={group.order || 'Explicit'} options={ORDERS} onChange={order => editGroup(s, g, gr => ({ ...gr, order }))} />
    </div>
  );
}

export default function FomodEditor({ doc, config, sel, edits, host, folder }: {
  doc: FomodDocument;
  config: FomodModuleConfig;
  sel: Sel;
  edits: FomodEdits;
  host: FomodHost;
  folder: string;
}) {
  const { editInfo, editModule, editStep, editGroup, editPlugin } = edits;
  switch (sel.kind) {
    case 'info':
      return <InfoForm info={doc.info as FomodInfo} editInfo={editInfo} />;
    case 'module':
      return <ModuleForm config={config} editModule={editModule} host={host} folder={folder} />;
    case 'conditional':
      return <ConditionalForm config={config} editModule={editModule} host={host} folder={folder} />;
    case 'step':
      return <StepForm config={config} s={sel.s} editStep={editStep} />;
    case 'group':
      return <GroupForm config={config} s={sel.s} g={sel.g} editGroup={editGroup} />;
    case 'plugin': {
      const plugin = config.steps[sel.s]?.groups[sel.g]?.plugins[sel.p];
      if (!plugin) return null;
      return (
        <FomodOptionForm plugin={plugin} set={fn => editPlugin(sel.s, sel.g, sel.p, fn)} host={host} folder={folder} />
      );
    }
    case 'preview':
      return <InstallerPreviewView key={JSON.stringify(config)} config={config} host={host} folder={folder} />;
    default:
      return null;
  }
}
