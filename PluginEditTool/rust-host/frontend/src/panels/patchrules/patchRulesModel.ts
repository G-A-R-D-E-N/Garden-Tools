export type ActionKind = 'multiply' | 'set' | 'add_keyword' | 'remove_keyword' | 'add_leveled_entry' | 'rename';
export type CompareOp = '==' | '!=' | '<' | '<=' | '>' | '>=' | 'contains';
export type RenameTarget = 'editor_id' | 'name';

export interface PatchCondition { field: string; op: CompareOp; value: string }

export interface PatchAction {
  kind: ActionKind;
  field: string;
  value: string;
  level: number;
  count: number;
  target: RenameTarget;
  pattern: string;
  find: string;
}

export interface PatchRule {
  name: string;
  types: string;
  plugins: string;
  editorIdRegex: string;
  hasKeywords: string;
  lacksKeywords: string;
  conditions: PatchCondition[];
  actions: PatchAction[];
}

export interface PatchRuleSet { name: string; rules: PatchRule[] }

export interface PreviewRow {
  formKey: string;
  editorId: string;
  signature: string;
  plugin: string;
  rule: string;
  field: string;
  oldValue: string;
  newValue: string;
}

export interface PreviewSkip { formKey: string; editorId: string; rule: string; reason: string }

export interface PatchPreview {
  recordsMatched: number;
  changeCount: number;
  unchanged: number;
  skippedCount: number;
  truncated: boolean;
  rows: PreviewRow[];
  skipped: PreviewSkip[];
}

export const ACTION_KINDS: ReadonlyArray<{ kind: ActionKind; label: string }> = [
  { kind: 'multiply', label: 'Multiply a number' },
  { kind: 'set', label: 'Set a number' },
  { kind: 'add_keyword', label: 'Add keyword' },
  { kind: 'remove_keyword', label: 'Remove keyword' },
  { kind: 'add_leveled_entry', label: 'Add leveled list entry' },
  { kind: 'rename', label: 'Rename' },
];

export const COMPARE_OPS: readonly CompareOp[] = ['==', '!=', '<', '<=', '>', '>=', 'contains'];

export const FIELD_PRESETS: ReadonlyArray<{ label: string; path: string }> = [
  { label: 'Weapon damage', path: 'WEAP\\BaseDamage' },
  { label: 'Weapon value', path: 'WEAP\\Value' },
  { label: 'Weapon weight', path: 'WEAP\\Weight' },
  { label: 'Armor rating', path: 'ARMO\\ArmorRating' },
  { label: 'Armor value', path: 'ARMO\\Value' },
  { label: 'Armor weight', path: 'ARMO\\Weight' },
];

export const SAVED_SETS_KEY = 'fo4ide.patchRules.sets';

export const blankAction = (kind: ActionKind = 'multiply'): PatchAction => ({
  kind, field: '', value: '', level: 1, count: 1, target: 'editor_id', pattern: '', find: '',
});

export const blankCondition = (): PatchCondition => ({ field: '', op: '>', value: '' });

export const blankRule = (): PatchRule => ({
  name: 'New rule', types: '', plugins: '', editorIdRegex: '', hasKeywords: '', lacksKeywords: '',
  conditions: [], actions: [blankAction()],
});

export const blankRuleSet = (): PatchRuleSet => ({ name: 'My rules', rules: [blankRule()] });

export const splitList = (text: string): string[] =>
  text.split(/[,\n]/).map(part => part.trim()).filter(part => part.length > 0);

const asText = (value: unknown): string => (typeof value === 'string' ? value : value == null ? '' : String(value));
const asList = (value: unknown): string => (Array.isArray(value) ? value.map(asText).join(', ') : '');
const asSmall = (value: unknown): number => {
  const n = Number(value);
  return Number.isInteger(n) && n >= 1 && n <= 65535 ? n : 1;
};

const isKind = (value: string): value is ActionKind => ACTION_KINDS.some(k => k.kind === value);
const isOp = (value: string): value is CompareOp => (COMPARE_OPS as readonly string[]).includes(value);

