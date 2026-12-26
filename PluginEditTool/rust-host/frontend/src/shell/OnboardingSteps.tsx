import {
  AlertCircle,
  Boxes,
  CheckCircle2,
  Code2,
  FolderOpen,
  HardDrive,
  Layers,
  Map as MapIcon,
  Search,
  Settings as SettingsIcon,
  ShieldCheck,
  Sparkles,
} from 'lucide-react';
import { useTranslation } from 'react-i18next';
import type { TourStep } from './tourSteps';

export interface DetectedPaths {
  dataFolder: string;
  mo2Instance: string;
}

export interface OnboardingErrorBannerProps {
  errorStr?: string;
  onClearError?: () => void;
}

export function OnboardingErrorBanner({ errorStr, onClearError }: OnboardingErrorBannerProps) {
  const { t } = useTranslation();
  if (!errorStr) return null;
  return (
    <div className="onboard-error" role="alert">
      <AlertCircle size={16} className="onboard-error-icon" />
      <span className="onboard-error-text">{errorStr}</span>
      {onClearError && (
        <button
          type="button"
          className="button"
          onClick={onClearError}
          aria-label={t('tour.dismissError')}
        >
          {t('tour.dismiss')}
        </button>
      )}
    </div>
  );
}

interface WelcomeSetupProps {
  step: TourStep;
  stepAction?: string;
  hasDirectLoaders: boolean;
  environmentReady: boolean;
  mo2Loaded: boolean;
  mo2Profile?: string;
  loadedPluginCount: number;
  paths: DetectedPaths;
  busyChoice: string;
  runLoader: (id: string, fn?: () => Promise<void> | void) => Promise<void>;
  onAction?: (kind: NonNullable<TourStep['actionKind']>) => void;
  onLoadVanillaCurrent?: () => Promise<void> | void;
  onBrowseVanillaFolder?: () => Promise<void> | void;
  onBrowseMo2Folder?: () => Promise<void> | void;
  onLoadDetectedMo2?: (path: string) => Promise<void> | void;
}

function WelcomeSetupStep({
  step,
  stepAction,
  hasDirectLoaders,
  environmentReady,
  mo2Loaded,
  mo2Profile,
  loadedPluginCount,
  paths,
  busyChoice,
  runLoader,
  onAction,
  onLoadVanillaCurrent,
  onBrowseVanillaFolder,
  onBrowseMo2Folder,
  onLoadDetectedMo2,
}: WelcomeSetupProps) {
  const { t } = useTranslation();
  const loadingText = t('tour.loading');
  const connectedText = mo2Loaded
    ? t('tour.connectedMo2', { profile: mo2Profile || t('tour.activeProfile'), count: loadedPluginCount })
    : t('tour.connectedVanilla', { count: loadedPluginCount });

  return (
    <div className="onboard-setup-area">
      {environmentReady && (
        <div className="onboard-connected-banner">
          <CheckCircle2 size={16} />
          <span>{connectedText}</span>
        </div>
      )}

      {hasDirectLoaders ? (
        <div className="onboard-location-grid">
          <section className="onboard-location-card">
            <div className="onboard-location-head">
              <FolderOpen size={18} className="onboard-icon-mo2" />
              <div>
                <h3>{t('loadGame.mo2Heading')}</h3>
                <p>{t('loadGame.mo2Body')}</p>
              </div>
            </div>
            {paths.mo2Instance && (
              <div className="onboard-detected-path" title={paths.mo2Instance}>{paths.mo2Instance}</div>
            )}
            <div className="onboard-location-actions">
              {paths.mo2Instance && onLoadDetectedMo2 && (
                <button
                  type="button"
                  className="button button-primary"
                  disabled={busyChoice !== ''}
                  onClick={() => void runLoader('mo2-detected', () => onLoadDetectedMo2(paths.mo2Instance))}
                >
                  {busyChoice === 'mo2-detected' ? loadingText : t('loadGame.useDetectedMo2')}
                </button>
              )}
              <button
                type="button"
                className={paths.mo2Instance ? 'button' : 'button button-primary'}
                disabled={busyChoice !== ''}
                onClick={() => void runLoader('mo2-browse', onBrowseMo2Folder)}
              >
                {busyChoice === 'mo2-browse' ? loadingText : t('loadGame.pickMo2')}
              </button>
            </div>
          </section>

          <section className="onboard-location-card">
            <div className="onboard-location-head">
              <HardDrive size={18} className="onboard-icon-vanilla" />
              <div>
                <h3>{t('loadGame.vanillaHeading')}</h3>
                <p>{t('loadGame.vanillaBody')}</p>
              </div>
            </div>
            {paths.dataFolder && (
              <div className="onboard-detected-path" title={paths.dataFolder}>{paths.dataFolder}</div>
            )}
            <div className="onboard-location-actions">
              {paths.dataFolder && (
                <button
                  type="button"
                  className="button button-primary"
                  disabled={busyChoice !== ''}
                  onClick={() => void runLoader('vanilla-current', onLoadVanillaCurrent)}
                >
                  {busyChoice === 'vanilla-current' ? loadingText : t('loadGame.loadGameData')}
                </button>
              )}
              <button
                type="button"
                className={paths.dataFolder ? 'button' : 'button button-primary'}
                disabled={busyChoice !== ''}
                onClick={() => void runLoader('vanilla-browse', onBrowseVanillaFolder)}
              >
                {busyChoice === 'vanilla-browse' ? loadingText : t('loadGame.pickGameData')}
              </button>
            </div>
          </section>
        </div>
      ) : (
        step.actionKind && stepAction && onAction && (
          <div className="onboard-inline-action">
            <button type="button" className="button button-primary" onClick={() => onAction(step.actionKind!)}>
              {stepAction}
            </button>
          </div>
        )
      )}
    </div>
  );
}

