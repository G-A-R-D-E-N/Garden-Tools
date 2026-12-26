import { useState } from 'react';
import type { NifHost } from '../core/backend';
import { NIF_FILTER, baseName, errorText, normal, normalizeCollisionInfo, type CollisionInfo, type RawCollisionInfo } from './collisionModel';

export type CollisionSource = ReturnType<typeof useCollisionSource>;

export function useCollisionSource(nif: NifHost | undefined, setBusy: (busy: boolean) => void, appendLog: (line: string) => void) {
  const [path, setPath] = useState('');
  const [loadedPath, setLoadedPath] = useState('');
  const [loadedSource, setLoadedSource] = useState('');
  const [info, setInfo] = useState<CollisionInfo | null>(null);
  const [nodes, setNodes] = useState<{ name: string; shared: boolean }[]>([]);
  const [node, setNode] = useState('');
  const [error, setError] = useState('');

  const editPath = (value: string) => {
    setPath(value);
    if (normal(value) !== normal(loadedPath)) {
      setInfo(null); setNodes([]); setNode(''); setError('');
    }
  };
  const browseSource = async () => {
    if (!nif) return;
    const p = await nif.BrowseForFile('Select a NIF', NIF_FILTER);
    if (p) setPath(p);
  };

  const load = async () => {
    if (!nif || !path.trim()) return;
    setBusy(true); setError('');
    try {
      const rawInfo = JSON.parse(await nif.CollisionInfo(path)) as RawCollisionInfo;
      if (rawInfo.error) throw new Error(rawInfo.error);
      const parsed = normalizeCollisionInfo(rawInfo);
      const tree = JSON.parse(await nif.Tree(path)) as {
        blocks?: { name: string; group?: string; type?: string }[]; source?: string; error?: string;
      };
      if (tree.error) throw new Error(tree.error);
      if ((tree.source ?? '') !== (parsed.source ?? '')) throw new Error('the NIF changed while it was being read; load it again');
      const counts = new Map<string, number>();
      const nodeBlocks = (tree.blocks ?? []).filter(b =>
        (b.group ?? (/shape/i.test(b.type ?? '') ? 'Shapes' : 'Nodes')) === 'Nodes');
      for (const b of nodeBlocks) counts.set(b.name, (counts.get(b.name) ?? 0) + 1);
      const names = [...counts].map(([name, count]) => ({ name, shared: count > 1 }));
      const unique = names.filter(n => !n.shared).map(n => n.name);
      setInfo(parsed);
      setNodes(names);
      setNode(unique.includes(node) ? node : (unique[0] ?? ''));
      setLoadedPath(path.trim());
      setLoadedSource(parsed.source);
      appendLog(`• collision ${baseName(path)}`);
    } catch (e) {
      setInfo(null);
      setNodes([]);
      setNode('');
      setLoadedPath('');
      setLoadedSource('');
      setError('Could not read collision: ' + errorText(e));
    } finally { setBusy(false); }
  };

  return { path, loadedPath, loadedSource, info, nodes, node, setNode, error, editPath, browseSource, load };
}
