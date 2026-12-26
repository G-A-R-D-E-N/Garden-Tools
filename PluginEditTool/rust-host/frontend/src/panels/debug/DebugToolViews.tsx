import { Play } from 'lucide-react';
import { SAMPLE_PATHS, isDryRun, redactText, sampleBucket, type RunRecord, type ToolInfo } from './debugTools';
import { getArchive } from '../../core/backend';
import { DebugRunView, type ReportTarget } from './DebugRunView';
import type { ToolForm } from './useToolForm';

export function ToolBadges({ tool }: { tool: ToolInfo }) {
  return (
    <>
      {tool.readOnly && <span className="dbg-badge dt-badge-readonly">READ-ONLY</span>}
      {tool.writes && <span className="dbg-badge dt-badge-writes">WRITES</span>}
      {isDryRun(tool) && <span className="dbg-badge dt-badge-dry">DRY-RUN</span>}
      {tool.expensive && <span className="dbg-badge dt-badge-expensive">EXPENSIVE</span>}
      {!tool.available && <span className="dbg-badge dbg-error">UNAVAILABLE</span>}
    </>
  );
}

interface ParamProps {
  tool: ToolInfo;
  param: ToolInfo['params'][number];
  form: ToolForm;
  loadOrder: string[];
}

function ParamField({ tool, param, form, loadOrder }: ParamProps) {
  const key = `${tool.id}|${param.name}`;
  const set = (value: string) => form.setValue(key, value);
  const plugins = param.kind === 'plugin' ? loadOrder : [];
  const suggestions = param.kind === 'asset' ? SAMPLE_PATHS[sampleBucket(tool.id, param)] ?? [] : [];
  const listId = suggestions.length > 0 ? `dt-samples-${tool.id}-${param.name}`.replace(/[^\w-]+/g, '-') : undefined;
  return (
    <div className="dt-param">
      <span className="dbg-meta">{param.required ? `${param.label} *` : param.label}</span>
      {plugins.length > 0 ? (
        <select className="dbg-tier" aria-label={param.label} value={form.effectiveValues[key] ?? ''} onChange={e => set(e.target.value)}>
          <option value="">(choose a plugin)</option>
          {plugins.map(name => <option key={name} value={name}>{name}</option>)}
        </select>
      ) : (
        <>
          <input className="dbg-base dt-input" list={listId} aria-label={param.label} value={form.effectiveValues[key] ?? ''}
                 placeholder={param.kind} onChange={e => set(e.target.value)} />
          {listId && (
            <datalist id={listId}>
              {suggestions.map(sample => <option key={sample} value={sample} />)}
            </datalist>
          )}
        </>
      )}
    </div>
  );
}

function OutputDirField({ tool, form }: { tool: ToolInfo; form: ToolForm }) {
  const out = form.outDirOf(tool);
  return (
    <>
      <div className="dt-param">
        <span className="dbg-meta">Output folder *</span>
        <input className="dbg-base dt-input" aria-label="Output folder" value={form.outDirs[tool.id] ?? ''} placeholder="dir"
               onChange={e => form.setOutDir(tool.id, e.target.value)} />
        {getArchive() && <button className="sidebar-action-btn" onClick={() => void form.browseOutputDir(tool)}>Browse...</button>}
      </div>
      {out && (
        <div className="dt-dest">{redactText(`will create debugtools-<time> inside: ${out} (folder must exist)`)}</div>
      )}
    </>
  );
}

interface DetailProps {
  tool: ToolInfo;
  form: ToolForm;
  loadOrder: string[];
  busy: boolean;
  last: RunRecord | null;
  onStart: (tool: ToolInfo) => void;
  report: ReportTarget;
}

export function DebugToolDetail({ tool, form, loadOrder, busy, last, onStart, report }: DetailProps) {
  const block = form.blockReason(tool);
  return (
    <div className="dt-tool">
      <div className="dbg-box-row">
        <span className="dt-tool-title">{tool.title}</span>
        <ToolBadges tool={tool} />
        {tool.needsOutputDir && <span className="dbg-meta">output folder required</span>}
        <button className="sidebar-action-btn" disabled={busy || block !== ''} aria-label={`Run ${tool.title}`}
                title={busy ? 'Another run is active' : block} onClick={() => onStart(tool)}>
          <Play size={12} /> Run
        </button>
      </div>
      <div className="dt-desc">{tool.description}</div>
      {tool.evidence.length > 0 && <div className="dt-desc dbg-meta">{`Evidence: ${tool.evidence.join(', ')}`}</div>}
      {tool.params.map(param => <ParamField key={param.name} tool={tool} param={param} form={form} loadOrder={loadOrder} />)}
      {tool.needsOutputDir && <OutputDirField tool={tool} form={form} />}
      {block && <div className="dbg-hint">{`Run disabled: ${block}`}</div>}
      {last ? <DebugRunView run={last} heading="Last run" report={report} /> : <div className="dbg-hint">Not run yet this session.</div>}
    </div>
  );
}
