import { useEffect, useRef } from 'react';
import { unsavedLabels } from '../core/unsavedWork';
import { useDialogs } from '../core/useDialogs';

export function useGuardedCloseTab<Id extends string>(close: (id: Id) => void) {
  const { confirm } = useDialogs();
  const latest = useRef(close);
  useEffect(() => { latest.current = close; });
  return async (id: Id) => {
    const labels = unsavedLabels(id);
    if (labels.length && !await confirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: `Closing the tab discards the unsaved ${labels.join(' and ')}.`,
    })) return;
    latest.current(id);
  };
}
