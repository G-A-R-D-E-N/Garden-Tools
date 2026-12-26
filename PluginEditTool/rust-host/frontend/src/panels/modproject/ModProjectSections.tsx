import type { ModReport, ModSourceReport } from '../../core/hosts/modProject';
import type { ModProjectSession } from './useModProjectSession';

const STEPS = [
  { action: 'build', label: 'Build plugins', help: 'Writes build/plugins from the source folders.' },
  { action: 'compile', label: 'Compile scripts', help: 'Compiles scripts/*.psc into build/compiled.' },
  { action: 'pack', label: 'Pack', help: 'Packs build output and data into build/package.' },
  { action: 'deploy', label: 'Deploy', help: 'Copies the package into the target folder.' },
  { action: 'undeploy', label: 'Undeploy', help: 'Removes what deploy put there and restores what it replaced.' },
] as const;

export function NewProjectSection({ session }: { session: ModProjectSession }) {
  const { busy, folder, name, plugin, masters, loose, act } = session;
  const blocked = busy || !folder || !name.trim() || !plugin.trim();
  return (
    <section aria-label="Project">
      <h4>Project</h4>
      <div className="modproject-row">
        <label>Name<input value={name} onChange={event => session.setName(event.target.value)} /></label>
        <label>Plugin<input value={plugin} placeholder="MyMod.esp" onChange={event => session.setPlugin(event.target.value)} /></label>
        <label>Masters<input value={masters} placeholder="Master files, comma separated" onChange={event => session.setMasters(event.target.value)} /></label>
        <label className="modproject-check"><input type="checkbox" checked={loose} onChange={event => session.setLoose(event.target.checked)} />Loose files (no BA2)</label>
      </div>
      <div className="modproject-row">
        <button type="button" disabled={blocked} onClick={() => act('create', true)}>Preview create</button>
        <button type="button" disabled={blocked} onClick={() => act('create', false)}>Create</button>
      </div>
    </section>
  );
}

export function PipelineSection({ session }: { session: ModProjectSession }) {
  const { busy, folder, target, overwrite, enable, pluginsList, act } = session;
  return (
    <section aria-label="Build and deploy">
      <h4>Build and deploy</h4>
      <div className="modproject-row">
        <label className="modproject-wide">Deploy target<input value={target} onChange={event => session.setTarget(event.target.value)} /></label>
        <label className="modproject-check"><input type="checkbox" checked={overwrite} onChange={event => session.setOverwrite(event.target.checked)} />Back up and replace existing files</label>
      </div>
      <div className="modproject-row">
        <label className="modproject-check"><input type="checkbox" checked={enable} onChange={event => session.setEnable(event.target.checked)} />Enable in plugins.txt</label>
        {enable && <label className="modproject-wide">plugins.txt path<input value={pluginsList} placeholder="Full path (under MO2, the profile's)" onChange={event => session.setPluginsList(event.target.value)} /></label>}
      </div>
      {STEPS.map(step => {
        const blocked = busy || !folder || (step.action === 'deploy' && !target.trim());
        return (
          <div className="modproject-step" key={step.action}>
            <strong>{step.label}</strong>
            <button type="button" aria-label={`Preview ${step.action}`} disabled={blocked} onClick={() => act(step.action, true)}>Preview</button>
            <button type="button" aria-label={`Run ${step.action}`} disabled={blocked} onClick={() => act(step.action, false)}>Run</button>
            <span className="modproject-muted">{step.help}</span>
          </div>
        );
      })}
    </section>
  );
}

export function ReportSection({ report }: { report: ModReport }) {
  return (
    <section aria-label="Result">
      <h4>Result</h4>
      {report.deployedTo && <div>Deployed to {report.deployedTo}</div>}
      {report.sources.length > 0 && <div>Plugin sources: {report.sources.join(', ')}</div>}
      {report.scripts.length > 0 && <div>Scripts: {report.scripts.join(', ')}</div>}
      <ul>
        {report.actions.map((entry, index) => (
          <li key={index}><strong>{entry.op}</strong> <code>{entry.path}</code> <span className="modproject-muted">{entry.detail}</span></li>
        ))}
      </ul>
      {report.notes.map((note, index) => <div className="modproject-muted" key={index}>{note}</div>)}
      {report.compileReport && <pre aria-label="Compiler output">{report.compileReport}</pre>}
    </section>
  );
}

