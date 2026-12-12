import type { HkxAuthoringModel, HkxAuthoringState } from './behaviorAuthoringClient';

export type BgsNodeFamily = 'stateMachine' | 'blender' | 'clip' | 'modifier' | 'selector' | 'other';

export interface BgsLayoutNode {
  index: number;
  name: string;
  className: string;
  subtitle: string;
  family: BgsNodeFamily;
  column: number;
  row: number;
  x: number;
  y: number;
  width: number;
  height: number;
  hasError: boolean;
}

export interface BgsLayoutEdge {
  id: string;
  from: number;
  to: number;
  label: string;
  family: BgsNodeFamily;
}

export interface BgsGraphLayout {
  nodes: BgsLayoutNode[];
  nodeByIndex: Map<number, BgsLayoutNode>;
  edges: BgsLayoutEdge[];
  width: number;
  height: number;
  classCount: number;
}

export const BGS_NODE_WIDTH = 204;
export const BGS_NODE_HEIGHT = 54;
export const BGS_COL_GAP = 64;
export const BGS_ROW_GAP = 14;
export const BGS_PADDING = 36;

export function classifyNodeFamily(className: string, kind: number): BgsNodeFamily {
  const lower = className.toLowerCase();
  if (kind === 1 || lower.includes('statemachine')) return 'stateMachine';
  if (kind === 3 || lower.includes('clipgenerator')) return 'clip';
  if (lower.includes('selector')) return 'selector';
  if (kind === 2 || lower.includes('blender')) return 'blender';
  if (lower.includes('modifier')) return 'modifier';
  return 'other';
}

export function findStatesWithoutGenerators(model: HkxAuthoringModel): HkxAuthoringState[] {
  return model.states.filter(
    s => s.generator_node < 0 || s.generator_node >= model.nodes.length,
  );
}

const PROJECT_SUBFOLDERS = new Set(['behaviors', 'characters', 'characterassets', 'animations']);