function QuickSearchStep() {
  const { t } = useTranslation();
  return (
    <div className="onboard-feature-list">
      <div className="onboard-feature-row">
        <Search size={17} className="onboard-feature-icon" />
        <div>
          <strong>{t('tour.features.searchTitle')}</strong>
          <p>{t('tour.features.searchBody')}</p>
        </div>
      </div>
      <div className="onboard-feature-row">
        <Layers size={17} className="onboard-feature-icon" />
        <div>
          <strong>{t('tour.features.tabsTitle')}</strong>
          <p>{t('tour.features.tabsBody')}</p>
        </div>
      </div>
      <div className="onboard-feature-row">
        <ShieldCheck size={17} className="onboard-feature-icon" />
        <div>
          <strong>{t('tour.features.safeEditTitle')}</strong>
          <p>{t('tour.features.safeEditBody')}</p>
        </div>
      </div>
    </div>
  );
}

function WorkspacesStep() {
  const { t } = useTranslation();
  return (
    <div className="onboard-pillar-grid">
      <div className="onboard-pillar">
        <Layers size={17} className="onboard-feature-icon" />
        <strong>{t('tour.pillars.recordsTitle')}</strong>
        <p>{t('tour.pillars.recordsBody')}</p>
      </div>
      <div className="onboard-pillar">
        <MapIcon size={17} className="onboard-feature-icon" />
        <strong>{t('tour.pillars.cellTitle')}</strong>
        <p>{t('tour.pillars.cellBody')}</p>
      </div>
      <div className="onboard-pillar">
        <Boxes size={17} className="onboard-feature-icon" />
        <strong>{t('tour.pillars.assetsTitle')}</strong>
        <p>{t('tour.pillars.assetsBody')}</p>
      </div>
      <div className="onboard-pillar">
        <Code2 size={17} className="onboard-feature-icon" />
        <strong>{t('tour.pillars.scriptingTitle')}</strong>
        <p>{t('tour.pillars.scriptingBody')}</p>
      </div>
    </div>
  );
}

function SettingsFinishStep({
  step,
  stepAction,
  onAction,
}: {
  step: TourStep;
  stepAction?: string;
  onAction?: (kind: NonNullable<TourStep['actionKind']>) => void;
}) {
  const { t } = useTranslation();
  return (
    <div className="onboard-ready-area">
      <div className="onboard-feature-row">
        <Sparkles size={17} className="onboard-feature-icon" />
        <div>
          <strong>{t('tour.features.aiMcpTitle')}</strong>
          <p>{t('tour.features.aiMcpBody')}</p>
        </div>
      </div>
      {step.actionKind && stepAction && onAction && (
        <div className="onboard-inline-action">
          <button type="button" className="button" onClick={() => onAction(step.actionKind!)}>
            <SettingsIcon size={14} /> {stepAction}
          </button>
        </div>
      )}
    </div>
  );
}

export type OnboardingStepBodyProps = WelcomeSetupProps;

export default function OnboardingStepBody(props: OnboardingStepBodyProps) {
  if (props.step.id === 'welcome-setup') return <WelcomeSetupStep {...props} />;
  if (props.step.id === 'quick-search') return <QuickSearchStep />;
  if (props.step.id === 'workspaces') return <WorkspacesStep />;
  if (props.step.id === 'settings-finish') {
    return <SettingsFinishStep step={props.step} stepAction={props.stepAction} onAction={props.onAction} />;
  }
  return null;
}
