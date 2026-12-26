import type { RefObject } from 'react';
import { getBackend, getMasters, getRecords, type VwdFromMeshesResult } from '../../core/backend';
import { errorText, saveReplyText } from '../../core/errors';
import { loadOrderNames, sortMastersByLoadOrder } from './mastersSort';
import { parseMasters, type MasterHeader } from './useMasterHeader';
import { listAfterWrites, trackWrite, type MasterStatus } from './useMastersLoad';

export interface MasterContext {
  masters: ReturnType<typeof getMasters>;
  activePlugin: string;
  loadSeqRef: RefObject<number>;
  header: MasterHeader;
  status: MasterStatus;
}

export function useMasterLoader({ masters, activePlugin, loadSeqRef, header, status }: MasterContext) {
  return async (p?: string, message = '') => {
    const name = (p ?? activePlugin).trim();
    if (!masters || !name) return;
    const mySeq = ++loadSeqRef.current;
    status.setBusy(true); status.setError(''); status.setResult('');
    try {
      const raw = await listAfterWrites(masters, name);
      if (loadSeqRef.current !== mySeq) return;
      const parsed = parseMasters(raw);
      header.adopt(parsed);
      status.setResult(message);
      status.appendLog(`• loaded masters of ${name} (${parsed.masters.length})`);
    } catch (e) {
      if (loadSeqRef.current !== mySeq) return;
      header.setRows(null);
      status.setError('Could not load masters: ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (loadSeqRef.current === mySeq) status.setBusy(false); }
  };
}

type Load = ReturnType<typeof useMasterLoader>;

export function useMasterOrder({ masters, activePlugin, loadSeqRef, header, status }: MasterContext, load: Load) {
  const { order, orderDirty } = header;
  const { appendLog, setBusy, setResult } = status;

  const move = (i: number, dir: -1 | 1) => {
    const j = i + dir;
    if (j < 0 || j >= order.length) return;
    const next = order.slice();
    [next[i], next[j]] = [next[j], next[i]];
    header.setOrder(next);
  };

  const sortByLoadOrder = async () => {
    if (!masters) return;
    const mySeq = loadSeqRef.current;
    setBusy(true);
    try {
      const backend = getBackend();
      const raw = backend ? await backend.GetActivePlugins() : await masters.GetPlugins();
      if (loadSeqRef.current !== mySeq) return;
      const sorted = sortMastersByLoadOrder(order, loadOrderNames(raw));
      header.setOrder(sorted);
      appendLog('• sorted masters by load order (not written yet)');
    } catch (e) {
      appendLog('✗ sort masters failed -- ' + errorText(e));
    } finally { if (loadSeqRef.current === mySeq) setBusy(false); }
  };

  const applyOrder = async () => {
    if (!masters || !activePlugin.trim() || !orderDirty) return;
    const mySeq = loadSeqRef.current;
    setBusy(true);
    let reloading = false;
    try {
      const res = await trackWrite(activePlugin, masters.Reorder(activePlugin, JSON.stringify(order)));
      const ok = /^(Reordered|Wrote) /.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${ok ? 'reordered masters' : 'reorder failed'}`);
      if (loadSeqRef.current !== mySeq) return;
      if (ok) { header.setStaged(true); reloading = true; await load(activePlugin, res); }
      else setResult(res);
    } catch (e) {
      appendLog('✗ reorder failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (!reloading && loadSeqRef.current === mySeq) setBusy(false); }
  };

  return { move, sortByLoadOrder, applyOrder };
}

export function useCleanMasters({ masters, activePlugin, loadSeqRef, header, status }: MasterContext, load: Load) {
  const { appendLog, setBusy, setResult } = status;

  const cleanMasters = async (apply: boolean) => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeqRef.current;
    setBusy(true);
    let reloading = false;
    try {
      const call = masters.CleanUnused(activePlugin, apply);
      const res = await (apply ? trackWrite(activePlugin, call) : call);
      appendLog(`${/^(DRY RUN|Removed|No unused)/.test(res) ? '✓' : '✗'} ${res}`);
      if (loadSeqRef.current !== mySeq) return;
      header.setCleanPreview(!apply && res.startsWith('DRY RUN:') ? res : '');
      if (apply && res.startsWith('Removed')) { header.setStaged(true); reloading = true; await load(activePlugin, res); }
      else if (!apply) setResult(res);
    } catch (e) {
      appendLog('✗ clean masters failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (!reloading && loadSeqRef.current === mySeq) setBusy(false); }
  };

  return cleanMasters;
}

export function useMasterSave({ masters, activePlugin, loadSeqRef, header, status }: MasterContext, load: Load) {
  const { appendLog, setBusy, setResult } = status;

  const savePlugin = async () => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeqRef.current;
    setBusy(true);
    let reloading = false;
    try {
      const res = saveReplyText(await trackWrite(activePlugin, masters.SavePlugin(activePlugin)));
      const ok = /^Saved /.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${ok ? 'saved ' + activePlugin : 'save failed'}`);
      if (loadSeqRef.current !== mySeq) return;
      if (ok) { header.commitFlags(); reloading = true; await load(activePlugin, res); }
      else setResult(res);
    } catch (e) {
      appendLog('✗ save failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (!reloading && loadSeqRef.current === mySeq) setBusy(false); }
  };

  const runVwd = async (apply: boolean) => {
    const records = getRecords();
    if (!records || !activePlugin.trim()) return;
    const mySeq = loadSeqRef.current;
    setBusy(true);
    setResult('');
    try {
      const call = records.SetVwdFromMeshes(activePlugin, apply);
      const res = JSON.parse(await (apply ? trackWrite(activePlugin, call) : call)) as VwdFromMeshesResult;
      appendLog(`✓ ${res.message}`);
      if (loadSeqRef.current !== mySeq) return;
      if (apply) { header.setVwdPreview(null); if (res.changed > 0) header.setStaged(true); }
      else header.setVwdPreview(res);
      setResult(res.message);
    } catch (e) {
      appendLog('✗ visible-when-distant batch failed -- ' + errorText(e));
      if (loadSeqRef.current === mySeq) setResult(errorText(e));
    } finally { if (loadSeqRef.current === mySeq) setBusy(false); }
  };

  return { savePlugin, runVwd };
}
