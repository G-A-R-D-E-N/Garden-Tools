import {
  AlertTriangle,
  CheckCircle2,
  Cpu,
  FileWarning,
  Layers,
  MapPin,
  ShieldAlert,
  User,
} from 'lucide-react';
import type { SaveAnalysis } from '../../core/hosts/save';
import { formatBytes, stringTableSeverity } from './saveClient';
import type { InspectorTab } from './saveClient';

interface SaveHealthDashboardProps {
  analysis: SaveAnalysis;
  onSelectTab: (tab: InspectorTab) => void;
}

export default function SaveHealthDashboard({
  analysis,
  onSelectTab,
}: SaveHealthDashboardProps) {
  const { header, health, f4se } = analysis;
  const pct = Math.min(100, Math.max(0, health.stringTableUsageRatio * 100));
  const severity = stringTableSeverity(health.stringTableUsageRatio, health.stringTableBloated);
  const allMissingPlugins = [...health.missingPlugins, ...health.missingLightPlugins];

  return (
    <section className="save-dashboard" aria-label="Save health dashboard">
      <div className="save-meta-row">
        <div className="save-meta-identity">
          <span className="save-meta-item save-meta-player">
            <User size={15} />
            <strong>{header.playerName || 'Unknown Player'}</strong>
          </span>
          <span className="save-meta-badge">Lvl {header.playerLevel}</span>
          <span className="save-meta-item">
            <MapPin size={14} />
            <span>{header.location || 'Unknown Location'}</span>
          </span>
          <span className="save-meta-muted">Save #{header.saveNumber}</span>
          {header.playtime && (
            <span className="save-meta-muted">Playtime {header.playtime}</span>
          )}
          <span className="save-meta-muted">{formatBytes(analysis.fileSize)}</span>
        </div>

        <div className="save-meta-badges">
          <span
            className={`save-cosave-badge save-cosave-${f4se.status}`}
            title={
              f4se.status === 'valid'
                ? `F4SE v${f4se.version}, ${f4se.pluginCount} plugin(s), ${f4se.chunkCount} chunk(s)`
                : f4se.status === 'corrupt'
                  ? 'Companion .f4se co-save failed validation'
                  : 'No companion .f4se co-save found beside this .fos file'
            }
          >
            {f4se.status === 'valid' && <CheckCircle2 size={13} />}
            {f4se.status === 'corrupt' && <AlertTriangle size={13} />}
            {f4se.status === 'missing' && <FileWarning size={13} />}
            <span>
              .f4se Co-Save: {f4se.status === 'valid'
                ? `Valid (${f4se.pluginCount} plugins)`
                : f4se.status === 'corrupt'
                  ? 'Corrupt'
                  : 'None'}
            </span>
          </span>
        </div>
      </div>

      <div className="save-bloat-card">
        <div className="save-bloat-header">
          <span className="save-bloat-title">
            Papyrus String Table Usage
            {health.stringTableBloated && (
              <span className="save-tag save-tag-danger">BLOATED</span>
            )}
          </span>
          <span className="save-bloat-numbers">
            {health.stringTableCount.toLocaleString()} / {health.stringTableCap.toLocaleString()} ({pct.toFixed(1)}%)
          </span>
        </div>
        <div
          className="save-progress-track"
          role="progressbar"
          aria-label="String table bloat"
          aria-valuenow={health.stringTableCount}
          aria-valuemin={0}
          aria-valuemax={health.stringTableCap}
        >
          <div
            className={`save-progress-fill save-progress-${severity}`}
            style={{ width: `${pct.toFixed(2)}%` }}
          />
        </div>
      </div>

      {allMissingPlugins.length > 0 && (
        <div className="save-missing-bar" role="status">
          <div className="save-missing-label">
            <ShieldAlert size={14} />
            <span>Missing Plugins ({allMissingPlugins.length}):</span>
          </div>
          <div className="save-missing-list">
            {allMissingPlugins.map((pluginName) => (
              <button
                key={pluginName}
                type="button"
                className="save-missing-chip"
                onClick={() => onSelectTab('plugins')}
                title="View in Plugins tab"
              >
                {pluginName}
              </button>
            ))}
          </div>
        </div>
      )}

      <div className="save-kpi-grid">
        <button
          type="button"
          className={`save-kpi-card ${health.unattachedInstanceCount > 0 ? 'save-kpi-warn' : ''}`}
          onClick={() => onSelectTab('scripts')}
        >
          <div className="save-kpi-label">
            <AlertTriangle size={14} />
            <span>Unattached Instances</span>
          </div>
          <div className="save-kpi-value">{health.unattachedInstanceCount.toLocaleString()}</div>
          <div className="save-kpi-sub">of {health.scriptInstanceCount.toLocaleString()} instances</div>
        </button>

        <button
          type="button"
          className={`save-kpi-card ${health.undefinedElementCount > 0 ? 'save-kpi-warn' : ''}`}
          onClick={() => onSelectTab('scripts')}
        >
          <div className="save-kpi-label">
            <FileWarning size={14} />
            <span>Undefined Elements</span>
          </div>
          <div className="save-kpi-value">{health.undefinedElementCount.toLocaleString()}</div>
          <div className="save-kpi-sub">{health.scriptDefCount.toLocaleString()} script defs</div>
        </button>

        <button
          type="button"
          className={`save-kpi-card ${health.activeThreadCount > 0 ? 'save-kpi-info' : ''}`}
          onClick={() => onSelectTab('threads')}
        >
          <div className="save-kpi-label">
            <Cpu size={14} />
            <span>Active Threads</span>
          </div>
          <div className="save-kpi-value">{health.activeThreadCount.toLocaleString()}</div>
          <div className="save-kpi-sub">Papyrus VM stacks</div>
        </button>

        <button
          type="button"
          className={`save-kpi-card ${health.orphanChangeFormCount > 0 ? 'save-kpi-danger' : ''}`}
          onClick={() => onSelectTab('changeForms')}
        >
          <div className="save-kpi-label">
            <Layers size={14} />
            <span>Orphan ChangeForms</span>
          </div>
          <div className="save-kpi-value">{health.orphanChangeFormCount.toLocaleString()}</div>
          <div className="save-kpi-sub">of {health.changeFormCount.toLocaleString()} forms</div>
        </button>
      </div>
    </section>
  );
}
