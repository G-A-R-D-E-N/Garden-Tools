import { useEffect, useRef, useState } from 'react';
import type { HkxAnimationInspect, HkxHost } from '../../../core/backend';
import { trackRows } from './hkxTrackRows';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));
const PAGE_FRAMES = 500;

function parseInspect(raw: unknown): HkxAnimationInspect {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as HkxAnimationInspect & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  return parsed;
}

export function useTrackRequests(host: HkxHost | undefined, clipPath: string, skeletonPath: string) {
  const [index, setIndex] = useState('0');
  const [reply, setReply] = useState<HkxAnimationInspect | null>(null);
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const [names, setNames] = useState<HkxAnimationInspect | null>(null);
  const current = `${clipPath}\u0000${skeletonPath}`;
  const [seen, setSeen] = useState(current);
  if (current !== seen) {
    setSeen(current);
    setReply(null);
    setNames(null);
    setError('');
    setBusy(false);
  }
  const requestRef = useRef(0);
  useEffect(() => { requestRef.current += 1; }, [current]);

  const inspectCall = (track: number | null, limit: number | null) => {
    if (skeletonPath) return host!.InspectAnimation(clipPath, track, limit, skeletonPath);
    return track === null ? host!.InspectAnimation(clipPath) : host!.InspectAnimation(clipPath, track, limit);
  };

  const findTracks = async () => {
    if (!host || !clipPath) return;
    const ticket = ++requestRef.current;
    setBusy(true);
    setError('');
    try {
      const raw = await inspectCall(null, null);
      if (ticket !== requestRef.current) return;
      setNames(parseInspect(raw));
    } catch (e) {
      if (ticket !== requestRef.current) return;
      setNames(null);
      setError(messageOf(e));
    } finally {
      if (ticket === requestRef.current) setBusy(false);
    }
  };

  const show = async (chosen?: number) => {
    if (!host || !clipPath) return;
    const wanted = chosen === undefined ? index.trim() : String(chosen);
    if (chosen !== undefined) setIndex(wanted);
    if (!/^\d+$/.test(wanted)) {
      setError('Track must be a whole number of zero or more');
      return;
    }
    const ticket = ++requestRef.current;
    setBusy(true);
    setError('');
    try {
      const raw = await inspectCall(Number(wanted), PAGE_FRAMES);
      if (ticket !== requestRef.current) return;
      const parsed = parseInspect(raw);
      trackRows(parsed);
      setReply(parsed);
    } catch (e) {
      if (ticket !== requestRef.current) return;
      setReply(null);
      setError(messageOf(e));
    } finally {
      if (ticket === requestRef.current) setBusy(false);
    }
  };

  const typeIndex = (value: string) => { setIndex(value); setReply(null); };

  return { index, typeIndex, reply, names, error, busy, findTracks, show };
}
