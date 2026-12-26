export const LANGUAGE_STORAGE_KEY = 'fo4ide.language';

export interface LanguageOption {
  readonly code: SupportedLanguage;
  readonly nativeLabel: string;
  readonly englishLabel: string;
  readonly fo4StringsCode: string;
}

export type SupportedLanguage =
  | 'en'
  | 'de'
  | 'es'
  | 'fr'
  | 'it'
  | 'pl'
  | 'pt-BR'
  | 'ru'
  | 'ja'
  | 'zh-CN';

export const SUPPORTED_LANGUAGES: readonly LanguageOption[] = [
  { code: 'en', nativeLabel: 'English', englishLabel: 'English', fo4StringsCode: 'en' },
  { code: 'de', nativeLabel: 'Deutsch', englishLabel: 'German', fo4StringsCode: 'de' },
  { code: 'es', nativeLabel: 'Español', englishLabel: 'Spanish', fo4StringsCode: 'es' },
  { code: 'fr', nativeLabel: 'Français', englishLabel: 'French', fo4StringsCode: 'fr' },
  { code: 'it', nativeLabel: 'Italiano', englishLabel: 'Italian', fo4StringsCode: 'it' },
  { code: 'pl', nativeLabel: 'Polski', englishLabel: 'Polish', fo4StringsCode: 'pl' },
  { code: 'pt-BR', nativeLabel: 'Português (Brasil)', englishLabel: 'Portuguese (Brazil)', fo4StringsCode: 'ptbr' },
  { code: 'ru', nativeLabel: 'Русский', englishLabel: 'Russian', fo4StringsCode: 'ru' },
  { code: 'ja', nativeLabel: '日本語', englishLabel: 'Japanese', fo4StringsCode: 'ja' },
  { code: 'zh-CN', nativeLabel: '简体中文', englishLabel: 'Chinese (Simplified)', fo4StringsCode: 'cn' },
];

const SUPPORTED_SET = new Set<string>(SUPPORTED_LANGUAGES.map(l => l.code));

export function normalizeLocaleTag(tag: string | undefined | null): SupportedLanguage | null {
  if (!tag) return null;
  const trimmed = tag.trim();
  if (!trimmed) return null;
  if (SUPPORTED_SET.has(trimmed)) return trimmed as SupportedLanguage;

  const lower = trimmed.toLowerCase().replace(/_/g, '-');
  if (lower.startsWith('pt')) return 'pt-BR';
  if (lower.startsWith('zh')) return 'zh-CN';

  const base = lower.split('-')[0];
  if (SUPPORTED_SET.has(base)) return base as SupportedLanguage;
  return null;
}

export function detectSystemLanguage(
  navigatorLanguages?: readonly string[],
  navigatorLanguage?: string,
): SupportedLanguage {
  const candidates: string[] = [];
  if (navigatorLanguages && navigatorLanguages.length > 0) {
    candidates.push(...navigatorLanguages);
  } else if (typeof navigator !== 'undefined' && Array.isArray(navigator.languages)) {
    candidates.push(...navigator.languages);
  }
  const single = navigatorLanguage ?? (typeof navigator !== 'undefined' ? navigator.language : undefined);
  if (single) candidates.push(single);

  for (const tag of candidates) {
    const matched = normalizeLocaleTag(tag);
    if (matched) return matched;
  }
  return 'en';
}

export function getSavedLanguage(): SupportedLanguage | null {
  try {
    return normalizeLocaleTag(localStorage.getItem(LANGUAGE_STORAGE_KEY));
  } catch {
    return null;
  }
}

export function resolveInitialLanguage(): SupportedLanguage {
  return getSavedLanguage() ?? detectSystemLanguage();
}

export function toFallout4StringsCode(lang: SupportedLanguage): string {
  return SUPPORTED_LANGUAGES.find(l => l.code === lang)?.fo4StringsCode ?? 'en';
}

/** The strings-table language chosen in the Localization panel, else the UI language's. */
export function stringsLanguage(): string {
  return localStorage.getItem('localization.language') ?? toFallout4StringsCode(resolveInitialLanguage());
}
