import { useContext, useEffect, useState, type ContextType } from 'react';
import { Download, RefreshCw } from 'lucide-react';
import type {
  InstalledBuildInfo,
  UpdateApplyResult,
  UpdateCheckResult,
  UpdateDownloadResult,
} from '../core/backend';
import { getUpdater } from '../core/backend';
import { bridgeErrorText } from '../core/errors';
import { allUnsavedLabels } from '../core/unsavedWork';
import { DialogContext } from '../core/useDialogs';

interface UpdatesSectionProps {
  autoCheckUpdates: boolean;
  updateRepository: string;
  onAutoCheckChange: (enabled: boolean) => void;
  onRepositoryChange: (repo: string) => void;
  initialUpdateInfo?: UpdateCheckResult | null;
  onUpdateChecked?: (info: UpdateCheckResult) => void;
}

const isPendingEditsError = (err: unknown): boolean =>
  String((err as { message?: string })?.message ?? err ?? '').includes('PluginHasPendingChanges');

type Updater = NonNullable<ReturnType<typeof getUpdater>>;
type Busy = 'idle' | 'checking' | 'downloading' | 'applying';

async function confirmLosingUnsaved(dialogs: ContextType<typeof DialogContext>): Promise<boolean> {
  const labels = allUnsavedLabels();
  if (!labels.length) return true;
  const message = `Restarting to update discards the unsaved ${labels.join(' and ')}.`;
  return dialogs
    ? dialogs.confirm({ title: 'Unsaved edits', message, confirmLabel: 'Restart and install update', cancelLabel: 'Cancel', danger: true })
    : window.confirm(message);
}

async function applyUpdate(updater: Updater, zipPath: string, dialogs: ContextType<typeof DialogContext>): Promise<string | null> {
  if (!await confirmLosingUnsaved(dialogs)) return null;
  try {
    return await updater.ApplyUpdateAndRestart(zipPath, false);
  } catch (err) {
    if (!isPendingEditsError(err)) throw err;
    const confirmMessage = 'You have unsaved plugin edits that will be lost if FO4IDE restarts now. Save your plugins first, or discard them to install the update.';
    const confirmed = dialogs
      ? await dialogs.confirm({
          title: 'Unsaved plugin edits',
          message: confirmMessage,
          confirmLabel: 'Restart and install update',
          cancelLabel: 'Cancel',
          danger: true,
        })
      : window.confirm(confirmMessage);
    return confirmed ? updater.ApplyUpdateAndRestart(zipPath, true) : null;
  }
}

function useUpdater(
  updateRepository: string,
  initialUpdateInfo: UpdateCheckResult | null,
  onUpdateChecked: UpdatesSectionProps['onUpdateChecked'],
) {
  const dialogs = useContext(DialogContext);
  const [installed, setInstalled] = useState<InstalledBuildInfo | null>(null);
  const [manualCheckInfo, setManualCheckInfo] = useState<UpdateCheckResult | null>(null);
  const checkInfo = manualCheckInfo ?? initialUpdateInfo;
  const [busy, setBusy] = useState<Busy>('idle');
  const [message, setMessage] = useState('');

  useEffect(() => {
    let cancelled = false;
    const updater = getUpdater();
    if (!updater?.GetInstalledInfo) return;
    updater.GetInstalledInfo()
      .then(raw => {
        if (!cancelled) setInstalled(JSON.parse(raw) as InstalledBuildInfo);
      })
      .catch(() => {
        if (!cancelled) setInstalled(null);
      });
    return () => { cancelled = true; };
  }, []);

  const handleCheck = async () => {
    const updater = getUpdater();
    if (!updater) {
      setMessage('Updater bridge is unavailable in this session.');
      return;
    }
    setBusy('checking');
    setMessage('Checking GitHub Releases…');
    try {
      const raw = await updater.CheckForUpdates(updateRepository.trim());
      const parsed = JSON.parse(raw) as UpdateCheckResult;
      setManualCheckInfo(parsed);
      onUpdateChecked?.(parsed);
      setMessage(parsed.updateAvailable
        ? `Update available: v${parsed.latestVersion}`
        : `You are up to date (v${parsed.currentVersion}).`);
    } catch (err) {
      const text = bridgeErrorText(err);
      setMessage(text.includes('No update feed is available') ? text : 'Update check failed: ' + text);
    } finally {
      setBusy('idle');
    }
  };

  const handleDownloadAndInstall = async () => {
    const updater = getUpdater();
    if (!updater || !checkInfo) return;
    if (!checkInfo.assetUrl) {
      setMessage('This release is missing a downloadable zip.');
      return;
    }

    setBusy('downloading');
    setMessage('Downloading update and verifying SHA256 checksum…');
    try {
      const dlRaw = await updater.DownloadAndVerifyUpdate(checkInfo.assetUrl, checkInfo.metadataUrl);
      const dl = JSON.parse(dlRaw) as UpdateDownloadResult;

      setBusy('applying');
      setMessage('SHA256 verified. Staging update and preparing restart…');

      const applyRaw = await applyUpdate(updater, dl.stagedZipPath, dialogs);
      if (applyRaw === null) {
        setMessage('Update cancelled. Save your edits before installing.');
        return;
      }

      const applied = JSON.parse(applyRaw) as UpdateApplyResult;
      setMessage(applied.message || (applied.scheduled
        ? 'Update scheduled. FO4IDE will restart shortly.'
        : 'Update was not scheduled.'));
    } catch (err) {
      setMessage('Update failed: ' + bridgeErrorText(err));
    } finally {
      setBusy('idle');
    }
  };

  return { installed, checkInfo, busy, message, handleCheck, handleDownloadAndInstall };
}