function SourceFindings({ check }: { check: ModSourceReport }) {
  return (
    <>
      <div>{check.plugin}: {check.records} records, {check.findings.length} findings.</div>
      {check.missingMasters.length > 0 && <div className="modproject-error">Masters not found: {check.missingMasters.join(', ')}</div>}
      <ul>
        {check.findings.map((finding, index) => (
          <li key={index} className={`modproject-${finding.severity}`}>
            <strong>{finding.severity}</strong> <code>{finding.record}</code> {finding.subrecord} {finding.message}
          </li>
        ))}
      </ul>
    </>
  );
}

function OverrideForm({ session }: { session: ModProjectSession }) {
  const { busy, folder, recordPlugin, record, patch, replace, act } = session;
  const blocked = busy || !folder || !recordPlugin.trim() || !record.trim() || !patch.trim();
  return (
    <>
      <div className="modproject-row">
        <label>Record source plugin<input value={recordPlugin} placeholder="Fallout4.esm" onChange={event => session.setRecordPlugin(event.target.value)} /></label>
        <label>Record FormKey<input value={record} placeholder="FormID:Plugin" onChange={event => session.setRecord(event.target.value)} /></label>
        <label>Patch plugin<input value={patch} placeholder="MyPatch.esp" onChange={event => session.setPatch(event.target.value)} /></label>
        <label className="modproject-check"><input type="checkbox" checked={replace} onChange={event => session.setReplace(event.target.checked)} />Replace it if already in the patch</label>
      </div>
      <div className="modproject-row">
        <button type="button" disabled={blocked} onClick={() => act('override', true)}>Preview override</button>
        <button type="button" disabled={blocked} onClick={() => act('override', false)}>Add override to patch</button>
      </div>
    </>
  );
}

export function SourceSection({ session }: { session: ModProjectSession }) {
  const { busy, folder, sources, source, exportPlugin, check } = session;
  return (
    <section aria-label="Plugin source">
      <h4>Plugin source (one YAML file per record)</h4>
      <div className="modproject-row">
        <label>Loaded plugin<input value={exportPlugin} placeholder="MyMod.esp" onChange={event => session.setExportPlugin(event.target.value)} /></label>
        <button type="button" disabled={busy || !folder || !exportPlugin.trim()} onClick={session.exportSource}>Export to source</button>
      </div>
      <div className="modproject-row">
        <label>Source
          <select value={source} onChange={event => session.setSource(event.target.value)}>
            {sources.map(entry => <option key={entry} value={entry}>{entry}</option>)}
          </select>
        </label>
        <button type="button" disabled={busy || !source} onClick={session.validate}>Check source</button>
      </div>
      {check && <SourceFindings check={check} />}
      <OverrideForm session={session} />
    </section>
  );
}

export function GitSection({ session }: { session: ModProjectSession }) {
  const { busy, folder, message, remote, gitOutput, git } = session;
  const blocked = busy || !folder;
  return (
    <section aria-label="Git">
      <h4>Git</h4>
      <div className="modproject-row">
        <button type="button" disabled={blocked} onClick={() => git('status')}>Status</button>
        <button type="button" disabled={blocked} onClick={() => git('init')}>Init</button>
        <button type="button" disabled={blocked} onClick={() => git('pull')}>Pull</button>
        <button type="button" disabled={blocked} onClick={() => git('push')}>Push</button>
      </div>
      <div className="modproject-row">
        <label className="modproject-wide">Remote URL<input value={remote} placeholder="Where push and pull go" onChange={event => session.setRemote(event.target.value)} /></label>
        <button type="button" disabled={blocked || !remote.trim()} onClick={() => git('remote')}>Set remote</button>
      </div>
      <div className="modproject-row">
        <label className="modproject-wide">Commit message<input value={message} onChange={event => session.setMessage(event.target.value)} /></label>
        <button type="button" disabled={blocked || !message.trim()} onClick={() => git('commit')}>Commit all</button>
      </div>
      {gitOutput && <pre aria-label="Git output">{gitOutput}</pre>}
    </section>
  );
}
