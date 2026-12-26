import { useEffect, useState } from 'react';
import { FolderOpen, HardDrive, Layers, X } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import '../i18n';
import type { DetectedToolLocations } from '../core/backend';
import './LoadGameModal.css';

export interface LoadGameModalProps {
  onClose: () => void;
  onLoadVanillaCurrent: () => Promise<void> | void;
  onBrowseVanillaFolder: () => Promise<void> | void;
  onBrowseMo2Folder: () => Promise<void> | void;
  onLoadDetectedMo2: (path: string) => Promise<void> | void;
  mo2Loaded: boolean;
  mo2Profile?: string;
}

interface SavedPaths {
  dataFolder: string;
  mo2Instance: string;
}

function useSavedPaths() {
  const [paths, setPaths] = useState<SavedPaths>({ dataFolder: '', mo2Instance: '' });
  const [manualMo2, setManualMo2] = useState('');
  const [manualData, setManualData] = useState('');
  useEffect(() => {
    let cancelled = false;
    const loadInfo = async () => {
      const sHost = window.chrome?.webview?.hostObjects?.settings;
      if (!sHost) return;
      let dataFolder = '';
      let mo2Instance = '';
      try {
        const raw = await sHost.GetSettings();
        const parsed = JSON.parse(raw) as { DataFolder?: string; Fallout4Path?: string; Mo2InstancePath?: string };
        dataFolder = parsed.DataFolder || parsed.Fallout4Path || '';
        mo2Instance = parsed.Mo2InstancePath || '';
      } catch {
        void 0;
      }
      if (sHost.DetectToolLocations) {
        try {
          const det = JSON.parse(await sHost.DetectToolLocations()) as DetectedToolLocations;
          if (!dataFolder) dataFolder = det.dataFolder?.effective || det.dataFolder?.detected || det.fallout4Path?.detected || '';
          if (!mo2Instance) mo2Instance = det.mo2Instance?.effective || det.mo2Instance?.detected || '';
        } catch {
          void 0;
        }
      }
      if (!cancelled) {
        setPaths({ dataFolder, mo2Instance });
        setManualMo2(prev => prev || mo2Instance);
        setManualData(prev => prev || dataFolder);
      }
    };
    void loadInfo();
    return () => { cancelled = true; };
  }, []);

  return { paths, manualMo2, setManualMo2, manualData, setManualData };
}

async function saveDataFolder(trimmed: string) {
  const sHost = window.chrome?.webview?.hostObjects?.settings;
  if (sHost?.SaveSettings) {
    let parsed: Record<string, unknown> = {};
    if (sHost.GetSettings) {
      try { parsed = JSON.parse(await sHost.GetSettings()) as Record<string, unknown>; } catch { parsed = {}; }
    }
    const sep = trimmed.includes('\\') ? '\\' : '/';
    if (/[\\/]data$/i.test(trimmed)) {
      parsed.DataFolder = trimmed;
    } else {
      parsed.Fallout4Path = trimmed;
      parsed.DataFolder = `${trimmed}${sep}Data`;
    }
    await sHost.SaveSettings(JSON.stringify(parsed));
  }
}

export default function LoadGameModal({
  onClose,
  onLoadVanillaCurrent,
  onBrowseVanillaFolder,
  onBrowseMo2Folder,
  onLoadDetectedMo2,
  mo2Loaded,
  mo2Profile,
}: LoadGameModalProps) {
  const { t } = useTranslation();
  const { paths, manualMo2, setManualMo2, manualData, setManualData } = useSavedPaths();

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onClose();
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onClose]);

  const runAndClose = (fn: () => Promise<void> | void) => {
    onClose();
    void fn();
  };

  const saveAndLoadManualData = async () => {
    const trimmed = manualData.trim().replace(/[\\/]+$/, '');
    if (!trimmed) return;
    await saveDataFolder(trimmed);
    await onLoadVanillaCurrent();
  };

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div
        className="papyrus-modal glass-panel loadgame-modal"
        role="dialog"
        aria-modal="true"
        aria-label={t('loadGame.dialogLabel')}
        onClick={e => e.stopPropagation()}
      >
        <div className="papyrus-header">
          <span className="papyrus-title">
            <Layers size={15} /> {t('loadGame.dialogLabel')}
          </span>
          <button type="button" className="papyrus-close" onClick={onClose} title={t('common.close')} aria-label={t('common.close')}>
            <X size={16} />
          </button>
        </div>

        <div className="loadgame-body">
          <p className="loadgame-intro">
            {t('loadGame.intro')}
          </p>

          <div className="loadgame-options">
            <Mo2Option paths={paths} manual={manualMo2} setManual={setManualMo2} loaded={mo2Loaded} profile={mo2Profile}
              onBrowse={() => runAndClose(onBrowseMo2Folder)} onUse={path => runAndClose(() => onLoadDetectedMo2(path))} />
            <VanillaOption dataFolder={paths.dataFolder} manual={manualData} setManual={setManualData}
              onLoad={() => runAndClose(onLoadVanillaCurrent)} onBrowse={() => runAndClose(onBrowseVanillaFolder)}
              onUseManual={() => runAndClose(saveAndLoadManualData)} />
          </div>
        </div>
      </div>
    </div>
  );
}

