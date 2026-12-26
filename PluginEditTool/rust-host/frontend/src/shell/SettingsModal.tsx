import { useEffect } from 'react';
import { X } from 'lucide-react';
import './SettingsModal.css';
import type { UpdateCheckResult } from '../core/backend';
import PapyrusImportsEditor from './PapyrusImportsEditor';
import UpdatesSection from './UpdatesSection';
import SettingsAiSection from './SettingsAiSection';
import { GameSection, LanguageSection, OutputSection, ToolSection } from './SettingsPathSections';
import Section from './SettingsSection';
import { SECTIONS, host, jumpToSection } from './settingsModel';
import { useCliTools } from './useCliTools';
import { useSettingsForm } from './useSettingsForm';

interface SettingsModalProps {
  onClose: () => void;
  initialSection?: string;
  initialUpdateInfo?: UpdateCheckResult | null;
  onUpdateChecked?: (info: UpdateCheckResult) => void;
}

export default function SettingsModal({
  onClose,
  initialSection,
  initialUpdateInfo = null,
  onUpdateChecked,
}: SettingsModalProps) {
  const form = useSettingsForm();
  const { s, setS, status, set, save, autoDetectAll, addImport, detectSummary } = form;
  const cli = useCliTools(s);
  const canDetect = !!host()?.DetectToolLocations;
  const canBrowseFolder = typeof host()?.BrowseFolder === 'function';

  useEffect(() => {
    if (s && initialSection) jumpToSection(initialSection);
  }, [s, initialSection]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose(); };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [onClose]);

  return (
    <div className="settings-overlay" onClick={onClose}>
      <div className="settings-modal" onClick={e => e.stopPropagation()}>
        <div className="settings-header">
          <h2>Settings</h2>
          <div className="settings-header-actions">
            {detectSummary && <span className="settings-summary">{detectSummary}</span>}
            <button className="settings-btn" onClick={autoDetectAll} disabled={!canDetect}
              title={canDetect ? 'Find the game, MO2 and tool locations automatically' : 'Auto-detect is not available in this build'}>
              Auto-Detect All
            </button>
            <button className="settings-close" onClick={onClose} title="Close"><X size={18} /></button>
          </div>
        </div>

        {!s ? (
          <div className="settings-body"><p className="settings-status">{status || 'Loading…'}</p></div>
        ) : (
          <>
            <div className="settings-layout">
              <nav className="settings-nav">
                {SECTIONS.map(x => (
                  <button key={x.id} className="settings-nav-item" onClick={() => jumpToSection(x.id)}>{x.title}</button>
                ))}
              </nav>

              <div className="settings-body">
                <LanguageSection />
                <SettingsAiSection s={s} form={form} cli={cli} />
                <GameSection s={s} form={form} />
                <OutputSection s={s} form={form} />
                <ToolSection form={form} />

                <Section id="papyrus">
                  <PapyrusImportsEditor value={s.PapyrusBaseImports} onChange={v => set('PapyrusBaseImports', v)} onAdd={canBrowseFolder ? addImport : undefined} />
                </Section>

                <Section id="updates">
                  <UpdatesSection
                    autoCheckUpdates={s.AutoCheckUpdates ?? true}
                    updateRepository={s.UpdateRepository ?? ''}
                    onAutoCheckChange={enabled => setS(prev => (prev ? { ...prev, AutoCheckUpdates: enabled } : prev))}
                    onRepositoryChange={repo => set('UpdateRepository', repo)}
                    initialUpdateInfo={initialUpdateInfo}
                    onUpdateChecked={onUpdateChecked}
                  />
                </Section>
              </div>
            </div>

            <div className="settings-footer">
              <span className="settings-status">{status}</span>
              <div className="settings-actions">
                <button className="settings-btn" onClick={onClose}>Cancel</button>
                <button className="settings-btn primary" onClick={save}>Save</button>
              </div>
            </div>
          </>
        )}
      </div>
    </div>
  );
}
