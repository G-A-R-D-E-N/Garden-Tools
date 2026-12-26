import { useRef, useState } from 'react';
import type { NifHost } from '../core/backend';
import { NIF_FILTER, donorRows, errorText, normal, normalizeCollisionInfo, type CollisionSystem, type RawCollisionInfo } from './collisionModel';

export type CollisionDonor = ReturnType<typeof useCollisionDonor>;

export function useCollisionDonor(nif: NifHost | undefined, setOutput: (output: string) => void) {
  const [donor, setDonor] = useState('');
  const [donorBodies, setDonorBodies] = useState<CollisionSystem[]>([]);
  const [donorBody, setDonorBody] = useState(0);
  const [donorListed, setDonorListed] = useState('');
  const [donorSource, setDonorSource] = useState('');
  const donorLoad = useRef(0);

  const loadDonor = async (p: string) => {
    if (!nif) return;
    const token = ++donorLoad.current;
    if (normal(p) !== normal(donorListed)) {
      setDonorBodies([]); setDonorBody(0); setDonorListed(''); setDonorSource('');
    }
    if (!p.trim()) return;
    try {
      const rawInfo = JSON.parse(await nif.CollisionInfo(p)) as RawCollisionInfo;
      if (rawInfo.error) throw new Error(rawInfo.error);
      const parsed = normalizeCollisionInfo(rawInfo);
      if (token === donorLoad.current) {
        if (parsed.source !== donorSource) setDonorBody(0);
        setDonorBodies(donorRows(rawInfo));
        setDonorListed(p);
        setDonorSource(parsed.source);
      }
    } catch (e) {
      if (token === donorLoad.current) setOutput('Could not read donor bodies: ' + errorText(e));
    }
  };
  const editDonor = (value: string) => {
    setDonor(value);
    if (normal(value) !== normal(donorListed)) {
      setDonorBodies([]); setDonorBody(0);
    }
  };
  const browseDonor = async () => {
    if (!nif) return;
    const p = await nif.BrowseForFile('Select a donor NIF', NIF_FILTER);
    if (p) { setDonor(p); await loadDonor(p); }
  };

  return { donor, donorBodies, donorBody, setDonorBody, donorListed, donorSource, loadDonor, editDonor, browseDonor };
}
