import { useEffect, useRef, useState } from 'react';
import { getNif } from '../../core/backend';
import { bridgeErrorText } from '../../core/errors';
import './weaponHost';
import { parseClipSearch, sourcesJson, type ClipSearch, type ClipSourceFields } from './weaponModel';

const NO_FIELDS: ClipSourceFields = { dataFolder: '', mo2Instance: '', profile: '', plugin: '', editorId: '' };

const text = (value: unknown) => (typeof value === 'string' ? value.trim() : '');

export function useClipSearch() {
  const [fields, setFields] = useState<ClipSourceFields>(NO_FIELDS);
  const [found, setFound] = useState<ClipSearch | null>(null);
  const [searching, setSearching] = useState(false);
  const [error, setError] = useState('');
  const sequence = useRef(0);

  useEffect(() => {
    const settings = window.chrome?.webview?.hostObjects?.settings;
    if (!settings?.GetSettings) return;
    let live = true;
    void (async () => {
      try {
        const saved = JSON.parse(await settings.GetSettings()) as { DataFolder?: unknown; Mo2InstancePath?: unknown };
        if (!live) return;
        setFields(current => ({
          ...current,
          dataFolder: current.dataFolder || text(saved.DataFolder),
          mo2Instance: current.mo2Instance || text(saved.Mo2InstancePath),
        }));
      } catch (failure) {
        if (live) setError(bridgeErrorText(failure));
      }
    })();
    return () => { live = false; };
  }, []);

  const setField = (key: keyof ClipSourceFields, value: string) => {
    sequence.current += 1;
    setSearching(false);
    setFound(null);
    setError('');
    setFields(current => ({ ...current, [key]: value }));
  };

  const find = async (): Promise<ClipSearch | undefined> => {
    const host = getNif();
    if (!host?.WeaponClips) return;
    const mine = ++sequence.current;
    setSearching(true);
    setFound(null);
    setError('');
    try {
      const reply = parseClipSearch(
        await host.WeaponClips(sourcesJson(fields), fields.plugin.trim(), fields.editorId.trim()));
      if (mine !== sequence.current) return;
      setFound(reply);
      return reply;
    } catch (failure) {
      if (mine === sequence.current) setError(bridgeErrorText(failure));
    } finally {
      if (mine === sequence.current) setSearching(false);
    }
  };

  return { fields, setField, found, searching, error, find, sources: sourcesJson(fields) };
}
