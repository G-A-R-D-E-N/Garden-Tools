import { useTranslation } from 'react-i18next';
import { useAssistantPrefs } from './prefs';

export default function AssistantSettings() {
  const { t } = useTranslation();
  const [prefs, setPrefs] = useAssistantPrefs();
  return (
    <>
      <div className="settings-field">
        <div className="settings-field-head">
          <label htmlFor="settings-assistant-visible">{t('assistant.settingShow')}</label>
          <input id="settings-assistant-visible" type="checkbox" checked={prefs.visible}
            onChange={e => setPrefs({ visible: e.target.checked })} style={{ width: 'auto', flex: 'none' }} />
        </div>
      </div>
      <div className="settings-field">
        <div className="settings-field-head">
          <label htmlFor="settings-assistant-ai">{t('assistant.settingUseAi')}</label>
          <input id="settings-assistant-ai" type="checkbox" checked={prefs.useAi}
            onChange={e => setPrefs({ useAi: e.target.checked })} style={{ width: 'auto', flex: 'none' }} />
        </div>
        <span className="settings-hint">{t('assistant.settingHint')}</span>
      </div>
    </>
  );
}
