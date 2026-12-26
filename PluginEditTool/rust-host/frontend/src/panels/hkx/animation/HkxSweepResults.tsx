import Lines from '../skeleton/HkxLines';
import {
  crashCuts, diffCuts, scanCuts, sweepCuts,
  type HkxCrashSubgraph, type HkxModlistScan, type HkxSubgraphDiff, type HkxSubgraphSweep, type HkxWeaponGap,
} from './hkxSweepClient';
import type { SweepOutcome } from './useSweepRun';

const gapLine = (gap: HkxWeaponGap) => `${gap.crash ? 'crash' : 'falls back'}: ${gap.message}`;

function SweepView({ sweep }: { sweep: HkxSubgraphSweep }) {
  return (
    <>
      {sweep.failures.map(failure => (
        <Lines key={failure.id} label={`Sweep failure ${failure.id}`}
               items={[`${failure.id}: ${failure.behavior}, ${failure.gap_total} gap(s), ${failure.crash_gaps} crash`, ...failure.gaps.map(gapLine)]} warn />
      ))}
      <Lines label="Sweep cuts" items={sweepCuts(sweep)} warn />
      {sweep.weapon_sets_reason ? <Lines label="Sweep weapon sets" items={[sweep.weapon_sets_reason]} warn /> : null}
      <Lines label="Sweep notes" items={sweep.notes} warn />
    </>
  );
}

function DiffView({ diff }: { diff: HkxSubgraphDiff }) {
  return (
    <>
      <Lines label="Diff new ids" items={diff.new_ids} />
      <Lines label="Diff gone ids" items={diff.gone_ids} warn />
      <Lines label="Diff new weapon behaviours" items={diff.new_weapon_behaviors} />
      <Lines label="Diff clusters" items={diff.clusters.map(c => `${c.behavior}: ${c.new_manifests} new manifest(s)`)} />
      <Lines label="Diff cuts" items={diffCuts(diff)} warn />
      <Lines label="Diff notes" items={diff.notes} warn />
    </>
  );
}

function CrashView({ crash }: { crash: HkxCrashSubgraph }) {
  return (
    <>
      <Lines label="Crash behaviours" items={crash.behavior_paths} />
      <Lines label="Crash missing animations" items={crash.missing} warn />
      <Lines label="Crash weapon gaps" items={crash.gaps.map(gapLine)} warn />
      <Lines label="Crash cuts" items={crashCuts(crash)} warn />
      <Lines label="Crash notes" items={crash.notes} warn />
    </>
  );
}

function ScanView({ scan }: { scan: HkxModlistScan }) {
  return (
    <>
      {scan.findings.map((finding, i) => (
        <Lines key={`${i}:${finding.path}`} label={`Scan finding ${finding.kind}`}
               items={[`${finding.kind} in ${finding.path}${finding.source ? ` (${finding.source})` : ''}`, ...finding.details]} warn />
      ))}
      <Lines label="Scan cuts" items={scanCuts(scan)} warn />
      <Lines label="Scan notes" items={scan.notes} warn />
    </>
  );
}

export default function HkxSweepResults({ result }: { result: SweepOutcome }) {
  switch (result.mode) {
    case 'sweep': return <SweepView sweep={result.value} />;
    case 'diff': return <DiffView diff={result.value} />;
    case 'crash': return <CrashView crash={result.value} />;
    case 'modlist': return <ScanView scan={result.value} />;
  }
}
