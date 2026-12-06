import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed } from '../hkxParse';

export interface HkxBehaviorNode {
  object: number;
  class_name: string;
  offset: number;
  size: number;
  layout_known: boolean;
  references_out: number;
  references_in: number;
}

export interface HkxBehaviorLink {
  from: number;
  to: number;
  member: string;
}

export interface HkxBehaviorGraph {
  object_count: number;
  matched: number;
  classes: string[];
  nodes: HkxBehaviorNode[];
  links: HkxBehaviorLink[];
  diagnostics: string[];
}

export async function readBehavior(host: HkxHost, path: string, limit: number): Promise<HkxBehaviorGraph> {
  if (!host.InspectBehavior) throw new Error('this host build cannot read a behavior graph');
  const graph = parsed<HkxBehaviorGraph & { error?: string }>(await host.InspectBehavior(path, limit));
  if (!Array.isArray(graph.nodes) || !Array.isArray(graph.links)) throw new Error('behavior graph has no nodes');
  return graph;
}

export const describeBehavior = (graph: HkxBehaviorGraph): string =>
  `${graph.matched} of ${graph.object_count} objects are behavior nodes, ${graph.links.length} links, ` +
  `${graph.classes.length} classes` + (graph.diagnostics.length > 0 ? `, ${graph.diagnostics.length} notes` : '');

export interface HkxModelEvent {
  name: string;
  flags: number;
}

export interface HkxModelVariable {
  name: string;
  type: number;
  role: number;
  word: number;
  int_value: number;
  real_value: number | null;
  vector?: Array<number | null>;
}

export interface HkxModelNode {
  object: number;
  class_name: string;
  name: string;
  kind: string;
  kind_index: number;
}

export interface HkxModelEdge {
  parent: number;
  child: number;
  role: string;
  slot: number;
  weight: number | null;
  has_bone_weights: boolean;
}

export interface HkxModelState {
  state_machine: number;
  name: string;
  state_id: number;
  generator_node: number;
}

export interface HkxBehaviorModel {
  graph_name: string;
  root_node: number;
  events: HkxModelEvent[];
  variables: HkxModelVariable[];
  nodes: HkxModelNode[];
  edges: HkxModelEdge[];
  states: HkxModelState[];
  event_total: number;
  variable_total: number;
  node_total: number;
  edge_total: number;
  state_total: number;
  diagnostics: string[];
}

export async function readBehaviorModel(host: HkxHost, path: string, limit: number): Promise<HkxBehaviorModel> {
  if (!host.ReadBehaviorModel) throw new Error('this host build cannot read the typed behavior graph');
  const model = parsed<HkxBehaviorModel & { error?: string }>(await host.ReadBehaviorModel(path, limit));
  if (!Array.isArray(model.nodes) || !Array.isArray(model.edges) || !Array.isArray(model.states)) {
    throw new Error('typed behavior graph has no nodes');
  }
  return model;
}

export const describeBehaviorModel = (model: HkxBehaviorModel): string =>
  `${model.graph_name || '(unnamed graph)'}: ${model.nodes.length} of ${model.node_total} nodes, ` +
  `${model.edges.length} of ${model.edge_total} child edges, ${model.event_total} events, ${model.variable_total} variables` +
  (model.diagnostics.length > 0 ? `, ${model.diagnostics.length} notes` : '');

export const describeModelNode = (model: HkxBehaviorModel, node: HkxModelNode, index: number): string => {
  const label = (at: number) => model.nodes[at] ? `${at} ${model.nodes[at].name || model.nodes[at].class_name}` : `${at} (not shown)`;
  const edges = model.edges.filter(edge => edge.parent === index && edge.child >= 0)
    .map(edge => `${edge.role} ${label(edge.child)}`);
  const states = node.kind === 'state_machine'
    ? model.states.filter(state => state.state_machine === node.kind_index && state.generator_node >= 0)
        .map(state => `state ${state.name} ${label(state.generator_node)}`)
    : [];
  const children = [...edges, ...states];
  return `${index}: ${node.name || '(unnamed)'} [${node.class_name}, ${node.kind}]` +
    (index === model.root_node ? ' (root)' : '') + (children.length > 0 ? ` -> ${children.join('; ')}` : '');
};
