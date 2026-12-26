import { useState } from 'react';
import type { NifHost } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import { emptyProject, readProject, type Project } from './vehicleModel';

export interface CatalogMatch { path: string; key: string; editor_id: string; }
export type Run = (label: string, action: (nif: NifHost) => Promise<void>) => Promise<void>;

const NIF_FILTER = 'NIF mesh (*.nif)|*.nif|All files|*.*';
const PROJECT_FILTER = 'Vehicle project (*.json)|*.json';
const PLUGIN_FILTER = 'Plugin (*.esm;*.esp;*.esl)|*.esm;*.esp;*.esl';

const listed = (reply: { written: string[]; warnings: string[] }) =>
  [...reply.written.map(path => `Saved ${path}`), ...reply.warnings.map(warning => `Warning: ${warning}`)];

export function useVehicleFiles({ project, setProject, replaceProject, markSaved, dirty, run, note, reload }: {
  project: Project;
  setProject: (update: (current: Project) => Project) => void;
  replaceProject: (next: Project) => void;
  markSaved: (saved: Project) => void;
  dirty: boolean;
  run: Run;
  note: (lines: string[]) => void;
  reload: () => void;
}) {
  const { confirm } = useDialogs();
  const [projectPath, setProjectPath] = useState('');
  const [outputFolder, setOutputFolder] = useState('');
  const [chairPlugin, setChairPlugin] = useState('');
  const [chairId, setChairId] = useState('');
  const [matches, setMatches] = useState<CatalogMatch[] | null>(null);

  const mayDiscard = async () => !dirty || confirm({
    title: 'Discard unsaved vehicle project?', message: 'The parts and settings not saved to a project file will be lost.',
    confirmLabel: 'Discard', danger: true,
  });

  const overwriting = async (call: (overwrite: boolean) => Promise<string>) => {
    const first = await call(false);
    if (!first.startsWith('EXISTS:')) return first;
    const replace = await confirm({
      title: 'Replace existing files?', message: first.slice('EXISTS:'.length).trim(), confirmLabel: 'Overwrite', danger: true,
    });
    return replace ? call(true) : null;
  };

  const loadModel = (path: string) => run('Load model', async nif => {
    if (!path || !await mayDiscard()) return;
    const next = { ...emptyProject(), source: path };
    await nif.VehicleCut(path, JSON.stringify({ project: next }));
    replaceProject(next);
    setProjectPath('');
    setMatches(null);
    reload();
  });

  const browseModel = () => run('Load model', async nif => {
    const path = await nif.BrowseForFile('Select the vehicle NIF', NIF_FILTER);
    if (!path || !await mayDiscard()) return;
    const next = { ...emptyProject(), source: path };
    await nif.VehicleCut(path, JSON.stringify({ project: next }));
    replaceProject(next);
    setProjectPath('');
    setMatches(null);
    reload();
  });

  const browseFolder = () => run('Output folder', async nif => {
    const path = await nif.BrowseForFolder('Select the output Data folder (your mod folder)');
    if (path) setOutputFolder(path);
  });

  const browseChairs = () => run('Chair plugin', async nif => {
    const path = await nif.BrowseForFile('Select the plugin holding the chair', PLUGIN_FILTER);
    if (path) setChairPlugin(path);
  });

  const exportVehicle = () => run('Export vehicle', async nif => {
    const sent = JSON.stringify(project);
    const text = await overwriting(overwrite =>
      nif.VehicleExport(project.source, sent, outputFolder, chairPlugin, chairId, overwrite));
    if (text === null) { note(['Export cancelled; nothing was written.']); return; }
    const reply = JSON.parse(text) as { written: string[]; warnings: string[]; form_id: number; project?: Partial<Project> };
    if (project.vehicle.opened) {
      const rebased = reply.project ? readProject(reply.project) : project;
      const rebasedParts = rebased.parts.map(part => ({ ...part, selection: undefined, region: undefined }));
      setProject(current => ({
        ...current,
        vehicle: { ...current.vehicle, opened: true, catalog_path: current.vehicle.catalog_path, form_id: reply.form_id },
        parts: rebasedParts,
        deleted: [],
      }));
      reload();
    } else {
      setProject(current => ({ ...current, vehicle: { ...current.vehicle, form_id: reply.form_id } }));
    }
    note(listed(reply));
  });

  const exportFbx = () => run('Export FBX', async nif => {
    const out = await nif.BrowseForSave('Export FBX as', 'FBX model (*.fbx)|*.fbx');
    if (!out) return;
    const text = await overwriting(overwrite => nif.VehicleExportFbx(project.source, JSON.stringify(project), out, overwrite));
    if (text !== null) note(listed(JSON.parse(text)));
  });

  const saveEntry = () => run('Save catalog entry', async nif => {
    note(listed(JSON.parse(await nif.VehicleSaveEntry(JSON.stringify(project)))));
  });

  const saveProject = () => run('Save project', async nif => {
    const out = projectPath || await nif.BrowseForSave('Save vehicle project', PROJECT_FILTER);
    if (!out) return;
    const sent = JSON.stringify(project);
    const text = projectPath
      ? await nif.VehicleProjectSave(out, sent, true)
      : await overwriting(overwrite => nif.VehicleProjectSave(out, sent, overwrite));
    if (text === null) return;
    setProjectPath(out);
    markSaved(project);
    note([`Saved ${text}`]);
  });

  const openProject = () => run('Open project', async nif => {
    const path = await nif.BrowseForFile('Open a vehicle project', PROJECT_FILTER);
    if (!path || !await mayDiscard()) return;
    replaceProject(readProject(JSON.parse(await nif.VehicleProjectLoad(path))));
    setProjectPath(path);
    setMatches(null);
    reload();
  });

  const findExisting = () => run('Find vehicle', async nif => {
    const reply = JSON.parse(await nif.VehicleFind(project.source)) as { matches: CatalogMatch[] };
    setMatches(reply.matches);
  });

  const openExisting = (match: CatalogMatch) => run('Open vehicle', async nif => {
    if (!await mayDiscard()) return;
    const reply = JSON.parse(await nif.VehicleOpen(match.path, match.key)) as { project: Partial<Project> };
    const opened = readProject(reply.project);
    replaceProject({ ...opened, source: project.source });
    setProjectPath('');
    setMatches(null);
    reload();
    note([`Opened ${match.key} from ${match.path}`]);
  });

  return {
    outputFolder, setOutputFolder, chairPlugin, setChairPlugin, chairId, setChairId, matches, projectPath,
    loadModel, browseModel, browseFolder, browseChairs, exportVehicle, exportFbx, saveEntry, saveProject, openProject,
    findExisting, openExisting,
  };
}

export type VehicleFiles = ReturnType<typeof useVehicleFiles>;
