import { BRANCH_TYPES } from './packageData';

export interface ProcedureNode {
  index: number;
  container: boolean;
  branchType: number;
  name: string;
  conditionCount: number;
  children: number[];
  flags?: number;
  leafFlags?: number;
}

export interface ProcedureTree { decoded: boolean; version: number; template?: string; nodes: ProcedureNode[] }

export function parseProcedure(raw: unknown): ProcedureTree {
  const value = (typeof raw === 'string' ? JSON.parse(raw) : raw) as Partial<ProcedureTree> | null;
  return {
    decoded: value?.decoded === true, version: value?.version ?? 0, template: value?.template,
    nodes: Array.isArray(value?.nodes) ? value.nodes : [],
  };
}

export function rootsOf(tree: ProcedureTree): number[] {
  const child = new Set(tree.nodes.flatMap(n => n.children));
  return tree.nodes.filter(n => !child.has(n.index)).map(n => n.index);
}

export function nodeLabel(node: ProcedureNode): string {
  if (!node.container) return node.name || 'Step';
  return BRANCH_TYPES[node.branchType] ?? `Branch ${node.branchType}`;
}
