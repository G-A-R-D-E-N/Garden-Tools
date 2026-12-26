import type { HkxHost } from '../../../core/backend';
import '../hkxHost';
import { parsed } from '../hkxParse';

export interface HkxRootMotionSample {
  frame: number;
  time: number;
  translation: number[];
  delta: number[];
}

export interface HkxRootMotion {
  bone: number;
  bone_name: string;
  track: number;
  frame_count: number;
  duration: number;
  frame_duration: number;
  total: number[];
  distance: number;
  yaw_degrees: number;
  velocity: number[];
  loops: boolean;
  loop_gap: number;
  samples: HkxRootMotionSample[];
}

export async function readRootMotion(host: HkxHost, skeletonPath: string, animationPath: string, bone: number,
                                     limit: number): Promise<HkxRootMotion> {
  if (!host.RootMotion) throw new Error('this host build cannot report root motion');
  const motion = parsed<HkxRootMotion & { error?: string }>(
    await host.RootMotion(skeletonPath, animationPath, bone, limit));
  if (!Array.isArray(motion.samples) || !Array.isArray(motion.total)) throw new Error('root motion report has no samples');
  return motion;
}

export const describeRootMotion = (motion: HkxRootMotion): string =>
  `${motion.bone_name}: ${motion.distance.toFixed(3)} travelled, ` +
  `${motion.total.map(value => value.toFixed(3)).join(', ')} net, ` +
  `yaw ${motion.yaw_degrees.toFixed(1)}deg, ` +
  (motion.loops ? 'loops back to the start' : `ends ${motion.loop_gap.toFixed(3)} away`);
