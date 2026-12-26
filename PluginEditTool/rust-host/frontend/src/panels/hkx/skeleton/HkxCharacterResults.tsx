import {
  describeFinding, describeRepair, describeSave, describeStep, isCleanCharacter,
  type HkxCharacterReport, type HkxCharacterSavePlan, type HkxCharacterSaveResult,
} from './hkxCharacterClient';
import Lines from './HkxLines';

export function CharacterReportView({ report }: { report: HkxCharacterReport }) {
  return (
    <>
      <div className={isCleanCharacter(report) ? 'hkx-status' : 'papyrus-warn'} aria-label="Character verdict">
        {isCleanCharacter(report) ? 'Clean' : 'Not clean'}
      </div>
      <div className="hkx-status" aria-label="Character skeleton summary">
        {report.skeleton.name}: {report.skeleton.bones} bone(s), {report.skeleton.mirror.pairs} mirror pair(s)
      </div>
      <div className="hkx-status" aria-label="Character ragdoll summary">
        {report.ragdoll.present
          ? `Ragdoll: ${report.ragdoll.bodies} body(ies), ${report.ragdoll.constraints} constraint(s), ${report.ragdoll.bone_bindings} binding(s)`
          : `No ragdoll: ${report.ragdoll.headline || report.ragdoll.status}`}
      </div>
      <Lines label="Character mappers" items={report.mappers.map(m => `mapper ${m.object_index}: ${m.rows} row(s), ${m.chains} chain(s)`)} />
      <div className="hkx-status" aria-label="Character animation links">
        {report.chain?.checked
          ? `Animation links: ${report.chain.animations} clip(s), ${report.chain.missing_animations} missing, ${report.chain.links} link(s) from ${report.chain.root}`
          : 'Animation links: not checked (give a project file and a data folder)'}
      </div>
      <Lines label="Character findings" items={report.findings.map(describeFinding)} warn />
      <Lines label="Character skin shapes"
             items={report.skin.shapes.map(s =>
               `${s.binding.name || `block ${s.binding.block}`}: ${s.binding.vertices} vertex(es), ${s.skin_errors} skin error(s), ${s.unbound_vertices} unbound`)} />
      <Lines label="Character skin repairs"
             items={report.skin.shapes.flatMap(s => s.repairs.map(r => describeRepair(s, r)))} warn />
      <Lines label="Character skin refused" items={report.skin.refused.map(r => `block ${r.block} ${r.name}: ${r.reason}`)} warn />
      <div className="hkx-tool-note">
        Repairs are suggestions: apply them with the NIF shape and skin edit tools, then check again.
      </div>
    </>
  );
}

export function CharacterPlanView({ plan }: { plan: HkxCharacterSavePlan }) {
  return (
    <>
      <div className={plan.ok ? 'hkx-status' : 'papyrus-warn'} aria-label="Plan verdict">
        {plan.ok ? 'Plan ready' : 'Plan refused'}
        {plan.shifted_references > 0 ? `, ${plan.shifted_references} reference(s) would shift` : ''}
      </div>
      <Lines label="Plan steps" items={plan.steps.map(describeStep)} />
      <Lines label="Plan findings" items={plan.findings.map(describeFinding)} warn />
    </>
  );
}

export function CharacterSavedView({ saved }: { saved: HkxCharacterSaveResult }) {
  return (
    <>
      <div className={saved.saved ? 'hkx-status' : 'papyrus-warn'} aria-label="Save verdict">{describeSave(saved)}</div>
      <Lines label="Files written" items={saved.written} />
      <Lines label="Save findings" items={saved.findings.map(describeFinding)} warn />
    </>
  );
}