export function resolveClipAnimationPath(behaviorPath: string, animation: string): string {
  if (!animation || /^[A-Za-z]:[\\/]|^\//.test(animation)) return animation;
  const sep = behaviorPath.includes('\\') ? '\\' : '/';
  const parts = behaviorPath.split(/[\\/]/);
  parts.pop();
  if (parts.length > 1 && PROJECT_SUBFOLDERS.has(parts[parts.length - 1].toLowerCase())) parts.pop();
  const root = parts.join(sep);
  return root ? `${root}${sep}${animation}` : animation;
}

export function parseStrictNumber(raw: string, integerOnly = false): { ok: true; value: number } | { ok: false; reason: string } {
  const trimmed = raw.trim();
  if (!trimmed) return { ok: false, reason: 'Value is required.' };
  const value = Number(trimmed);
  if (!Number.isFinite(value)) return { ok: false, reason: `"${raw}" is not a valid finite number.` };
  if (integerOnly && !Number.isInteger(value)) return { ok: false, reason: `"${raw}" must be a whole integer.` };
  return { ok: true, value };
}

export function computeBgsColumnLayout(model: HkxAuthoringModel): BgsGraphLayout {
  const n = model.nodes.length;
  const clipByNode = new Map<number, string>();
  for (const clip of model.clips) clipByNode.set(clip.node, clip.animation);

  const errorNodes = new Set<number>();
  for (const issue of model.validation.issues) {
    if (issue.severity === 'error' && issue.table === 'nodes' && issue.index >= 0 && issue.index < n) {
      errorNodes.add(issue.index);
    }
  }
  for (const badState of findStatesWithoutGenerators(model)) {
    const sm = model.state_machines[badState.state_machine];
    if (sm && sm.node >= 0 && sm.node < n) errorNodes.add(sm.node);
  }

  const adj = new Map<number, Array<{ to: number; label: string }>>();
  const addEdge = (from: number, to: number, label: string) => {
    if (from < 0 || from >= n || to < 0 || to >= n || from === to) return;
    let list = adj.get(from);
    if (!list) {
      list = [];
      adj.set(from, list);
    }
    list.push({ to, label });
  };

  for (const sm of model.state_machines) {
    const end = Math.min(model.states.length, sm.first_state + sm.state_count);
    for (let i = sm.first_state; i < end; i++) {
      const st = model.states[i];
      if (st && st.generator_node >= 0) addEdge(sm.node, st.generator_node, st.name || `state ${st.state_id}`);
    }
  }
  for (const b of model.blenders) {
    const end = Math.min(model.blend_children.length, b.first_child + b.child_count);
    for (let i = b.first_child; i < end; i++) {
      const child = model.blend_children[i];
      if (child && child.generator_node >= 0) addEdge(b.node, child.generator_node, `w=${Number(child.weight.toFixed(2))}`);
    }
  }
  for (const e of model.edges) {
    addEdge(e.parent, e.child, e.slot >= 0 ? `#${e.slot}` : '');
  }

  const depth = new Int32Array(n).fill(-1);
  const queue: number[] = [];
  const seed = (idx: number) => {
    if (idx < 0 || idx >= n || depth[idx] !== -1) return;
    depth[idx] = 0;
    queue.push(idx);
  };

  if (model.root_node >= 0 && model.root_node < n) seed(model.root_node);
  let head = 0;
  const runBfs = () => {
    while (head < queue.length) {
      const cur = queue[head++];
      const nextDepth = depth[cur] + 1;
      const kids = adj.get(cur);
      if (!kids) continue;
      for (const k of kids) {
        if (depth[k.to] === -1) {
          depth[k.to] = nextDepth;
          queue.push(k.to);
        }
      }
    }
  };
  runBfs();
  for (let i = 0; i < n; i++) {
    if (depth[i] === -1) {
      seed(i);
      runBfs();
    }
  }

  const colRows = new Map<number, number>();
  const nodes: BgsLayoutNode[] = [];
  const nodeByIndex = new Map<number, BgsLayoutNode>();
  const classes = new Set<string>();
  let maxCol = 0;
  let maxRow = 0;

  for (const idx of queue) {
    const raw = model.nodes[idx];
    if (raw.class_name) classes.add(raw.class_name);
    const col = Math.max(0, depth[idx]);
    const row = colRows.get(col) ?? 0;
    colRows.set(col, row + 1);
    if (col > maxCol) maxCol = col;
    if (row > maxRow) maxRow = row;

    const family = classifyNodeFamily(raw.class_name, raw.kind);
    const clipAnim = clipByNode.get(idx);
    const shortAnim = clipAnim ? (clipAnim.split(/[\\/]/).pop() ?? clipAnim) : '';
    const layoutNode: BgsLayoutNode = {
      index: idx,
      name: raw.name || raw.class_name || `Node #${idx}`,
      className: raw.class_name || 'hkbNode',
      subtitle: shortAnim || raw.class_name || `Node #${idx}`,
      family,
      column: col,
      row,
      x: BGS_PADDING + col * (BGS_NODE_WIDTH + BGS_COL_GAP),
      y: BGS_PADDING + row * (BGS_NODE_HEIGHT + BGS_ROW_GAP),
      width: BGS_NODE_WIDTH,
      height: BGS_NODE_HEIGHT,
      hasError: errorNodes.has(idx),
    };
    nodes.push(layoutNode);
    nodeByIndex.set(idx, layoutNode);
  }

  const edges: BgsLayoutEdge[] = [];
  const edgeKeys = new Set<string>();
  for (const [from, kids] of adj.entries()) {
    const fromNode = nodeByIndex.get(from);
    if (!fromNode) continue;
    for (let i = 0; i < kids.length; i++) {
      const k = kids[i];
      if (!nodeByIndex.has(k.to)) continue;
      const key = `${from}->${k.to}:${k.label}`;
      if (edgeKeys.has(key)) continue;
      edgeKeys.add(key);
      edges.push({
        id: `${from}_${k.to}_${i}`,
        from,
        to: k.to,
        label: k.label,
        family: fromNode.family,
      });
    }
  }

  return {
    nodes,
    nodeByIndex,
    edges,
    width: BGS_PADDING * 2 + (maxCol + 1) * (BGS_NODE_WIDTH + BGS_COL_GAP),
    height: BGS_PADDING * 2 + (maxRow + 1) * (BGS_NODE_HEIGHT + BGS_ROW_GAP),
    classCount: classes.size,
  };
}