function Mo2Option({ paths, manual, setManual, loaded, profile, onBrowse, onUse }: {
  paths: SavedPaths;
  manual: string;
  setManual: (value: string) => void;
  loaded: boolean;
  profile?: string;
  onBrowse: () => void;
  onUse: (path: string) => void;
}) {
  const { t } = useTranslation();
  const canBrowseMo2 = typeof window.chrome?.webview?.hostObjects?.appInterop?.BrowseForMo2Folder === 'function';

  return (
    <section className="loadgame-option">
      <div className="loadgame-option-head">
        <FolderOpen size={18} className="loadgame-icon-mo2" />
        <div>
          <h3>{t('loadGame.mo2Heading')}</h3>
          <p>{t('loadGame.mo2Body')}</p>
        </div>
      </div>

      {(loaded || paths.mo2Instance) && (
        <div className="loadgame-detected" title={paths.mo2Instance || profile}>
          {loaded
            ? `Active MO2 profile: ${profile || 'Connected'}`
            : `Detected MO2: ${paths.mo2Instance}`}
        </div>
      )}

      <div className="loadgame-option-actions">
        {canBrowseMo2 ? (
          <button
            type="button"
            className="button button-primary"
            onClick={onBrowse}
          >
            {t('loadGame.pickMo2')}
          </button>
        ) : (
          <>
            <input
              type="text"
              value={manual}
              onChange={e => setManual(e.target.value)}
              placeholder="Path to Mod Organizer 2 instance folder"
              aria-label="Mod Organizer 2 instance folder path"
            />
            <button
              type="button"
              className="button button-primary"
              disabled={!manual.trim()}
              onClick={() => onUse(manual.trim())}
            >
              {t('loadGame.useDetectedMo2')}
            </button>
          </>
        )}
        {canBrowseMo2 && paths.mo2Instance && (
          <button
            type="button"
            className="button"
            onClick={() => onUse(paths.mo2Instance)}
          >
            {t('loadGame.useDetectedMo2')}
          </button>
        )}
      </div>
    </section>
  );
}

function VanillaOption({ dataFolder, manual, setManual, onLoad, onBrowse, onUseManual }: {
  dataFolder: string;
  manual: string;
  setManual: (value: string) => void;
  onLoad: () => void;
  onBrowse: () => void;
  onUseManual: () => void;
}) {
  const { t } = useTranslation();
  const canBrowseFolder = typeof window.chrome?.webview?.hostObjects?.settings?.BrowseFolder === 'function';

  return (
    <section className="loadgame-option">
      <div className="loadgame-option-head">
        <HardDrive size={18} className="loadgame-icon-vanilla" />
        <div>
          <h3>{t('loadGame.vanillaHeading')}</h3>
          <p>{t('loadGame.vanillaBody')}</p>
        </div>
      </div>

      {dataFolder && (
        <div className="loadgame-detected" title={dataFolder}>
          Detected folder: {dataFolder}
        </div>
      )}

      <div className="loadgame-option-actions">
        <button
          type="button"
          className="button button-primary"
          onClick={onLoad}
        >
          {t('loadGame.loadGameData')}
        </button>
        {canBrowseFolder ? (
          <button
            type="button"
            className="button"
            onClick={onBrowse}
          >
            {t('loadGame.pickGameData')}
          </button>
        ) : (
          <>
            <input
              type="text"
              value={manual}
              onChange={e => setManual(e.target.value)}
              placeholder="Path to Fallout 4 game or Data folder"
              aria-label="Fallout 4 game or Data folder path"
            />
            <button
              type="button"
              className="button"
              disabled={!manual.trim()}
              onClick={onUseManual}
            >
              Use Folder Path
            </button>
          </>
        )}
      </div>
    </section>
  );
}
