import { useEffect, useState } from 'react';
import { getBackend } from '../../core/backend';
import { isEmptyLinkValue } from './recordModel';

export function useLabel(formKey: string): string {
  const [labels, setLabels] = useState<Record<string, string>>({});
  useEffect(() => {
    const b = getBackend();
    if (!b || isEmptyLinkValue(formKey) || labels[formKey] !== undefined) return;
    let live = true;
    void Promise.resolve().then(() => b.ResolveFormKeyLabels(formKey))
      .then(raw => { if (live) setLabels(prev => ({ ...prev, ...JSON.parse(raw) })); })
      .catch(() => undefined);
    return () => { live = false; };
  }, [formKey, labels]);
  return isEmptyLinkValue(formKey) ? 'None' : labels[formKey] ?? formKey;
}
