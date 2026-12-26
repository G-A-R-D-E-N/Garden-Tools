import { renderHook, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it } from 'vitest';
import { refEntries, useRecordScans } from './useRecordScans';

describe('refEntries', () => {
  it('folds Rust reference hits into one row per referencing record', () => {
    const hit = { plugin: 'A.esm', formKey: '000800:A.esm', sourcePlugin: 'B.esp', editorId: 'List', signature: 'LVLI' };
    expect(refEntries([hit, hit] as never)).toEqual(
      [{ Plugin: 'B.esp', FormKey: '000800:A.esm', EditorID: 'List', Type: 'LVLI', Refs: 2 }]);
  });

  it('leaves classic rows alone', () => {
    const rows = [{ Plugin: 'A.esm', FormKey: '000800:A.esm', EditorID: '', Type: 'QUST' }];
    expect(refEntries(rows)).toBe(rows);
  });
});

describe('useRecordScans', () => {
  afterEach(() => { delete window.chrome; });

  // Regression: awaiting the problem check first leaves the History tab reading for as long as the check runs.
  it('shows history while the problem check is still running', async () => {
    const backend = {
      GetProblems: () => new Promise<string>(() => {}),
      GetHistory: async () => '[{"Plugin":"A.esm"}]',
    };
    window.chrome = { webview: { hostObjects: { backend: backend as never }, addEventListener: () => {}, removeEventListener: () => {} } };
    const revision = {};
    const { result } = renderHook(() => useRecordScans('000800:A.esm', 'history', revision));
    await waitFor(() => expect(result.current.history).toEqual([{ Plugin: 'A.esm' }]));
    expect(result.current.problems).toBeNull();
  });
});
