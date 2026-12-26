import type { HkxHost } from '../../../core/backend';
import './hkxSubgraphHost';

export interface HkxSubgraphManifest {
  id: string;
  source: string;
  path: string;
  behavior_paths: string[];
  animation_paths: string[];
  present: number;
  unresolved: string[];
}

export interface HkxSubgraphReply {
  plugin: string;
  race: string;
  behavior_graphs: string[];
  path_prefixes: string[];
  subgraph_ids: string[];
  manifest: HkxSubgraphManifest | null;
  notes: string[];
}

export async function readSubgraph(host: HkxHost, pluginPath: string, formId: string,
                                   dataFolder: string): Promise<HkxSubgraphReply> {
  if (!host.Subgraph) throw new Error('this host build cannot resolve an animation subgraph');
  const raw = await host.Subgraph(pluginPath, formId, dataFolder);
  const reply = (typeof raw === 'string' ? JSON.parse(raw) : raw) as HkxSubgraphReply & { error?: string };
  if (reply.error) throw new Error(reply.error);
  if (!Array.isArray(reply.subgraph_ids)) throw new Error('subgraph reply has no id list');
  const ids: unknown[] = reply.manifest ? [...reply.subgraph_ids, reply.manifest.id] : reply.subgraph_ids;
  if (ids.some(id => typeof id !== 'string')) throw new Error('subgraph ids must be strings; a 64-bit number is rounded');
  return reply;
}

export const describeSubgraph = (reply: HkxSubgraphReply): string => {
  const manifest = reply.manifest ? `manifest from ${reply.manifest.source}` : 'no manifest read';
  return `${reply.race}: ${reply.subgraph_ids.length} subgraph id(s), ` +
    `${reply.behavior_graphs.length} behaviour graph(s), ${manifest}`;
};

export const describeManifest = (manifest: HkxSubgraphManifest): string =>
  `${manifest.present} of ${manifest.animation_paths.length} animations present, ` +
  `${manifest.unresolved.length} unresolved`;
