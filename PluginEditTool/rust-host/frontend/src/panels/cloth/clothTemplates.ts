import type { ClothTemplate } from './clothClient';

const STORAGE_KEY = 'fo4ide.clothTemplates';

export function loadTemplates(): Record<string, ClothTemplate> {
  try {
    const parsed = JSON.parse(localStorage.getItem(STORAGE_KEY) ?? '{}') as unknown;
    return parsed && typeof parsed === 'object' ? parsed as Record<string, ClothTemplate> : {};
  } catch {
    return {};
  }
}

export function storeTemplate(name: string, template: ClothTemplate): Record<string, ClothTemplate> {
  const next = { ...loadTemplates(), [name]: template };
  localStorage.setItem(STORAGE_KEY, JSON.stringify(next));
  return next;
}
