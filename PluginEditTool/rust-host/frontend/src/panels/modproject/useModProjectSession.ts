import { useEffect, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { ModAction, ModGitOperation, ModProjectHost, ModReport, ModSourceReport } from '../../core/hosts/modProject';

const STORAGE_KEY = 'modProject.folder';

export const joinPath = (folder: string, ...parts: string[]) =>
  [folder.replace(/[\\/]+$/, ''), ...parts].join(folder.includes('\\') ? '\\' : '/');

export function useModProjectSession(host: ModProjectHost) {
  const [folder, setFolder] = useState(() => localStorage.getItem(STORAGE_KEY) ?? '');
  const [name, setName] = useState('');
  const [plugin, setPlugin] = useState('');
  const [masters, setMasters] = useState('');
  const [loose, setLoose] = useState(false);
  const [target, setTarget] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [enable, setEnable] = useState(false);
  const [pluginsList, setPluginsList] = useState('');
  const [sources, setSources] = useState<string[]>([]);
  const [source, setSource] = useState('');
  const [exportPlugin, setExportPlugin] = useState('');
  const [recordPlugin, setRecordPlugin] = useState('');
  const [record, setRecord] = useState('');
  const [patch, setPatch] = useState('');
  const [replace, setReplace] = useState(false);
  const [message, setMessage] = useState('');
  const [remote, setRemote] = useState('');
  const [report, setReport] = useState<ModReport | null>(null);
  const [check, setCheck] = useState<ModSourceReport | null>(null);
  const [gitOutput, setGitOutput] = useState('');
  const [status, setStatus] = useState('');
  const [problem, setProblem] = useState('');
  const [busy, setBusy] = useState(false);

  useEffect(() => {
    let live = true;
    host.Defaults()
      .then(defaults => {
        if (!live) return;
        setTarget(current => current || defaults.deployTarget);
        setPluginsList(current => current || defaults.pluginsList);
      })
      .catch((error: unknown) => { if (live) setProblem(errorText(error)); });
    return () => { live = false; };
  }, [host]);

  const run = async (task: () => Promise<void>) => {
    setBusy(true);
    setProblem('');
    setStatus('');
    try {
      await task();
    } catch (error) {
      setProblem(errorText(error));
    } finally {
      setBusy(false);
    }
  };

  const changeFolder = (value: string) => {
    setFolder(value);
    setReport(null);
    setCheck(null);
    setGitOutput('');
    setSources([]);
    setSource('');
  };

  const describe = async (root: string) => {
    const described = await host.Run({ action: 'describe', root, dryRun: true });
    localStorage.setItem(STORAGE_KEY, root);
    setName(described.name);
    setPlugin(described.plugin);
    setSources(described.sources);
    setSource(current => (described.sources.includes(current) ? current : described.sources[0] ?? ''));
    if (described.deployedTo) setTarget(described.deployedTo);
    return described;
  };

  const open = (root: string) => run(async () => {
    setReport(await describe(root));
    setStatus('Mod project loaded.');
  });

  const browse = () => run(async () => {
    const picked = await host.BrowseForFolder('Select the mod folder');
    if (picked) changeFolder(picked);
  });

  const act = (action: Exclude<ModAction, 'describe'>, dryRun: boolean) => run(async () => {
    setReport(null);
    const create = action === 'create'
      ? { name, plugin, loose, masters: masters.split(',').map(entry => entry.trim()).filter(Boolean) }
      : {};
    const enabling = enable ? { enable, pluginsList: pluginsList.trim() } : {};
    const deploy = action === 'deploy' ? { target, overwrite, ...enabling } : action === 'undeploy' ? { overwrite } : {};
    const override = action === 'override'
      ? { plugin: patch.trim(), sourcePlugin: recordPlugin.trim(), record: record.trim(), overwrite: replace }
      : {};
    const result = await host.Run({ action, root: folder, dryRun, ...create, ...deploy, ...override });
    setReport(result);
    setStatus(dryRun ? `Preview of ${action}. Nothing was changed.` : `Finished: ${action}.`);
    if (!dryRun) await describe(folder);
  });

  const validate = () => run(async () => {
    setCheck(null);
    setCheck(await host.Validate(joinPath(folder, 'source', `${source}.fo4yaml`)));
  });

  const exportSource = () => run(async () => {
    const backend = getBackend();
    if (!backend) throw new Error('Plugin export is not available.');
    const result = await backend.ExportPluginYaml(exportPlugin.trim(), joinPath(folder, 'source'), false);
    await describe(folder);
    setStatus(result);
  });

  const git = (operation: ModGitOperation) => run(async () => {
    setGitOutput('');
    const result = await host.Git(folder, operation, operation === 'remote' ? remote.trim() : message);
    setGitOutput(result.repository ? result.output || `git ${operation} finished.` : 'This folder is not a git repository yet.');
    if (operation === 'commit') setMessage(current => (current === message ? '' : current));
    if (operation === 'pull') await describe(folder);
  });

  return {
    folder, changeFolder, name, setName, plugin, setPlugin, masters, setMasters, loose, setLoose,
    target, setTarget, overwrite, setOverwrite, enable, setEnable, pluginsList, setPluginsList, sources, source, setSource, exportPlugin, setExportPlugin,
    recordPlugin, setRecordPlugin, record, setRecord, patch, setPatch, replace, setReplace,
    message, setMessage, remote, setRemote, report, check, gitOutput, status, problem, busy,
    open, browse, act, validate, exportSource, git,
  };
}

export type ModProjectSession = ReturnType<typeof useModProjectSession>;