export default function UpdatesSection({
  autoCheckUpdates,
  updateRepository,
  onAutoCheckChange,
  onRepositoryChange,
  initialUpdateInfo = null,
  onUpdateChecked,
}: UpdatesSectionProps) {
  const update = useUpdater(updateRepository, initialUpdateInfo, onUpdateChecked);
  const { installed, checkInfo, message } = update;

  return (
    <>
      <BuildMeta installed={installed} checkInfo={checkInfo} />

      <div className="settings-field">
        <div className="settings-field-head">
          <label htmlFor="settings-auto-check-updates">Automatically check for updates on startup</label>
          <input
            id="settings-auto-check-updates"
            type="checkbox"
            checked={autoCheckUpdates}
            onChange={e => onAutoCheckChange(e.target.checked)}
            style={{ width: 'auto', flex: 'none' }}
          />
        </div>
        <span className="settings-hint">
          Checks GitHub Releases (including alpha prereleases) once when FO4IDE opens.
        </span>
      </div>

      <label className="settings-field">
        <span>Release Repository</span>
        <input
          value={updateRepository}
          onChange={e => onRepositoryChange(e.target.value)}
          placeholder="G-A-R-D-E-N/Garden-Tools"
        />
        <span className="settings-hint">GitHub owner/repo used for release checks. Blank uses G-A-R-D-E-N/Garden-Tools. Updates install only from G-A-R-D-E-N/Garden-Tools.</span>
      </label>

      <UpdateButtons update={update} />

      {message && <p className="settings-test" role="status">{message}</p>}

      {checkInfo?.updateAvailable && <ReleaseNotes checkInfo={checkInfo} />}
    </>
  );
}

function BuildMeta({ installed, checkInfo }: { installed: InstalledBuildInfo | null; checkInfo: UpdateCheckResult | null }) {
  const currentVersion = checkInfo?.currentVersion || installed?.currentVersion || 'unknown';
  const radicleAbi = checkInfo?.radicleAbi || installed?.radicleAbi || 'unknown';
  const currentCommit = checkInfo?.currentCommit || installed?.currentCommit || '';
  return (
    <div className="settings-update-meta">
      <div>
        <span className="settings-label">Installed FO4IDE</span>
        <span className="settings-update-val">v{currentVersion}</span>
      </div>
      <div>
        <span className="settings-label">Radicle ABI</span>
        <span className="settings-update-val">{radicleAbi}</span>
      </div>
      {currentCommit && currentCommit !== 'unknown' && (
        <div>
          <span className="settings-label">Commit</span>
          <span className="settings-update-val">{currentCommit.slice(0, 8)}</span>
        </div>
      )}
    </div>
  );
}

function UpdateButtons({ update }: { update: ReturnType<typeof useUpdater> }) {
  const { checkInfo, busy, handleCheck, handleDownloadAndInstall } = update;
  const updaterAvailable = Boolean(getUpdater());
  const canInstall = Boolean(getUpdater()?.DownloadAndVerifyUpdate);
  return (
    <div className="settings-inline">
      <button
        type="button"
        className="settings-btn"
        onClick={handleCheck}
        disabled={!updaterAvailable || busy !== 'idle'}
      >
        <RefreshCw size={13} style={{ marginRight: 6, verticalAlign: '-2px' }} />
        {busy === 'checking' ? 'Checking…' : 'Check for Updates'}
      </button>

      {checkInfo?.updateAvailable && (
        <button
          type="button"
          className="settings-btn primary"
          onClick={handleDownloadAndInstall}
          disabled={!canInstall || busy !== 'idle' || !checkInfo.assetUrl}
          title={canInstall ? undefined : 'Installing updates is not available in this host yet. Download the release from GitHub.'}
        >
          <Download size={13} style={{ marginRight: 6, verticalAlign: '-2px' }} />
          {busy === 'downloading'
            ? 'Downloading…'
            : busy === 'applying'
              ? 'Installing…'
              : 'Download & Install Update'}
        </button>
      )}
    </div>
  );
}

function ReleaseNotes({ checkInfo }: { checkInfo: UpdateCheckResult }) {
  const notesSummary = checkInfo.releaseNotes?.trim() || '';
  return (
    <div className="settings-update-notes">
      <div className="settings-field-head">
        <span className="settings-label">
          Release v{checkInfo.latestVersion}
          {checkInfo.assetName ? ` (${checkInfo.assetName})` : ''}
        </span>
        {checkInfo.releaseUrl && (
          <a
            className="settings-update-link"
            href={checkInfo.releaseUrl}
            target="_blank"
            rel="noreferrer"
          >
            View on GitHub
          </a>
        )}
      </div>
      {notesSummary && <pre className="settings-update-body">{notesSummary}</pre>}
    </div>
  );
}
