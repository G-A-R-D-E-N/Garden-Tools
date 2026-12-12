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
  const [paths, setPaths] = useState<SavedPaths>({ dataFolder: '', mo2Instance: '' });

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
      if (!cancelled) setPaths({ dataFolder, mo2Instance });
    };
    void loadInfo();
    return () => { cancelled = true; };
  }, []);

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
            <section className="loadgame-option">
              <div className="loadgame-option-head">
                <FolderOpen size={18} className="loadgame-icon-mo2" />
                <div>
                  <h3>{t('loadGame.mo2Heading')}</h3>
                  <p>{t('loadGame.mo2Body')}</p>
                </div>
              </div>

              {(mo2Loaded || paths.mo2Instance) && (
                <div className="loadgame-detected" title={paths.mo2Instance || mo2Profile}>
                  {mo2Loaded
                    ? `Active MO2 profile: ${mo2Profile || 'Connected'}`
                    : `Detected MO2: ${paths.mo2Instance}`}
                </div>
              )}

              <div className="loadgame-option-actions">
                <button
                  type="button"
                  className="button button-primary"
                  onClick={() => runAndClose(onBrowseMo2Folder)}
                >
                  {t('loadGame.pickMo2')}
                </button>
                {paths.mo2Instance && (
                  <button
                    type="button"
                    className="button"
                    onClick={() => runAndClose(() => onLoadDetectedMo2(paths.mo2Instance))}
                  >
                    {t('loadGame.useDetectedMo2')}
                  </button>
                )}
              </div>
            </section>

            <section className="loadgame-option">
              <div className="loadgame-option-head">
                <HardDrive size={18} className="loadgame-icon-vanilla" />
                <div>
                  <h3>{t('loadGame.vanillaHeading')}</h3>
                  <p>{t('loadGame.vanillaBody')}</p>
                </div>
              </div>

              {paths.dataFolder && (
                <div className="loadgame-detected" title={paths.dataFolder}>
                  Detected folder: {paths.dataFolder}
                </div>
              )}

              <div className="loadgame-option-actions">
                <button
                  type="button"
                  className="button button-primary"
                  onClick={() => runAndClose(onLoadVanillaCurrent)}
                >
                  {t('loadGame.loadGameData')}
                </button>
                <button
                  type="button"
                  className="button"
                  onClick={() => runAndClose(onBrowseVanillaFolder)}
                >
                  {t('loadGame.pickGameData')}
                </button>
              </div>
            </section>
          </div>
        </div>
      </div>
    </div>
  );
}
