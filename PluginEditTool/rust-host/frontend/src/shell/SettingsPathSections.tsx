import { useTranslation } from 'react-i18next';
import { resetToSystemLanguage, setAppLanguage } from '../i18n';
import { detectSystemLanguage, SUPPORTED_LANGUAGES, type SupportedLanguage } from '../i18n/languages';
import PathField from './PathField';
import Section from './SettingsSection';
import { LOCATION_KEY, host, type PathKey, type Settings } from './settingsModel';
import type { SettingsForm } from './useSettingsForm';

const EXE = (name: string) => `${name}|${name}.exe|Executables|*.exe`;

function pathFieldFor({ s, set, detected, browse, browseFile }: SettingsForm) {
  const canBrowseFolder = typeof host()?.BrowseFolder === 'function';
  const canBrowseFile = typeof host()?.BrowseFile === 'function';
  return (k: PathKey, label: string, hint: string, placeholder: string, title: string, filter?: string) => (
    <PathField
      label={label}
      hint={hint}
      value={s?.[k] ?? ''}
      placeholder={placeholder}
      location={detected?.[LOCATION_KEY[k]]}
      onChange={v => set(k, v)}
      onBrowse={filter
        ? (canBrowseFile ? () => browseFile(k, title, filter) : undefined)
        : (canBrowseFolder ? () => browse(k, title) : undefined)}
    />
  );
}

export function LanguageSection() {
  const { t, i18n } = useTranslation();
  return (
    <Section id="language">
      <label className="settings-field">
        <span>{t('settings.languageLabel')}</span>
        <select
          aria-label={t('settings.languageLabel')}
          value={SUPPORTED_LANGUAGES.find(l => l.code === i18n.language)?.code ?? 'en'}
          onChange={e => setAppLanguage(e.target.value as SupportedLanguage)}
        >
          {SUPPORTED_LANGUAGES.map(lang => (
            <option key={lang.code} value={lang.code}>
              {lang.nativeLabel} ({lang.englishLabel})
            </option>
          ))}
        </select>
      </label>
      <p className="settings-hint">{t('settings.languageHint')}</p>
      <div className="settings-inline-actions">
        <button
          type="button"
          className="settings-btn"
          onClick={() => { resetToSystemLanguage(); }}
        >
          {t('common.useSystemLanguage', {
            lang: SUPPORTED_LANGUAGES.find(l => l.code === detectSystemLanguage())?.nativeLabel ?? 'English',
          })}
        </button>
      </div>
    </Section>
  );
}

export function GameSection({ s, form }: { s: Settings; form: SettingsForm }) {
  const { set } = form;
  const pathField = pathFieldFor(form);
  return (
    <Section id="game">
      {pathField('Fallout4Path', 'Fallout 4 Folder', 'Game install folder. Blank auto-detects.',
        'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Fallout 4', 'Choose the Fallout 4 install folder')}
      {pathField('DataFolder', 'Data Folder', 'Vanilla/Data folder used by Load Game / Mods. Blank auto-detects.',
        '', 'Choose the game Data folder to load plugins from')}
      {pathField('Mo2InstancePath', 'MO2 Instance', 'Folder holding mods/ and profiles/. Load Game / Mods remembers it.',
        '', 'Choose the MO2 instance folder (contains mods/ and profiles/)')}
      <div className="settings-field">
        <div className="settings-field-head">
          <label htmlFor="settings-read-large">Read large plugins into memory</label>
          <input
            id="settings-read-large"
            type="checkbox"
            checked={!!s.ReadLargePluginsIntoMemory}
            onChange={e => set('ReadLargePluginsIntoMemory', e.target.checked as never)}
            style={{ width: 'auto', flex: 'none' }}
          />
        </div>
        <span className="settings-hint">
          Saved with your settings only: no plugin load or save reads it yet, so turning it on changes nothing. Off by default.
        </span>
      </div>
    </Section>
  );
}

export function OutputSection({ s, form }: { s: Settings; form: SettingsForm }) {
  const { set, browse } = form;
  const pathField = pathFieldFor(form);
  const canBrowseFolder = typeof host()?.BrowseFolder === 'function';
  return (
    <Section id="output">
      <div className="settings-field">
        <div className="settings-field-head"><label htmlFor="settings-output-folder">Output Folder</label></div>
        <div className="settings-input-row">
          <input id="settings-output-folder" value={s.OutputFolder} onChange={e => set('OutputFolder', e.target.value)} />
          {canBrowseFolder && (
            <button className="settings-btn" onClick={() => browse('OutputFolder', 'Choose output folder for AI-authored plugins')}>Browse</button>
          )}
        </div>
        <span className="settings-hint">Where AI-authored plugins are written.</span>
      </div>
      {pathField('NewPluginFolder', 'New Plugin Folder',
        'Where create_plugin writes new plugins. Full path outside the Data folder; blank uses the MO2 mods folder.',
        '…\\mods\\FO4IDE New Plugins', 'Choose the folder new plugins are created in')}
      {pathField('PrevisOutputFolder', 'Previs Output Folder',
        'Where generated previs files are written. Blank uses the game Data folder.',
        '…\\mods\\FO4IDE Previs', 'Choose the folder generated previs files are written to')}
    </Section>
  );
}

export function ToolSection({ form }: { form: SettingsForm }) {
  const pathField = pathFieldFor(form);
  return (
    <Section id="tools">
      {pathField('Archive2Path', 'Archive2', 'Blank auto-detects from the Fallout 4 or Creation Kit install.',
        '…\\Tools\\Archive2\\Archive2.exe', 'Select Archive2.exe', EXE('Archive2'))}
      {pathField('PapyrusCompilerPath', 'Papyrus Compiler', 'Blank auto-detects from the Fallout 4 install.',
        '…\\Papyrus Compiler\\PapyrusCompiler.exe', 'Select PapyrusCompiler.exe', EXE('PapyrusCompiler'))}
      {pathField('FfmpegPath', 'FFmpeg', 'Blank uses the bundled copy next to the exe.',
        '…\\ffmpeg.exe', 'Select ffmpeg.exe', EXE('ffmpeg'))}
      {pathField('XwmaEncodePath', 'xWMAEncode', 'Blank uses the bundled copy next to the exe.',
        '…\\xWMAEncode.exe', 'Select xWMAEncode.exe', EXE('xWMAEncode'))}
      {pathField('PronunciationDictionaryPath', 'Pronunciation dictionary', 'Optional CMUdict-format file used for LIP timing. Blank uses the bundled CMU Pronouncing Dictionary.',
        '…\\cmudict.dict', 'Select a pronunciation dictionary', 'Pronunciation dictionary|*.dict;*.txt|All files|*.*')}
      {pathField('ImageUpscalerPath', 'Image Upscaler', 'Your own upscaler program for Image Tools. None is included.',
        '…\\chaiNNer.exe', 'Select the image upscaler program', 'Programs (*.exe;*.bat;*.cmd)|*.exe;*.bat;*.cmd|All files|*.*')}
      {pathField('CkWikiPath', 'Creation Kit Wiki', 'Offline wiki mirror. Blank uses the copy bundled with the app.',
        '…\\Creation Kit Wiki\\fallout4', 'Select the offline Creation Kit Wiki mirror folder')}
    </Section>
  );
}
