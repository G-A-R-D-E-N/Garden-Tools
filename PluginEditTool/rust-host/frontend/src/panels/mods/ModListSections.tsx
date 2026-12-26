import { useState } from 'react';
import { ArrowDown, ArrowUp, Trash2 } from 'lucide-react';
import type { ModInstanceState } from '../../core/hosts/mods';
import { useDialogs } from '../../core/useDialogs';
import { FomodWizard } from './FomodWizard';
import { browseFolder, type ModSession } from './useModSession';

type SectionProps = { session: ModSession; state: ModInstanceState };

export function ProfileBar({ session, state }: SectionProps) {
  const { host, busy, change } = session;
  const { confirm } = useDialogs();
  const [name, setName] = useState('');
  const others = state.profiles.filter(profile => profile !== state.selectedProfile);

  const select = (profile: string) =>
    void change(async open => { await host.SelectProfile(open.instanceDir, profile); }, profile);

  const createProfile = () => void change(async open => {
    await host.CreateProfile(open.instanceDir, name.trim(), open.profile);
    setName('');
  });

  const remove = async (profile: string) => {
    const ok = await confirm({
      title: 'Delete profile?',
      message: `The mod order and plugin list of "${profile}" are removed.`,
      confirmLabel: 'Delete',
      danger: true,
    });
    if (ok) void change(async open => { await host.DeleteProfile(open.instanceDir, profile); });
  };

  return (
    <div className="mods-row">
      <label>Profile
        <select value={state.profile} disabled={busy} onChange={event => select(event.target.value)}>
          {state.profiles.map(profile => <option key={profile} value={profile}>{profile}</option>)}
        </select>
      </label>
      <input aria-label="New profile name" placeholder="New profile name" value={name}
        onChange={event => setName(event.target.value)} />
      <button type="button" disabled={busy || !name.trim()} onClick={createProfile}>Copy to new profile</button>
      <select aria-label="Delete profile" value="" disabled={busy || others.length === 0}
        onChange={event => void remove(event.target.value)}>
        <option value="" disabled>Delete profile…</option>
        {others.map(profile => <option key={profile} value={profile}>{profile}</option>)}
      </select>
    </div>
  );
}

export function ModList({ session, state }: SectionProps) {
  const { host, busy, change } = session;
  const { confirm } = useDialogs();
  const deployed = state.deployedProfile !== null;

  const move = (name: string, offset: number) =>
    void change(async open => { await host.MoveMod(open.instanceDir, open.profile, name, offset); });

  const toggle = (name: string, enabled: boolean) =>
    void change(async open => { await host.SetModEnabled(open.instanceDir, open.profile, name, enabled); });

  const remove = async (name: string) => {
    const ok = await confirm({
      title: 'Remove mod?',
      message: `The installed files of "${name}" are deleted from the instance.`,
      confirmLabel: 'Remove',
      danger: true,
    });
    if (ok) void change(async open => { await host.RemoveMod(open.instanceDir, name); });
  };

  return (
    <section className="mods-section" aria-label="Mods">
      <h3>Mods <span className="mods-muted">top wins conflicts</span></h3>
      {state.mods.length === 0 && <div className="mods-muted">No mods installed.</div>}
      <ul className="mods-list">
        {state.mods.map((mod, index) => (
          <li key={mod.name} className={mod.separator ? 'mods-separator' : undefined}>
            {mod.separator || mod.unmanaged
              ? <span className="mods-name">{mod.name.replace(/_separator$/, '')}</span>
              : (
                <label className="mods-name">
                  <input type="checkbox" checked={mod.enabled} disabled={busy}
                    onChange={event => toggle(mod.name, event.target.checked)} />
                  {mod.name}
                </label>
              )}
            <button type="button" aria-label={`Raise ${mod.name}`} disabled={busy || index === 0}
              onClick={() => move(mod.name, -1)}><ArrowUp size={12} /></button>
            <button type="button" aria-label={`Lower ${mod.name}`} disabled={busy || index === state.mods.length - 1}
              onClick={() => move(mod.name, 1)}><ArrowDown size={12} /></button>
            <button type="button" aria-label={`Remove ${mod.name}`}
              disabled={busy || deployed || mod.separator || mod.unmanaged}
              onClick={() => void remove(mod.name)}><Trash2 size={12} /></button>
          </li>
        ))}
      </ul>
    </section>
  );
}

export function PluginList({ session, state }: SectionProps) {
  const { host, busy, change } = session;
  const move = (name: string, offset: number) =>
    void change(async open => { await host.MovePlugin(open.instanceDir, open.profile, name, offset); });
  const toggle = (name: string, enabled: boolean) =>
    void change(async open => { await host.SetPluginEnabled(open.instanceDir, open.profile, name, enabled); });

  return (
    <section className="mods-section" aria-label="Plugins">
      <h3>Plugins <span className="mods-muted">load order, top first</span></h3>
      {state.plugins.length === 0 && <div className="mods-muted">No plugins from enabled mods.</div>}
      <ul className="mods-list">
        {state.plugins.map((plugin, index) => (
          <li key={plugin.name}>
            <label className="mods-name">
              <input type="checkbox" checked={plugin.enabled} disabled={busy}
                onChange={event => toggle(plugin.name, event.target.checked)} />
              {plugin.name}
            </label>
            <button type="button" aria-label={`Load ${plugin.name} earlier`} disabled={busy || index === 0}
              onClick={() => move(plugin.name, -1)}><ArrowUp size={12} /></button>
            <button type="button" aria-label={`Load ${plugin.name} later`}
              disabled={busy || index === state.plugins.length - 1}
              onClick={() => move(plugin.name, 1)}><ArrowDown size={12} /></button>
          </li>
        ))}
      </ul>
    </section>
  );
}

