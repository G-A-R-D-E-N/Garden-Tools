import { AlertTriangle } from 'lucide-react';
import type { CrashAnalysis, CrashAsset, CrashFinding, CrashObjectRef } from '../../core/backend';
import { STATUS_TEXT, formIdText } from './crashReportText';

const KIND_TEXT: Record<CrashAnalysis['modules'][number]['kind'], string> = {
  game: 'game',
  f4sePlugin: 'F4SE plugin',
  system: 'system',
  graphicsWrapper: 'graphics wrapper in the game folder',
  other: 'other',
};

function objectText(object: CrashObjectRef): string {
  const parts = [object.section, object.location, object.type, object.name].filter(Boolean).join(' ');
  const file = object.file ? ` in ${object.file}` : '';
  const modified = object.modifiedBy && object.modifiedBy.length > 0 ? `, modified by ${object.modifiedBy.join(', ')}` : '';
  return parts + file + modified;
}

function objectTitle(object: CrashObjectRef): string {
  const lines = [`line ${object.line}`];
  if (object.flags) lines.push(`flags ${object.flags}`);
  if (object.scripts && object.scripts.length > 0) lines.push(`scripts: ${object.scripts.join(', ')}`);
  return lines.join('\n');
}

function Where({ objects }: { objects: CrashObjectRef[] }) {
  if (objects.length === 0) return null;
  const first = objects[0];
  return <span className="crashlog-where" title={objectTitle(first)}>{objectText(first)}{objects.length > 1 ? ` (+${objects.length - 1})` : ''}</span>;
}

function FindingRow({ finding }: { finding: CrashFinding }) {
  return (
    <div className={`crashlog-finding crashlog-sev-${finding.severity}`}>
      <div className="crashlog-finding-title"><AlertTriangle size={13} /> {finding.title}: <b>{finding.subject}</b></div>
      <div className="crashlog-hint">{finding.explanation}</div>
    </div>
  );
}

function isMesh(asset: CrashAsset): boolean {
  return /\.nif$/i.test(asset.path);
}

export function SuspectSection({ findings }: { findings: CrashFinding[] }) {
  return (
    <div className="crashlog-section">
      <div className="crashlog-head">Suspects ({findings.length})</div>
      {findings.length === 0 && <div className="crashlog-hint">Nothing in the log matched a known pattern.</div>}
      {findings.map((finding, index) => <FindingRow key={finding.heuristic + finding.subject + index} finding={finding} />)}
    </div>
  );
}

export function FindingSections({ result }: { result: CrashAnalysis }) {
  const signatures = result.signatures ?? [];
  return (
    <>
      <div className="crashlog-section">
        <div className="crashlog-head">Known crash signatures ({signatures.length})</div>
        {signatures.length === 0 && <div className="crashlog-hint">No known crash signature matched this log.</div>}
        {signatures.length > 0 && <div className="crashlog-hint">These point at likely causes; none of them is proof on its own.</div>}
        {signatures.map((finding, index) => <FindingRow key={finding.heuristic + index} finding={finding} />)}
      </div>

      <SuspectSection findings={result.findings} />

      <div className="crashlog-section">
        <div className="crashlog-head">Modules in the call stack</div>
        {result.modules.map(suspect => (
          <div key={suspect.name} className="crashlog-row">
            <b>{suspect.name}</b> <span className="crashlog-tag">{KIND_TEXT[suspect.kind] ?? suspect.kind}</span>
            {suspect.crashModule && <span className="crashlog-tag crashlog-tag-bad">crash module</span>}
            <span className="crashlog-where">{suspect.frames} frames</span>
          </div>
        ))}
      </div>
    </>
  );
}

export function RecordSection({ records, onOpenRecord }: { records: CrashAnalysis['formIds']; onOpenRecord?: (formKey: string, plugin: string) => void }) {
  return (
    <div className="crashlog-section">
      <div className="crashlog-head">Records ({records.length})</div>
      {records.length === 0 && <div className="crashlog-hint">No FormIDs in the dump.</div>}
      {records.map(id => (
        <div key={id.raw} className="crashlog-row">
          {id.status === 'resolved' && onOpenRecord ? (
            <button className="crashlog-link" onClick={() => onOpenRecord(id.formKey, id.winnerPlugin)}>{id.formKey}</button>
          ) : (
            <code>{id.formKey || formIdText(id.raw)}</code>
          )}
          {id.signature && <span className="crashlog-tag">{id.signature}</span>}
          {id.editorId && <span>{id.editorId}</span>}
          {id.deleted && <span className="crashlog-tag crashlog-tag-bad">deleted</span>}
          <span className="crashlog-where">{STATUS_TEXT[id.status]}{id.status === 'resolved' && id.overrideCount > 0 ? `, ${id.overrideCount} overrides, wins: ${id.winnerPlugin}` : ''}</span>
          <Where objects={id.objects} />
        </div>
      ))}
    </div>
  );
}

interface AssetProps {
  result: CrashAnalysis;
  openMesh?: (asset: CrashAsset) => Promise<void>;
}

export function AssetSection({ result, openMesh }: AssetProps) {
  const meshes = result.assets.filter(isMesh);
  const textures = result.assets.filter(asset => !isMesh(asset));
  return (
    <div className="crashlog-section">
      <div className="crashlog-head">Meshes and textures ({result.assets.length})</div>
      {result.assets.length > 0 && !result.assetsChecked && (
        <div className="crashlog-hint">The data folders are not loaded, so these paths were not checked.</div>
      )}
      {meshes.map(asset => (
        <div key={asset.path} className="crashlog-row">
          {asset.status === 'resolved' && openMesh ? (
            <button className="crashlog-link" onClick={() => void openMesh(asset)}>{asset.path}</button>
          ) : (
            <code>{asset.path}</code>
          )}
          <span className={`crashlog-tag ${asset.status === 'missing' ? 'crashlog-tag-bad' : ''}`}>{asset.status}</span>
          <Where objects={asset.objects} />
        </div>
      ))}
      {textures.map(asset => (
        <div key={asset.path} className="crashlog-row">
          <code>{asset.path}</code>
          <span className={`crashlog-tag ${asset.status === 'missing' ? 'crashlog-tag-bad' : ''}`}>{asset.status}</span>
          <Where objects={asset.objects} />
        </div>
      ))}
    </div>
  );
}

export function PluginDiffSection({ diff }: { diff: CrashAnalysis['pluginDiff'] | undefined }) {
  if (!diff) return null;
  return (
    <div className="crashlog-section">
      <div className="crashlog-head">Plugins: log vs current load order</div>
      {diff.missingNow.length === 0 && diff.addedSince.length === 0 && diff.reordered.length === 0 && (
        <div className="crashlog-hint">The load order matches the log.</div>
      )}
      {diff.missingNow.length > 0 && <div className="crashlog-row"><b>In the log, not loaded now ({diff.missingNow.length})</b> {diff.missingNow.join(', ')}</div>}
      {diff.addedSince.length > 0 && <div className="crashlog-row"><b>Loaded now, not in the log ({diff.addedSince.length})</b> {diff.addedSince.join(', ')}</div>}
      {diff.reordered.length > 0 && <div className="crashlog-row"><b>Moved ({diff.reordered.length})</b> {diff.reordered.join(', ')}</div>}
    </div>
  );
}
