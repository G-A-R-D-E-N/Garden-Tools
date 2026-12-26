import { useState } from 'react';
import { FolderOpen, Sparkles } from 'lucide-react';
import type { InspectorTab } from './saveClient';
import SaveHealthDashboard from './SaveHealthDashboard';
import SaveInspectorTabs from './SaveInspectorTabs';
import { CleanControls, CleanReportBanner, SaveToolbar } from './SaveCleanerSections';
import { useSaveCleaner } from './useSaveCleaner';
import './SaveCleanerPanel.css';

interface SaveCleanerPanelProps {
  initialPath?: string;
}

export default function SaveCleanerPanel({ initialPath = '' }: SaveCleanerPanelProps) {
  const cleaner = useSaveCleaner(initialPath);
  const [activeTab, setActiveTab] = useState<InspectorTab>('scripts');
  const { analysis, busy, error, cleanReport, handleBrowse } = cleaner;

  return (
    <div className="save-cleaner-panel">
      <SaveToolbar cleaner={cleaner} />

      {error && (
        <div className="save-banner save-banner-error" role="alert">
          <span>{error}</span>
        </div>
      )}

      {cleanReport && <CleanReportBanner cleanReport={cleanReport} />}

      {!analysis ? (
        <div className="save-empty-state">
          <Sparkles size={36} className="save-empty-icon" />
          <h3>Inspect &amp; Clean Fallout 4 Saves Natively</h3>
          <p>
            Open any <code>.fos</code> save file to audit Papyrus string table usage,
            spot missing MO2 plugins, inspect active VM threads and globals, and safely clean
            unattached instances with automatic <code>.bak</code> backups.
          </p>
          <button
            type="button"
            className="button button-primary save-btn-icon"
            disabled={busy}
            onClick={() => void handleBrowse()}
          >
            <FolderOpen size={15} />
            <span>Choose Save File (.fos)</span>
          </button>
        </div>
      ) : (
        <div className="save-content">
          <SaveHealthDashboard analysis={analysis} onSelectTab={setActiveTab} />

          <CleanControls cleaner={cleaner} />

          <SaveInspectorTabs
            analysis={analysis}
            activeTab={activeTab}
            onTabChange={setActiveTab}
            terminatedThreadIds={cleaner.terminatedThreadIds}
            onToggleTerminateThread={cleaner.handleToggleTerminateThread}
            onTerminateThreadNow={(threadId) => void cleaner.handleTerminateThreadNow(threadId)}
            editedGlobals={cleaner.editedGlobals}
            onEditGlobal={cleaner.handleEditGlobal}
            onResetGlobal={cleaner.handleResetGlobal}
            busy={busy}
          />
        </div>
      )}
    </div>
  );
}
