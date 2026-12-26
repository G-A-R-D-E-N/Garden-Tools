import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import {
  describeCharacter, describeSave, readCharacterCheck, readCharacterSave, readCharacterSavePlan,
  type HkxCharacterPaths, type HkxCharacterReport, type HkxCharacterSavePlan, type HkxCharacterSaveResult,
  type HkxCharacterSaveTargets,
} from './hkxCharacterClient';
import { trimAll } from './useCharacterPaths';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

export function useCharacterActions(host: HkxHost | undefined, trimmed: HkxCharacterPaths, targets: HkxCharacterSaveTargets) {
  const [report, setReport] = useState<HkxCharacterReport | null>(null);
  const [plan, setPlan] = useState<HkxCharacterSavePlan | null>(null);
  const [planKey, setPlanKey] = useState('');
  const [saved, setSaved] = useState<HkxCharacterSaveResult | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const clean = trimAll(targets);
  const currentKey = JSON.stringify([trimmed, clean]);
  const planCurrent = plan !== null && plan.ok && planKey === currentKey;

  const run = async (work: () => Promise<string>) => {
    if (!host) return;
    setBusy(true);
    setError('');
    setNotice('');
    try {
      setNotice(await work());
    } catch (e) {
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const check = () => run(async () => {
    setReport(null);
    const found = await readCharacterCheck(host!, trimmed);
    setReport(found);
    return describeCharacter(found);
  });

  const planSave = () => run(async () => {
    setPlan(null);
    setSaved(null);
    const found = await readCharacterSavePlan(host!, trimmed, { ...clean, edits: targets.edits });
    setPlan(found);
    setPlanKey(currentKey);
    return found.ok ? `Save plan: ${found.steps.length} step(s), nothing written` : 'Save plan refused, nothing written';
  });

  const save = () => run(async () => {
    const result = await readCharacterSave(host!, trimmed, clean, plan);
    setSaved(result);
    setPlan(null);
    setPlanKey('');
    if (!result.saved) throw new Error(describeSave(result));
    return describeSave(result);
  });

  return { report, plan, saved, notice, error, busy, planCurrent, skin: clean.skin, check, planSave, save };
}
