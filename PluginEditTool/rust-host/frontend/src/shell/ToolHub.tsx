import { useMemo, useState, type CSSProperties } from 'react';
import { Compass, FolderOpen, Layers3, Search, Sparkles } from 'lucide-react';
import { useTranslation } from 'react-i18next';
import '../i18n';
import {
  filterToolItems,
  toolsByCategory,
  type ToolCategoryId,
  type TopMenuItemId,
  type WorkbenchTabId,
} from './shellNav';
import { categoryAccentCss, renderToolIcon } from './toolIcons';
import CommunityLink from './CommunityLink';
import './ToolHub.css';

export interface ToolHubProps {
  debugChecksOn: boolean;
  openTabs: readonly WorkbenchTabId[];
  pluginCount: number;
  totalRecords: number;
  mo2Loaded: boolean;
  mo2Profile?: string;
  onSelectMenu: (id: TopMenuItemId) => void;
  onOpenLoadGame: () => void;
  onOpenRecords: () => void;
  onStartTour: () => void;
  onShowWelcome?: () => void;
  errorStr?: string;
  onClearError?: () => void;
}

export default function ToolHub({
  debugChecksOn,
  openTabs,
  pluginCount,
  totalRecords,
  mo2Loaded,
  mo2Profile,
  onSelectMenu,
  onOpenLoadGame,
  onOpenRecords,
  onStartTour,
  onShowWelcome,
  errorStr,
  onClearError,
}: ToolHubProps) {
  const { t } = useTranslation();
  const [selectedCategory, setSelectedCategory] = useState<'all' | ToolCategoryId>('all');
  const [filterText, setFilterText] = useState('');

  const groups = useMemo(() => {
    const base = toolsByCategory(debugChecksOn);
    const matching = new Set(filterToolItems(filterText, debugChecksOn).map(i => i.id));
    return base
      .filter(group => selectedCategory === 'all' || group.category.id === selectedCategory)
      .map(group => ({
        category: group.category,
        items: group.items.filter(item => matching.has(item.id)),
      }))
      .filter(group => group.items.length > 0);
  }, [debugChecksOn, filterText, selectedCategory]);

  const categories = useMemo(() => toolsByCategory(debugChecksOn).map(g => g.category), [debugChecksOn]);

  return (
    <div className="toolhub" aria-label="FO4IDE Tool Hub">
      <div className="toolhub-inner">
        <ToolHubHero pluginCount={pluginCount} totalRecords={totalRecords} mo2Loaded={mo2Loaded} mo2Profile={mo2Profile}
          onOpenLoadGame={onOpenLoadGame} onOpenRecords={onOpenRecords} onStartTour={onStartTour}
          onShowWelcome={onShowWelcome} />

        {errorStr && (
          <div className="toolhub-error" role="alert">
            <span>{errorStr}</span>
            {onClearError && (
              <button type="button" className="button" onClick={onClearError} aria-label="Dismiss error">
                Dismiss
              </button>
            )}
          </div>
        )}

        <div className="toolhub-controls">
          <div className="toolhub-pills" role="group" aria-label="Filter tool categories">
            <button
              type="button"
              className={`toolhub-pill ${selectedCategory === 'all' ? 'active' : ''}`}
              aria-pressed={selectedCategory === 'all'}
              onClick={() => setSelectedCategory('all')}
            >
              {t('toolhub.allTools')}
            </button>
            {categories.map(cat => (
              <button
                key={cat.id}
                type="button"
                className={`toolhub-pill ${selectedCategory === cat.id ? 'active' : ''}`}
                aria-pressed={selectedCategory === cat.id}
                style={{ '--cat-accent': categoryAccentCss(cat.id) } as CSSProperties}
                onClick={() => setSelectedCategory(cat.id)}
              >
                <span className="toolhub-pill-dot" aria-hidden="true" />
                <span>{cat.label}</span>
              </button>
            ))}
          </div>

          <label className="toolhub-filter-input">
            <Search size={14} className="toolhub-filter-icon" />
            <input
              type="text"
              value={filterText}
              onChange={e => setFilterText(e.target.value)}
              placeholder="Filter tools..."
              aria-label="Filter tools"
            />
          </label>
        </div>

        <div className="toolhub-sections">
          {groups.length === 0 ? (
            <div className="toolhub-empty">No tools match &ldquo;{filterText}&rdquo;.</div>
          ) : (
            groups.map(({ category, items }) => (
              <ToolSection key={category.id} category={category} items={items} openTabs={openTabs} onSelectMenu={onSelectMenu} />
            ))
          )}
        </div>
      </div>
    </div>
  );
}

