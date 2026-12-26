import { useEffect, useState } from 'react';
import {
  describeSkinEditReport, readInfluences, runSkinEdit, type SkinInfluence,
} from './skinToolsClient';
import { message, type SkinToolProps } from './skinToolsShared';

const MAX_INFLUENCES = 4;

const rows = (list: SkinInfluence[]): SkinInfluence[] => {
  const kept = list.slice(0, MAX_INFLUENCES);
  while (kept.length < MAX_INFLUENCES) kept.push({ bone: -1, name: '', weight: 0 });
  return kept;
};

export function useSkinEditor(props: SkinToolProps) {
  const { nif, nifPath, disabled, expectedSource = '', appendLog, onSaved, onBusyChange } = props;
  const [block, setBlock] = useState(-1);
  const [bones, setBones] = useState<string[]>([]);
  const [vertex, setVertex] = useState(0);
  const [influences, setInfluences] = useState<SkinInfluence[]>(rows([]));
  const [boneIndex, setBoneIndex] = useState(0);
  const [fromBone, setFromBone] = useState(0);
  const [toBone, setToBone] = useState(1);
  const [busy, setBusy] = useState(false);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');

  useEffect(() => { onBusyChange?.(busy); }, [busy, onBusyChange]);

  const load = async (target: number, index: number) => {
    if (target < 0) return;
    setBusy(true);
    setError('');
    try {
      const read = await readInfluences(nif, nifPath, target, index);
      setBones(read.bones);
      setInfluences(rows(read.influences));
      setBoneIndex(value => (value < read.bones.length ? value : 0));
      setFromBone(value => (value < read.bones.length ? value : 0));
      setToBone(value => (value < read.bones.length ? value : Math.min(1, Math.max(0, read.bones.length - 1))));
      setNotice(
        read.influences.length === 0
          ? `vertex ${index} of ${read.name} moves with no bone`
          : `vertex ${index}: ` + read.influences.map(v => `${v.name || `bone ${v.bone}`} ${v.weight.toFixed(3)}`).join(', '),
      );
    } catch (e) {
      setError(message(e));
    } finally {
      setBusy(false);
    }
  };

  const apply = async (request: Parameters<typeof runSkinEdit>[2]) => {
    if (block < 0 || busy) return;
    setBusy(true);
    setError('');
    try {
      const report = await runSkinEdit(nif, nifPath, request, expectedSource);
      if (!report.ok) {
        setError(report.refusal);
        appendLog(`✗ skin ${request.kind} refused -- ${report.refusal}`);
        return;
      }
      setNotice(describeSkinEditReport(report));
      appendLog(`✓ ${describeSkinEditReport(report)}`);
      onSaved(report.saved);
    } catch (e) {
      setError(message(e));
      appendLog(`✗ skin ${request.kind} failed -- ${message(e)}`);
    } finally {
      setBusy(false);
    }
  };

  const setRow = (index: number, next: Partial<SkinInfluence>) => {
    setInfluences(current => current.map((value, at) => (at === index ? { ...value, ...next } : value)));
  };

  const idle = disabled || busy || block < 0;

  return {
    nif, nifPath, appendLog, block, setBlock, bones, vertex, setVertex, influences, setRow,
    boneIndex, setBoneIndex, fromBone, setFromBone, toBone, setToBone,
    busy, setBusy, idle, notice, setNotice, error, setError, load, apply,
  };
}

export type SkinEditor = ReturnType<typeof useSkinEditor>;