export function InstallForm({ session }: { session: ModSession }) {
  const { host, busy, change } = session;
  const [source, setSource] = useState('');
  const [name, setName] = useState('');
  const [subfolder, setSubfolder] = useState('');
  const [replace, setReplace] = useState(false);
  const [ignoreFomod, setIgnoreFomod] = useState(false);
  const [wizard, setWizard] = useState('');

  const pickSource = (value: string) => {
    setWizard('');
    setSource(value);
    const leaf = value.split(/[\\/]/).filter(Boolean).pop() ?? '';
    setName(leaf.replace(/\.(zip|7z|rar)$/i, ''));
  };

  const pickArchive = () => void session.attempt(async () => {
    const value = await window.chrome?.webview?.hostObjects?.settings
      ?.BrowseFile('Choose a mod archive', 'Mod archives|*.zip;*.7z;*.rar|All files|*.*', '');
    if (value) pickSource(value);
  });

  const install = () => void change(async open => {
    const result = await host.InstallMod(open.instanceDir, source.trim(), name.trim(), subfolder.trim(),
      replace, ignoreFomod);
    setSource('');
    setName('');
    setSubfolder('');
    return { text: `Installed ${result.name} (${result.files} files). Enable it in the list.`, warnings: [] };
  });

  return (
    <section className="mods-section" aria-label="Install">
      <h3>Install a mod</h3>
      <div className="mods-row">
        <input aria-label="Mod source" className="mods-grow" placeholder="Folder, .zip, .7z or .rar" value={source}
          onChange={event => setSource(event.target.value)} />
        <button type="button" onClick={() => browseFolder(pickSource)}>Folder…</button>
        <button type="button" onClick={pickArchive}>Archive…</button>
      </div>
      <div className="mods-row">
        <input aria-label="Mod name" placeholder="Mod name" value={name} onChange={event => setName(event.target.value)} />
        <input aria-label="Subfolder" placeholder="Subfolder (optional)" value={subfolder}
          onChange={event => setSubfolder(event.target.value)} />
        <label><input type="checkbox" checked={replace} onChange={event => setReplace(event.target.checked)} />
          Replace</label>
        <label><input type="checkbox" checked={ignoreFomod} onChange={event => setIgnoreFomod(event.target.checked)} />
          Ignore FOMOD (install every file)</label>
        <button type="button" disabled={busy || !source.trim() || !name.trim()} onClick={install}>Install</button>
        <button type="button" disabled={busy || !source.trim() || !name.trim()} onClick={() => setWizard(source.trim())}>
          FOMOD wizard…
        </button>
      </div>
      {wizard && (
        <FomodWizard key={`${session.state?.instanceDir}|${session.state?.profile}|${wizard}`}
          session={session} source={wizard} name={name.trim()} replace={replace}
          onClose={() => setWizard('')} />
      )}
    </section>
  );
}

export function DeployBar({ session, state }: SectionProps) {
  const { host, busy, change, attempt } = session;
  const [method, setMethod] = useState<'link' | 'copy' | 'vfs'>('link');
  const deployed = state.deployedProfile !== null;
  const virtual = method === 'vfs' && !deployed;

  const deploy = () => void change(async open => {
    const report = await host.Deploy(open.instanceDir, open.profile, method === 'copy');
    return {
      text: `Deployed: ${report.linked} linked, ${report.copied} copied, ${report.replaced} game files backed up.`,
      warnings: report.warnings,
    };
  });

  const undeploy = () => void change(async open => {
    const report = await host.Undeploy(open.instanceDir);
    return {
      text: `Undeployed: ${report.removed} removed, ${report.restored} restored, `
        + `${report.movedToOverwrite} changed files moved to overwrite.`,
      warnings: report.warnings,
    };
  });

  const launchVirtual = () => void attempt(async () => {
    const run = await host.LaunchVfs(state.instanceDir, state.profile);
    return {
      text: `Started ${run.executable} with ${state.profile} in the virtual file system.`,
      warnings: run.warnings,
    };
  });

  const launch = () => void attempt(async () => {
    const plan = await host.Launch(state.instanceDir);
    return {
      text: `Started ${plan.executable}`,
      warnings: deployed ? [] : ['No mods are deployed, so the game starts without them.'],
    };
  });

  return (
    <div className="mods-row">
      <label>Deploy method
        <select value={method} disabled={deployed}
          onChange={event => setMethod(event.target.value as 'link' | 'copy' | 'vfs')}>
          <option value="link">Hard link</option>
          <option value="copy">Copy</option>
          <option value="vfs">Virtual file system (usvfs)</option>
        </select>
      </label>
      {virtual ? (
        <button type="button" disabled={busy} onClick={launchVirtual}>Launch {state.profile} virtually</button>
      ) : (
        <>
          <button type="button" disabled={busy || deployed} onClick={deploy}>Deploy {state.profile}</button>
          <button type="button" disabled={busy || !deployed} onClick={undeploy}>Undeploy</button>
          <button type="button" disabled={busy} onClick={launch}>Launch game</button>
        </>
      )}
      <span className="mods-muted">
        {deployed ? `Deployed profile: ${state.deployedProfile}` : 'Not deployed'}
      </span>
    </div>
  );
}
