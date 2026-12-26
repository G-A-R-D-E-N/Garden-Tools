import type { CrashAnalysis } from '../../core/backend';

export function CrashLogDetails({ result }: { result: CrashAnalysis }) {
  return (
    <>
      <details className="crashlog-section crashlog-details">
        <summary className="crashlog-head">Call stack ({result.callStack.length})</summary>
        {result.callStack.length === 0 && <div className="crashlog-hint">The log has no call stack.</div>}
        {result.callStack.map(frame => (
          <div key={frame.index + frame.text} className="crashlog-row crashlog-mono">
            <span className="crashlog-where">[{frame.index}]</span> {frame.module ? <b>{frame.module}</b> : null}
            {frame.offset && <code>+{frame.offset}</code>} <span>{frame.text}</span>
          </div>
        ))}
      </details>

      <details className="crashlog-section crashlog-details">
        <summary className="crashlog-head">F4SE plugins ({result.f4sePlugins.length})</summary>
        {result.f4sePlugins.length === 0 && <div className="crashlog-hint">The log lists no F4SE plugins.</div>}
        {result.f4sePlugins.map(dll => (
          <div key={dll.name} className="crashlog-row"><b>{dll.name}</b> <span className="crashlog-where">{dll.version}</span></div>
        ))}
      </details>

      <details className="crashlog-section crashlog-details">
        <summary className="crashlog-head">Plugins in the log ({result.logPlugins.length})</summary>
        {result.logPlugins.length === 0 && <div className="crashlog-hint">The log has no plugin list.</div>}
        {result.logPlugins.map(plugin => (
          <div key={plugin.slot + plugin.name} className="crashlog-row">
            <code>[{plugin.slot}]</code> {plugin.name} {plugin.light && <span className="crashlog-tag">light</span>}
          </div>
        ))}
      </details>
      <SystemDetails result={result} />
    </>
  );
}

function SystemDetails({ result }: { result: CrashAnalysis }) {
  const system = result.system;
  const logModules = result.logModules ?? [];
  return (
    <details className="crashlog-section crashlog-details">
      <summary className="crashlog-head">System and modules ({logModules.length} modules)</summary>
      {system && system.os && <div className="crashlog-row"><b>OS</b> {system.os}</div>}
      {system && system.cpu && <div className="crashlog-row"><b>CPU</b> {system.cpu}</div>}
      {system && system.gpus.map((gpu, index) => <div key={gpu + index} className="crashlog-row"><b>GPU</b> {gpu}</div>)}
      {system && system.memory && <div className="crashlog-row"><b>Memory</b> {system.memory}</div>}
      {(!system || system.entries.length === 0) && <div className="crashlog-hint">The log has no system specs.</div>}
      {logModules.map(module => (
        <div key={module.name + module.base} className="crashlog-row crashlog-mono">
          <b>{module.name}</b> {module.base && <code>{module.base}</code>} {module.path && <span className="crashlog-where">{module.path}</span>}
        </div>
      ))}
    </details>
  );
}