function ToolHubHero({ pluginCount, totalRecords, mo2Loaded, mo2Profile, onOpenLoadGame, onOpenRecords, onStartTour, onShowWelcome }: Pick<ToolHubProps,
  'pluginCount' | 'totalRecords' | 'mo2Loaded' | 'mo2Profile' | 'onOpenLoadGame' | 'onOpenRecords' | 'onStartTour' | 'onShowWelcome'>) {
  const { t } = useTranslation();
  return (
    <section className="toolhub-hero">
      <div className="toolhub-hero-copy">
        <div className="toolhub-kicker">
          <Sparkles size={13} />
          <span>{t('toolhub.kicker')}</span>
        </div>
        <h1>FO4IDE</h1>
        <p className="toolhub-subtitle">
          {t('toolhub.subtitle')}
        </p>
        <div className="toolhub-metrics" aria-label="Environment summary">
          <span className="toolhub-metric">
            <strong>{pluginCount}</strong> {t('toolhub.plugins')}
          </span>
          {totalRecords > 0 && (
            <span className="toolhub-metric">
              <strong>{totalRecords.toLocaleString()}</strong> {t('toolhub.records')}
            </span>
          )}
          <span className={`toolhub-metric ${mo2Loaded ? 'on' : ''}`}>
            {mo2Loaded ? `MO2: ${mo2Profile || 'Connected'}` : t('toolhub.standaloneGameData')}
          </span>
        </div>
      </div>

      <div className="toolhub-hero-actions">
        <button
          type="button"
          className="button button-primary"
          data-tour="load-game"
          onClick={onOpenLoadGame}
        >
          <FolderOpen size={14} />
          <span>{t('toolhub.loadGameMods')}</span>
        </button>
        <button type="button" className="button" onClick={onOpenRecords}>
          <Layers3 size={14} />
          <span>{t('toolhub.browseRecords')}</span>
        </button>
        <button type="button" className="button" onClick={onStartTour}>
          <Compass size={14} />
          <span>{t('toolhub.guidedTour')}</span>
        </button>
      </div>

      <CommunityLink onAbout={onShowWelcome} />
    </section>
  );
}

type ToolGroup = ReturnType<typeof toolsByCategory>[number];

function ToolSection({ category, items, openTabs, onSelectMenu }: ToolGroup & Pick<ToolHubProps, 'openTabs' | 'onSelectMenu'>) {
  return (
    <section
      className="toolhub-section"
      style={{ '--cat-accent': categoryAccentCss(category.id) } as CSSProperties}
    >
      <header className="toolhub-section-head">
        <div className="toolhub-section-title">
          <span className="toolhub-section-dot" aria-hidden="true" />
          <h2>{category.label}</h2>
        </div>
        <p>{category.description}</p>
      </header>

      <div className="toolhub-grid">
        {items.map(item => {
          const isOpen = item.id !== 'home' && item.id !== 'settings' && openTabs.includes(item.id);
          return (
            <button
              key={item.id}
              type="button"
              className={`toolhub-card ${isOpen ? 'open' : ''}`}
              title={item.title}
              onClick={() => onSelectMenu(item.id)}
            >
              <div className="toolhub-card-top">
                <span className="toolhub-card-icon" aria-hidden="true">
                  {renderToolIcon(item.id, 17)}
                </span>
                {isOpen && <span className="toolhub-open-badge">Open</span>}
              </div>
              <div className="toolhub-card-body">
                <span className="toolhub-card-name">{item.label}</span>
                <span className="toolhub-card-desc">{item.shortDesc}</span>
              </div>
            </button>
          );
        })}
      </div>
    </section>
  );
}
