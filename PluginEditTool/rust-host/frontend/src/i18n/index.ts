import i18n from 'i18next';
import { initReactI18next } from 'react-i18next';
import en from '../locales/en.json';
import de from '../locales/de.json';
import es from '../locales/es.json';
import fr from '../locales/fr.json';
import it from '../locales/it.json';
import pl from '../locales/pl.json';
import ptBR from '../locales/pt-BR.json';
import ru from '../locales/ru.json';
import ja from '../locales/ja.json';
import zhCN from '../locales/zh-CN.json';
import {
  detectSystemLanguage,
  LANGUAGE_STORAGE_KEY,
  resolveInitialLanguage,
  type SupportedLanguage,
} from './languages';

export const resources = {
  en: { translation: en },
  de: { translation: de },
  es: { translation: es },
  fr: { translation: fr },
  it: { translation: it },
  pl: { translation: pl },
  'pt-BR': { translation: ptBR },
  ru: { translation: ru },
  ja: { translation: ja },
  'zh-CN': { translation: zhCN },
} as const;

const initialLang = resolveInitialLanguage();

void i18n
  .use(initReactI18next)
  .init({
    resources,
    lng: initialLang,
    fallbackLng: 'en',
    interpolation: { escapeValue: false },
  });

if (typeof document !== 'undefined') {
  document.documentElement.lang = initialLang;
}

export function setAppLanguage(lang: SupportedLanguage): void {
  try {
    localStorage.setItem(LANGUAGE_STORAGE_KEY, lang);
  } catch {
    void 0;
  }
  if (typeof document !== 'undefined') {
    document.documentElement.lang = lang;
  }
  void i18n.changeLanguage(lang);
}

export function resetToSystemLanguage(): SupportedLanguage {
  try {
    localStorage.removeItem(LANGUAGE_STORAGE_KEY);
  } catch {
    void 0;
  }
  const detected = detectSystemLanguage();
  if (typeof document !== 'undefined') {
    document.documentElement.lang = detected;
  }
  void i18n.changeLanguage(detected);
  return detected;
}

export default i18n;
