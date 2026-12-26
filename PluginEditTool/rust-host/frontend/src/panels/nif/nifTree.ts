export interface TreeField { key: string; label: string; type: string; value: unknown; }
export interface TreeBlock { id: number; type: string; name: string; group: string; cat: string; fields: TreeField[]; }
export interface NifTree { fo4: boolean; file: string; source?: string; blocks: TreeBlock[]; }
