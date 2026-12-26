import { useEffect, useState } from 'react';
import { getBackend, getNif } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { BaseObjectItem } from '../placement/baseObjects';
import { meshAssetPath, parseAssetSources, recordSources, type SourceList } from './assetSources';

export const SOURCES_DEBOUNCE_MS = 200;
export const SOURCE_LIST_LIMIT = 25;

export interface AssetSourcesState {
  record: SourceList | null;
  model: SourceList | null;
  loading: boolean;
  error: string | null;
}

const EMPTY: AssetSourcesState = { record: null, model: null, loading: false, error: null };

export function useAssetSources(item: BaseObjectItem | null): AssetSourcesState {
  const formKey = item?.formKey ?? '';
  const modelPath = item?.modelPath ?? '';
  const key = formKey === '' ? '' : `${formKey}|${modelPath}`;
  const [done, setDone] = useState<{ key: string; state: AssetSourcesState } | null>(null);

  useEffect(() => {
    if (key === '') return;
    let live = true;
    const timer = setTimeout(async () => {
      const backend = getBackend();
      const nif = getNif();
      const errors: string[] = [];
      let record: SourceList | null = null;
      let model: SourceList | null = null;
      if (backend) {
        try {
          record = recordSources(JSON.parse(await backend.GetHistory(formKey)));
        } catch (e) {
          errors.push(`record: ${errorText(e)}`);
        }
      }
      if (nif?.ResolveAsset && modelPath !== '') {
        try {
          model = parseAssetSources(await nif.ResolveAsset(meshAssetPath(modelPath), false, SOURCE_LIST_LIMIT));
        } catch (e) {
          errors.push(`model: ${errorText(e)}`);
        }
      }
      if (live) setDone({ key, state: { record, model, loading: false, error: errors.length > 0 ? errors.join('; ') : null } });
    }, SOURCES_DEBOUNCE_MS);
    return () => { live = false; clearTimeout(timer); };
  }, [key, formKey, modelPath]);

  if (key === '') return EMPTY;
  return done?.key === key ? done.state : { ...EMPTY, loading: true };
}
