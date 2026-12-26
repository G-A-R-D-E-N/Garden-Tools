import type { ComponentProps } from 'react';
import RecordView from './RecordView';
import { useRecordUndo } from './recordUndo';

export default function RecordViewHarness(props: Omit<ComponentProps<typeof RecordView>, 'recordUndo'>) {
  const recordUndo = useRecordUndo('', async () => { await props.onReload(); });
  return <RecordView {...props} recordUndo={recordUndo} />;
}
