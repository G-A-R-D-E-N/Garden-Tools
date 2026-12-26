export type PluginKind = 'master' | 'plugin' | 'light';

export interface ActivePlugin {
  Name: string; Kind: PluginKind; LoadOrder: number; Editable: boolean; Localized: boolean; Size: number; Pending?: boolean; Master?: boolean;
}
export interface RecordTypeEntry { Type: string; FriendlyName: string; Count: number; }
export interface BreadcrumbNode { Kind: string; Label: string; FormKey: string; }
export interface RecordDetails {
  FormKey: string; FormId: string; EditorId: string; Signature: string; ClassName: string;
  BaseForm: string; BaseFormKey: string; File: string; Winner: string; OverrideCount: number;
}
export interface PluginMatrixRow {
  Plugin: string; LoadOrder: number; Kind: PluginKind; Changes?: number; Conflicts?: number;
  IsOverride: boolean; IsWinner: boolean; LastModified?: string;
}
export interface Dependency {
  Kind: 'link' | 'missing'; FormKey: string; EditorId: string; Type: string; Plugin: string;
}
export interface HistoryEntry {
  Plugin: string; LoadOrder: number; Action: string; ChangedFields: number; LastModified: string;
}
export interface LoadOrderSummary {
  TotalRecords: number; PluginCount: number; Plugins: string[];
}

export type EntryOp = 'add' | 'set' | 'remove';
export type NpcList = 'factions' | 'perks' | 'inventory';
export type FactionList = 'relations' | 'ranks';
export type LeveledListExtra = { owner: string | null; globalOrRank: number; itemCondition: number };
export type LeveledListEntry = {
  level: number; item: string | null; count: number; chanceNone: number; extra: LeveledListExtra | null;
};
export type LeveledList = {
  formKey: string; chanceNone: number; maxCount: number; flags: number;
  useGlobal: string | null; epicLootChance: string | null; entries: LeveledListEntry[];
};
export type NpcFaction = { faction: string | null; rank: number };
export type NpcPerk = { perk: string | null; rank: number };
export type NpcInventoryExtra = { owner: string | null; globalOrRank: number; condition: number };
export type NpcInventoryItem = { item: string | null; count: number; extra: NpcInventoryExtra | null };
export type NpcRecord = { formKey: string; factions: NpcFaction[]; perks: NpcPerk[]; inventory: NpcInventoryItem[] };
export type FactionReaction = 'neutral' | 'enemy' | 'ally' | 'friendly';
export type FactionRelation = { faction: string | null; modifier: number; reaction: FactionReaction };
export type LocalizedTitle = string | { stringId: number } | { rawId: string } | null;
export type FactionRank = { number: number; maleTitle: LocalizedTitle; femaleTitle: LocalizedTitle; hasInsignia: boolean };
export type FactionRecord = { formKey: string; relations: FactionRelation[]; ranks: FactionRank[] };
export type WeaponDamageType = { type: string | null; amount: number; curveTable: string | null };
export type MagicEffectEntry = { index: number; effect: string | null; magnitude: number; area: number; duration: number };
export type MagicEffectList = { formKey: string; count: number; effects: MagicEffectEntry[] };
export type WeaponDamageTypes = { formKey: string; damageTypes: WeaponDamageType[] };
export const TYPED_RECORD_TYPES = ['LVLI', 'LVLN', 'LVSP', 'NPC_', 'FACT', 'WEAP', 'SPEL', 'ALCH', 'ENCH', 'INGR'];
