import { useEffect, useState } from 'react';
import { copy, type SegmentTable } from './segmentsModel';

export type SegmentDraft = ReturnType<typeof useSegmentDraft>;

export function useSegmentDraft(onDirtyChange: ((dirty: boolean) => void) | undefined) {
  const [table, setTable] = useState<SegmentTable | null>(null);
  const [draft, setDraft] = useState<SegmentTable | null>(null);
  const [startsText, setStartsText] = useState('');
  const [cutTexts, setCutTexts] = useState<string[]>([]);
  const [dirty, setDirty] = useState(false);
  const setDirtyFlag = (next: boolean) => { setDirty(next); onDirtyChange?.(next); };
  useEffect(() => () => onDirtyChange?.(false), [onDirtyChange]);

  const show = (next: SegmentTable) => {
    setTable(next);
    setDraft(copy(next));
    setStartsText(next.segmentStarts.join(', '));
    setCutTexts(next.userData.map(user => user.cutOffsets.join(', ')));
    setDirtyFlag(false);
  };
  const clear = () => { setTable(null); setDraft(null); };
  const edit = (change: (next: SegmentTable) => void) => {
    setDraft(prev => {
      if (!prev) return prev;
      const next = copy(prev);
      change(next);
      return next;
    });
    setDirtyFlag(true);
  };
  const editStarts = (text: string) => { setStartsText(text); setDirtyFlag(true); };
  const editCut = (index: number, text: string) => {
    setCutTexts(prev => prev.map((old, i) => (i === index ? text : old)));
    setDirtyFlag(true);
  };

  return { table, draft, startsText, cutTexts, dirty, show, clear, edit, editStarts, editCut };
}
