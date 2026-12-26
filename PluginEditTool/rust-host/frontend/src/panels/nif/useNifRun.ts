import { useState } from 'react';
import type { NifHost } from '../../core/backend';
import type { useDialogs } from '../../core/useDialogs';
import type { VerifyCheck } from '../../nifmodes/Issues';
import { baseName, errorText, parseVerify } from './nifPanelText';
import type { NifForm } from './useNifForm';

interface RunContext {
  nif: NifHost;
  form: NifForm;
  askConfirm: ReturnType<typeof useDialogs>['confirm'];
  appendLog: (line: string) => void;
  setResult: (result: string) => void;
  setLastOutDir: (path: string) => void;
  verifyPath: (path: string) => Promise<string>;
}

async function runImport({ nif, form, askConfirm, appendLog, setResult, setLastOutDir }: RunContext) {
  const { objPath, outNif, material, texD, texN, collision, fromBlender, massKg } = form;
  if (!objPath.trim() || !outNif.trim()) { setResult('Pick an OBJ and an output .nif path.'); return null; }
  const mass = collision === 'hull' && massKg.trim() !== '' ? Number(massKg) : 0;
  if (!Number.isFinite(mass) || mass < 0) { setResult('Mass must be a number of kilograms, or blank for static.'); return null; }
  const importNif = (overwrite: boolean) =>
    nif.Import(objPath, outNif, material, texD, texN, collision, fromBlender, mass, overwrite);
  let out = await importNif(false);
  if (out.startsWith('EXISTS:')) {
    const replace = await askConfirm({
      title: 'Replace existing NIF?',
      message: `${outNif} already exists. Overwrite it with the import of ${baseName(objPath)}?`,
      confirmLabel: 'Overwrite', danger: true,
    });
    if (!replace) { setResult(`Import cancelled -- ${baseName(outNif)} was left unchanged.`); return null; }
    out = await importNif(true);
  }
  if (/RESULT: import (OK|PUBLISHED)/.test(out)) setLastOutDir(outNif);
  appendLog(`${/RESULT: import OK/.test(out) ? '✓' : '✗'} import ${baseName(objPath)} → ${baseName(outNif)}`);
  return out;
}

async function runInspect({ nif, form, appendLog, setResult }: RunContext) {
  const { nifPath } = form;
  if (!nifPath.trim()) { setResult('Pick a NIF to inspect.'); return null; }
  const out = await nif.Inspect(nifPath);
  appendLog(`• inspected ${baseName(nifPath)}`);
  return out;
}

async function runVerify({ form, appendLog, setResult, verifyPath }: RunContext) {
  const { nifPath } = form;
  if (!nifPath.trim()) { setResult('Pick a NIF to verify.'); return null; }
  const out = await verifyPath(nifPath);
  const r = out.split('\n').find(l => l.startsWith('RESULT:')) ?? '';
  const failed = /^RESULT: \d+ checks, (\d+) failed/.exec(r);
  appendLog(`${failed?.[1] === '0' ? '✓' : '✗'} verify ${baseName(nifPath)} -- ${r.replace('RESULT:', '').trim()}`);
  return out;
}

async function runFix({ nif, form, askConfirm, appendLog, setResult, setLastOutDir, verifyPath }: RunContext) {
  const { nifPath, fixOut } = form;
  if (!nifPath.trim() || !fixOut.trim()) { setResult('Pick a NIF and an output path.'); return null; }
  const fixNif = (overwrite: boolean) => nif.Fix(nifPath, fixOut, null, overwrite);
  let out = await fixNif(false);
  if (out.startsWith('EXISTS:')) {
    const replace = await askConfirm({
      title: 'Replace existing NIF?',
      message: `${fixOut} already exists. Overwrite it with the fixed copy of ${baseName(nifPath)}?`,
      confirmLabel: 'Overwrite', danger: true,
    });
    if (!replace) { setResult(`Fix cancelled -- ${baseName(fixOut)} was left unchanged.`); return null; }
    out = await fixNif(true);
  }
  if (/RESULT: fix (OK|PUBLISHED)/.test(out)) { setLastOutDir(fixOut); await verifyPath(fixOut); }
  appendLog(`${/RESULT: fix OK/.test(out) ? '✓' : '✗'} fix ${baseName(nifPath)} → ${baseName(fixOut)}`);
  return out;
}

export function useNifRun({ nif, form, askConfirm, appendLog, setBusy, loaders }: {
  nif: NifHost | undefined;
  form: NifForm;
  askConfirm: RunContext['askConfirm'];
  appendLog: (line: string) => void;
  setBusy: (busy: boolean) => void;
  loaders: { materials: () => Promise<void>; view: () => Promise<void>; uv: () => Promise<void>; edit: () => Promise<void> };
}) {
  const [result, setResult] = useState('');
  const [report, setReport] = useState<{ path: string; checks: VerifyCheck[] } | null>(null);
  const [lastOutDir, setLastOutDir] = useState('');

  const verifyPath = async (path: string) => {
    if (!nif) return '';
    const raw = await nif.Verify(path);
    const reply = parseVerify(raw);
    setReport(reply?.checks ? { path, checks: reply.checks } : null);
    return reply ? reply.text : raw;
  };

  const onIssuesWritten = async (outPath: string, reply: string) => {
    setLastOutDir(outPath);
    setResult(reply);
    await verifyPath(outPath);
  };

  const run = async () => {
    const { mode } = form;
    if (mode === 'materials') { await loaders.materials(); return; }
    if (!nif) return;
    if (mode === 'view' || mode === 'uv' || mode === 'edit') { await loaders[mode](); return; }
    setBusy(true); setResult('Working…'); setLastOutDir('');
    try {
      const ctx = { nif, form, askConfirm, appendLog, setResult, setLastOutDir, verifyPath };
      const step = mode === 'import' ? runImport : mode === 'inspect' ? runInspect : mode === 'verify' ? runVerify : runFix;
      const out = await step(ctx);
      if (out !== null) setResult(out || '(no output)');
    } catch (e) {
      const msg = 'Error: ' + errorText(e);
      setResult(msg); appendLog(`✗ ${mode} -- ${msg}`);
    } finally { setBusy(false); }
  };

  const openOut = async () => {
    if (!nif || !lastOutDir) return;
    try {
      await nif.OpenFolder(lastOutDir);
    } catch (e) {
      const msg = 'Error: ' + (e instanceof Error ? e.message : String(e));
      setResult(msg); appendLog(`✗ open folder -- ${msg}`);
    }
  };

  return { result, setResult, report, lastOutDir, run, openOut, onIssuesWritten };
}
