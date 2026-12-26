import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed } from '../hkxParse';

export interface HkxProjectFileEntry {
  name: string;
  object_count: number;
  behavior_objects: number;
  animation_objects: number;
  skeleton_objects: number;
  behavior_hash: string;
  classes: string[];
}

export interface HkxProjectIndex {
  root: string;
  query: string;
  file_count: number;
  read_count: number;
  matches: string[];
  files: HkxProjectFileEntry[];
  unreadable: { name: string; error: string }[];
  duplicates: string[][];
  diagnostics: string[];
}

export async function readProjectIndex(host: HkxHost, root: string, query: string,
                                       limit: number): Promise<HkxProjectIndex> {
  if (!host.ProjectIndex) throw new Error('this host build cannot index a project');
  const index = parsed<HkxProjectIndex & { error?: string }>(await host.ProjectIndex(root, query, limit));
  if (!Array.isArray(index.files)) throw new Error('project index has no file list');
  return index;
}

export const describeProject = (index: HkxProjectIndex): string =>
  `${index.read_count} of ${index.file_count} files read, ${index.matches.length} match, ` +
  `${index.duplicates.length} duplicate graph groups` +
  (index.unreadable.length > 0 ? `, ${index.unreadable.length} unreadable` : '');
