import { useCallback, useEffect, useRef, useState } from 'react';
import { Layers3, X, RefreshCw, Trash2, Hash, Upload } from 'lucide-react';
import { getPluginOps, type ModGroup, type ModGroupsState } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import '../papyrus/PapyrusPanel.css';
import './ModGroupsPanel.css';

export default function ModGroupsPanel({ onClose }: { onClose?: () => void }) {
  const host = getPluginOps();
  const { confirm: askConfirm } = useDialogs();
  const [state, setState] = useState<ModGroupsState | null>(null);
  const [text, setText] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const textRef = useRef(text);
  useEffect(() => { textRef.current = text; }, [text]);
  const syncedText = useRef('');

  const applyText = useCallback((stored: string, force: boolean) => {
    if (force || textRef.current === syncedText.current) setText(stored);
    syncedText.current = stored;
  }, []);

  const run = useCallback(async (call: () => Promise<ModGroupsState>, replaceText: boolean) => {
    setBusy(true);
    setError('');
    try {
      const next = await call();
      setState(next);
      applyText(next.text, replaceText);
    } catch (e) {
      setError(errorText(e));
    } finally {
      setBusy(false);
    }
  }, [applyText]);

  useEffect(() => {
    if (!host) return;
    let cancelled = false;
    host.GetModGroups()
      .then(next => { if (!cancelled) { setState(next); applyText(next.text, true); } })
      .catch((e: unknown) => { if (!cancelled) setError(errorText(e)); });
    return () => { cancelled = true; };
  }, [host, applyText]);

  if (!host) {
    return (
      <div className="papyrus-overlay" onClick={onClose}>
        <div className="papyrus-modal glass-panel modgroups-modal" onClick={e => e.stopPropagation()}>
          <div className="papyrus-warn">ModGroups bridge not available -- run the desktop app (not the browser dev server).</div>
        </div>
      </div>
    );
  }

  const groups = state?.groups ?? [];
  const save = (next: ModGroup[]) => run(() => host.SetModGroups(next), false);
  const toggle = (name: string, enabled: boolean) =>
    save(groups.map(g => (g.name === name ? { ...g, enabled } : g)));
  const remove = (name: string) => save(groups.filter(g => g.name !== name));
  const loadFile = async (file: File | undefined) => {
    if (file) setText(await file.text());
  };
  const replaceAll = async () => {
    if (!await askConfirm({
      title: 'Replace all groups?', danger: true, confirmLabel: 'Replace',
      message: `Replace every ModGroup in profile ${state?.profile ?? ''} with the groups in this text? Groups the text does not list are removed.`,
    })) return;
    await run(() => host.ImportModGroups(text, true), true);
  };

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel modgroups-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Layers3 size={16} /> ModGroups{state ? ` -- profile ${state.profile}` : ''}</span>
          {onClose && <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>}
        </div>
        <div className="modgroups-body">
          <p className="modgroups-note">
            A ModGroup is a set of plugins that are meant to work together. Records that only differ between its members
            are not shown as conflicts. Groups are saved per profile; .modgroups files beside loaded plugins are read too.
          </p>
          <div className="modgroups-actions">
            <button className="sidebar-action-btn" disabled={busy} onClick={() => run(() => host.GetModGroups(), false)}>
              <RefreshCw size={12} /> Refresh
            </button>
            <button className="sidebar-action-btn" disabled={busy || groups.length === 0}
                    onClick={() => run(() => host.UpdateModGroupCrcs('', true, true), false)}
                    title="Pin or extend the CRC-32 list of every group with the loaded plugins">
              <Hash size={12} /> Update CRCs (all)
            </button>
          </div>
          {error && <div className="papyrus-banner error"><span className="papyrus-banner-text">{error}</span></div>}
          {groups.length === 0 ? (
            <div className="nif-view-empty">No ModGroups for this profile. Paste or import a .modgroups text below.</div>
          ) : groups.map(group => (
            <div key={group.name} className={`modgroups-group ${group.active ? 'active' : ''}`}>
              <div className="modgroups-group-head">
                <label>
                  <input type="checkbox" checked={group.enabled} disabled={busy}
                         onChange={e => toggle(group.name, e.target.checked)} />
                  <strong>{group.name}</strong>
                </label>
                <span className={`modgroups-badge ${group.valid ? 'ok' : 'off'}`}>
                  {group.active ? 'active' : group.valid ? 'valid, disabled' : 'not valid'}
                </span>
                <button className="masters-mini-btn" disabled={busy} title="Update CRCs of this group"
                        onClick={() => run(() => host.UpdateModGroupCrcs(group.name, true, true), false)}>
                  <Hash size={12} />
                </button>
                {group.source === 'file' ? (
                  <span className="modgroups-badge off" title="Read from a .modgroups file beside a loaded plugin">file</span>
                ) : (
                  <button className="masters-mini-btn" disabled={busy} title="Delete this group" onClick={() => remove(group.name)}>
                    <Trash2 size={12} />
                  </button>
                )}
              </div>
              <ul className="modgroups-items">
                {group.items.map(item => (
                  <li key={item.file} className={item.loaded ? '' : 'missing'}>
                    <span>{item.forbidden ? '! ' : ''}{item.file}</span>
                    <span className="modgroups-crc">
                      {item.crcs.length ? item.crcs.join(', ') : 'no CRC'}
                      {item.currentCrc ? ` (loaded ${item.currentCrc})` : item.loaded ? '' : ' (not loaded)'}
                    </span>
                  </li>
                ))}
              </ul>
              {(group.messages ?? []).map((m, i) => (
                <div key={i} className={`modgroups-message ${m.level}`}>{m.text}</div>
              ))}
            </div>
          ))}
          {state && state.hides.length > 0 && (
            <div className="modgroups-hides">{state.hides.length} hide pair(s) are applied to conflict results.</div>
          )}
          <div className="papyrus-log-head"><span>.MODGROUPS TEXT</span></div>
          <textarea className="modgroups-text" value={text} spellCheck={false} onChange={e => setText(e.target.value)}
                    placeholder={'[My Group]\nFirst.esp\n+Optional.esp\n!Forbidden.esp\nPinned.esp:1A2B3C4D'} />
          <div className="modgroups-actions">
            <label className="sidebar-action-btn modgroups-file">
              <Upload size={12} /> Load file
              <input type="file" accept=".modgroups,.txt,.ini" hidden onChange={e => void loadFile(e.target.files?.[0])} />
            </label>
            <button className="sidebar-action-btn" disabled={busy || !text.trim()}
                    onClick={() => run(() => host.ImportModGroups(text, false), true)}>
              Merge into groups
            </button>
            <button className="papyrus-run" disabled={busy || !text.trim()}
                    onClick={() => void replaceAll()}>
              Replace all groups
            </button>
          </div>
        </div>
      </div>
    </div>
  );
}
