import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { MasterContext } from './useMasterActions';
import { trackWrite } from './useMastersLoad';

async function eslEligible(name: string, appendLog: (line: string) => void): Promise<boolean> {
  const backend = getBackend();
  if (!backend) return true;
  try {
    const verdict = String(await backend.CheckEslEligibility(name));
    if (/already ESL-compatible/.test(verdict)) return true;
    appendLog(`✗ Not flagged as ESL: ${verdict}`);
    return false;
  } catch (e) {
    appendLog('✗ ESL eligibility check failed -- ' + errorText(e));
    return false;
  }
}

function useLightFlag({ masters, activePlugin, loadSeqRef, header, status }: MasterContext) {
  const { setLight } = header;
  const { appendLog, setBusy, setResult } = status;

  const toggleLight = async (checked: boolean) => {
    if (!masters || !activePlugin.trim()) return;
    const mySeq = loadSeqRef.current;
    setLight(checked);
    setBusy(true);
    setResult('');
    try {
      // The eligibility check is tracked with the write, so a List issued meanwhile waits for both.
      const write = (async () => (checked && getBackend() && !(await eslEligible(activePlugin, appendLog))
        ? null : masters.SetLight(activePlugin, checked)))();
      const res = await trackWrite(activePlugin, write);
      if (res === null) {
        if (loadSeqRef.current === mySeq) setLight(!checked);
        return;
      }
      const ok = /^Set the ESL|^Cleared the ESL/.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${res}`);
      if (!ok && loadSeqRef.current === mySeq) setLight(!checked);
      if (/\.esl, so the game/.test(res) && loadSeqRef.current === mySeq) setResult('WARNING: ' + res);
    } catch (e) {
      if (loadSeqRef.current === mySeq) setLight(!checked);
      appendLog('✗ set_light_flag failed -- ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (loadSeqRef.current === mySeq) setBusy(false); }
  };

  return toggleLight;
}

interface FlagToggle {
  set: (value: boolean) => void;
  write: () => Promise<string>;
  accepted: RegExp;
  note: (res: string) => string;
  name: string;
}

export function useMasterFlags(context: MasterContext) {
  const { masters, activePlugin, loadSeqRef, header, status } = context;
  const { setEsm, setLocalized } = header;
  const { appendLog, setBusy, setResult } = status;
  const toggleLight = useLightFlag(context);

  const toggle = async (checked: boolean, { set, write, accepted, note, name }: FlagToggle) => {
    const mySeq = loadSeqRef.current;
    set(checked);
    setBusy(true);
    setResult('');
    try {
      const res = await trackWrite(activePlugin, write());
      const ok = accepted.test(res);
      appendLog(`${ok ? '✓' : '✗'} ${res}`);
      if (loadSeqRef.current !== mySeq) return;
      if (!ok) set(!checked);
      const warning = note(res);
      if (warning) setResult(warning);
    } catch (e) {
      if (loadSeqRef.current === mySeq) { set(!checked); setResult(errorText(e)); }
      appendLog(`✗ ${name} failed -- ` + errorText(e));
    } finally { if (loadSeqRef.current === mySeq) setBusy(false); }
  };

  const toggleEsm = async (checked: boolean) => {
    if (!masters || !activePlugin.trim()) return;
    await toggle(checked, {
      set: setEsm, name: 'set_master_flag',
      write: () => masters.SetMaster(activePlugin, checked),
      accepted: /^Set the ESM|^Cleared the ESM|^'[^']*' already /,
      note: res => (/\.es[ml], so the game/.test(res) ? 'WARNING: ' + res : ''),
    });
  };

  const toggleLocalized = async (checked: boolean) => {
    const backend = getBackend();
    if (!backend || !activePlugin.trim()) return;
    await toggle(checked, {
      set: setLocalized, name: 'set_localized_flag',
      write: () => backend.SetLocalizedFlag(activePlugin, checked),
      accepted: /^Set the Localized|^Cleared the Localized|^'[^']*' already /,
      note: res => (/WARNING/.test(res) ? res : ''),
    });
  };

  return { toggleLight, toggleEsm, toggleLocalized };
}
