import { useMemo, useState } from 'react';
import { getHkx, type HkxAnimationInspect, type HkxClipInfo } from '../../core/backend';
import { referenceModelPose } from '../../util/hkxViewOptions';
import { parseMotionShape, type MotionShape } from '../../util/rootMotionView';
import { messageOf, parseClip, parseHost, parseInspect, type ClipHandle, type Rig } from './hkxPanelParsing';
import type { useHkxPose } from './useHkxPose';

const count = (n: number, one: string, many: string) => `${n} ${n === 1 ? one : many}`;

function skeletonSummary(skeleton: Rig): string {
  const extras: string[] = [];
  const partitions = skeleton.partitions?.length ?? 0;
  const slots = skeleton.float_slots?.length ?? 0;
  const locked = skeleton.bones.filter(b => b.lock).length;
  if (partitions > 0) extras.push(count(partitions, 'partition', 'partitions'));
  if (slots > 0) extras.push(count(slots, 'float slot', 'float slots'));
  if (locked > 0) extras.push(count(locked, 'locked bone', 'locked bones'));
  return [`${skeleton.name || 'Skeleton'} · ${skeleton.bones.length} bones`, ...extras].join(' · ');
}

async function motionShapeOf(host: NonNullable<ReturnType<typeof getHkx>>, animation: string): Promise<MotionShape | null> {
  try {
    return host.ExtractedMotion ? parseMotionShape(await host.ExtractedMotion(animation, 0, false, true)) : null;
  } catch {
    return null;
  }
}

export function useHkxClipLoad(pose: ReturnType<typeof useHkxPose>, setError: (message: string) => void) {
  const [skeletonInfo, setSkeletonInfo] = useState('');
  const [rig, setRig] = useState<Rig | null>(null);
  const [clipInfo, setClipInfo] = useState<HkxClipInfo | null>(null);
  const [inspect, setInspect] = useState<HkxAnimationInspect | null>(null);
  const [inspectError, setInspectError] = useState('');
  const [loaded, setLoaded] = useState<ClipHandle | null>(null);
  const [selected, setSelected] = useState(0);
  const [busy, setBusy] = useState(false);
  const reference = useMemo(() => (rig ? referenceModelPose(rig.bones) : null), [rig]);

  const load = async (sk: string, an: string) => {
    const host = getHkx();
    if (!host || !sk || !an) return;
    pose.begin();
    setBusy(true);
    setError('');
    setSkeletonInfo('');
    setRig(null);
    setClipInfo(null);
    setInspect(null);
    setInspectError('');
    setLoaded(null);
    setSelected(0);
    try {
      const skeleton = parseHost<Rig>(await host.Skeleton(sk));
      const info = parseClip(await host.LoadClip(sk, an));
      pose.attach({ skeleton: sk, animation: an });
      setRig(skeleton);
      setSkeletonInfo(skeletonSummary(skeleton));
      setClipInfo(info);
      setLoaded({ skeleton: sk, animation: an });
      try {
        setInspect(parseInspect(await host.InspectAnimation(an)));
      } catch (e) {
        setInspect(null);
        setInspectError(messageOf(e));
      }
      pose.shapeMotion(await motionShapeOf(host, an));
      pose.moveTo(0);
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  return { skeletonInfo, rig, clipInfo, inspect, inspectError, loaded, selected, setSelected, busy, setBusy, reference, load };
}
