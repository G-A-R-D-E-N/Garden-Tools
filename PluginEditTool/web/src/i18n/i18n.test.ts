import { afterEach, beforeEach, describe, expect, it } from 'vitest';
import i18n, { resetToSystemLanguage, setAppLanguage } from './index';
import {
  detectSystemLanguage,
  LANGUAGE_STORAGE_KEY,
  normalizeLocaleTag,
  resolveInitialLanguage,
  toFallout4StringsCode,
} from './languages';

beforeEach(() => {
  localStorage.clear();
  setAppLanguage('en');
  localStorage.clear();
});

afterEach(() => {
  localStorage.clear();
  setAppLanguage('en');
});

describe('i18n system language detection and switching', () => {
  it('normalizes OS locale tags to supported Fallout 4 languages', () => {
    expect(normalizeLocaleTag('de-DE')).toBe('de');
    expect(normalizeLocaleTag('es-MX')).toBe('es');
    expect(normalizeLocaleTag('fr-CA')).toBe('fr');
    expect(normalizeLocaleTag('pt-BR')).toBe('pt-BR');
    expect(normalizeLocaleTag('pt-PT')).toBe('pt-BR');
    expect(normalizeLocaleTag('zh-Hans-CN')).toBe('zh-CN');
    expect(normalizeLocaleTag('ja-JP')).toBe('ja');
    expect(normalizeLocaleTag('ru-RU')).toBe('ru');
    expect(normalizeLocaleTag('pl-PL')).toBe('pl');
    expect(normalizeLocaleTag('it-IT')).toBe('it');
    expect(normalizeLocaleTag('sv-SE')).toBeNull();
  });

  it('detects the first supported language from navigator.languages and falls back to en', () => {
    expect(detectSystemLanguage(['sv-SE', 'de-AT', 'en-US'])).toBe('de');
    expect(detectSystemLanguage(['ja-JP'])).toBe('ja');
    expect(detectSystemLanguage(['sv-SE', 'nb-NO'], 'fi-FI')).toBe('en');
  });

  it('prefers saved user language over system detection and maps to Fallout 4 string codes', () => {
    setAppLanguage('pt-BR');
    expect(localStorage.getItem(LANGUAGE_STORAGE_KEY)).toBe('pt-BR');
    expect(resolveInitialLanguage()).toBe('pt-BR');
    expect(document.documentElement.lang).toBe('pt-BR');
    expect(i18n.language).toBe('pt-BR');
    expect(toFallout4StringsCode('pt-BR')).toBe('ptbr');
    expect(toFallout4StringsCode('zh-CN')).toBe('cn');

    resetToSystemLanguage();
    expect(localStorage.getItem(LANGUAGE_STORAGE_KEY)).toBeNull();
  });
});
