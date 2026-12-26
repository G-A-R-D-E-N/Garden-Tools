import { useState } from 'react';
import { parseEdgePairs, parseIndexList, parseVector3 } from './meshOpsClient';

export type MeshForm = ReturnType<typeof useMeshForm>;

export function useMeshForm(shapes: { id: number; name: string }[], block: number) {
  const [ratio, setRatio] = useState(0.5);
  const [maxInfluences, setMaxInfluences] = useState(4);
  const [pruneThreshold, setPruneThreshold] = useState(0.05);
  const [copySource, setCopySource] = useState(-1);
  const [trisText, setTrisText] = useState('');
  const [distance, setDistance] = useState(0.1);
  const [loopAText, setLoopAText] = useState('');
  const [loopBText, setLoopBText] = useState('');
  const [normalText, setNormalText] = useState('0, 0, 1');
  const [offset, setOffset] = useState(0);
  const [edgesText, setEdgesText] = useState('');
  const [width, setWidth] = useState(0.25);
  const sources = shapes.filter(s => s.id !== block);
  const source = sources.some(s => s.id === copySource) ? copySource : -1;
  const influencesOk = Number.isInteger(maxInfluences) && maxInfluences >= 1 && maxInfluences <= 4;
  const pruneOk = pruneThreshold > 0 && pruneThreshold < 1;
  const tris = parseIndexList(trisText);
  const loopA = parseIndexList(loopAText);
  const loopB = parseIndexList(loopBText);
  const normal = parseVector3(normalText);
  const edges = parseEdgePairs(edgesText);
  const extrudeOk = tris !== null && Number.isFinite(distance) && distance > 0;
  const bridgeOk = loopA !== null && loopB !== null && loopA.length === loopB.length;
  const knifeOk = normal !== null && normal.some(axis => axis !== 0) && Number.isFinite(offset);
  const bevelOk = edges !== null && width > 0 && width < 0.5;

  return {
    ratio, setRatio, maxInfluences, setMaxInfluences, pruneThreshold, setPruneThreshold, setCopySource, trisText, setTrisText,
    distance, setDistance, loopAText, setLoopAText, loopBText, setLoopBText, normalText, setNormalText, offset, setOffset,
    edgesText, setEdgesText, width, setWidth, sources, source, influencesOk, pruneOk, tris, loopA, loopB, normal, edges,
    extrudeOk, bridgeOk, knifeOk, bevelOk,
  };
}