export function toRuleSetJson(set: PatchRuleSet): string {
  return JSON.stringify({
    version: 1,
    name: set.name,
    rules: set.rules.map(rule => ({
      name: rule.name,
      filter: {
        types: splitList(rule.types).map(t => t.toUpperCase()),
        plugins: splitList(rule.plugins),
        editorIdRegex: rule.editorIdRegex,
        hasKeywords: splitList(rule.hasKeywords),
        lacksKeywords: splitList(rule.lacksKeywords),
        conditions: rule.conditions.map(c => ({ field: c.field.trim(), op: c.op, value: c.value })),
      },
      actions: rule.actions.map(a => ({
        kind: a.kind, field: a.field.trim(), value: a.value.trim(), level: a.level, count: a.count,
        target: a.target, pattern: a.pattern, find: a.find,
      })),
    })),
  }, null, 2);
}

export function fromRuleSetJson(text: string): PatchRuleSet {
  const root = JSON.parse(text) as { name?: unknown; rules?: unknown };
  if (!root || typeof root !== 'object' || !Array.isArray(root.rules)) throw new Error('A rule set needs a "rules" array.');
  const rules = (root.rules as Array<Record<string, unknown>>).map((raw, index): PatchRule => {
    const filter = (raw.filter ?? {}) as Record<string, unknown>;
    const conditions = Array.isArray(filter.conditions) ? filter.conditions as Array<Record<string, unknown>> : [];
    const actions = Array.isArray(raw.actions) ? raw.actions as Array<Record<string, unknown>> : [];
    return {
      name: asText(raw.name) || `Rule ${index + 1}`,
      types: asList(filter.types),
      plugins: asList(filter.plugins),
      editorIdRegex: asText(filter.editorIdRegex),
      hasKeywords: asList(filter.hasKeywords),
      lacksKeywords: asList(filter.lacksKeywords),
      conditions: conditions.map(c => ({
        field: asText(c.field), op: isOp(asText(c.op)) ? asText(c.op) as CompareOp : '==', value: asText(c.value),
      })),
      actions: actions.map(a => {
        const kind = asText(a.kind);
        return {
          kind: isKind(kind) ? kind : 'multiply',
          field: asText(a.field), value: asText(a.value), level: asSmall(a.level), count: asSmall(a.count),
          target: asText(a.target) === 'name' ? 'name' : 'editor_id',
          pattern: asText(a.pattern), find: asText(a.find),
        };
      }),
    };
  });
  return { name: asText(root.name) || 'My rules', rules };
}

export function parsePreview(raw: unknown): PatchPreview {
  const data = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<PatchPreview> | null;
  if (!data || typeof data !== 'object' || !Array.isArray(data.rows)) throw new Error('Unexpected preview answer.');
  return {
    recordsMatched: Number(data.recordsMatched ?? 0),
    changeCount: Number(data.changeCount ?? data.rows.length),
    unchanged: Number(data.unchanged ?? 0),
    skippedCount: Number(data.skippedCount ?? 0),
    truncated: data.truncated === true,
    rows: data.rows,
    skipped: Array.isArray(data.skipped) ? data.skipped : [],
  };
}

export function ruleProblem(set: PatchRuleSet): string | null {
  if (set.rules.length === 0) return 'Add at least one rule.';
  for (const rule of set.rules) {
    if (splitList(rule.types).length === 0) return `Rule "${rule.name}": choose at least one record type (for example WEAP).`;
    if (rule.actions.length === 0) return `Rule "${rule.name}": add at least one action.`;
  }
  return null;
}

export function loadSavedSets(): PatchRuleSet[] {
  try {
    const raw = JSON.parse(localStorage.getItem(SAVED_SETS_KEY) ?? '[]') as unknown;
    if (!Array.isArray(raw)) return [];
    return raw.map(item => fromRuleSetJson(JSON.stringify(item)));
  } catch {
    return [];
  }
}

export function storeSavedSets(sets: PatchRuleSet[]): void {
  localStorage.setItem(SAVED_SETS_KEY, JSON.stringify(sets.map(set => JSON.parse(toRuleSetJson(set)) as unknown)));
}
