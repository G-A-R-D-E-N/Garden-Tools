import type { LodPlan } from './lodClient';

export function lodFlags({ unavailable, busy, pluginPaths, dataDir, world, level, selected, plan }: {
  unavailable: boolean;
  busy: boolean;
  pluginPaths: string;
  dataDir: string;
  world: string;
  level: number;
  selected: string;
  plan: LodPlan | null;
}) {
  const canPlan = !unavailable && !busy && pluginPaths.trim().length > 0 && world.length > 0;
  const canPreview = !unavailable && !busy && selected.length > 0 && plan !== null;
  const canCommit = !unavailable && !busy && plan !== null && plan.commit.length > 0;
  const canDryRun = !unavailable && !busy && plan !== null && plan.plan.some(tile => tile.rebuild);
  const canWrite = canDryRun && dataDir.trim().length > 0;
  const canWriteWorld = canWrite && world.length > 0;
  const canVerify = !unavailable && !busy && pluginPaths.trim().length > 0;
  const canCandidates = canVerify && world.length > 0 && level > 0;
  return { canPlan, canPreview, canCommit, canDryRun, canWrite, canWriteWorld, canVerify, canCandidates };
}
