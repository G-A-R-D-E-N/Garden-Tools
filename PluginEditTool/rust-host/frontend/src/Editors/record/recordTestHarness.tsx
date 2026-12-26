import { vi, type Mock } from 'vitest';
import type { ScalarPresentation } from '../../core/backend';

export interface RowSpec { value: string; ref?: boolean; editable?: boolean; presentation?: ScalarPresentation }

export function matrixJson(type: string, formKey: string, plugin: string, editorId: string, rows: Record<string, string | RowSpec>, extraPlugins: string[] = []) {
  const plugins = [plugin, ...extraPlugins];
  return JSON.stringify({
    FormKey: formKey, EditorID: editorId, Type: type, Winner: plugin, Plugins: plugins, Level: 'onlyone',
    Rows: [{ Field: 'EDID', Values: [editorId], Editable: [true], EditKind: 'Text', Group: 'Semantic' }, ...Object.entries(rows).map(([path, spec]) => {
      const s: RowSpec = typeof spec === 'string' ? { value: spec } : spec;
      return {
        Field: path.startsWith(`${type}\\`) ? path : `${type}\\${path}`, Values: [s.value], Editable: [s.editable ?? true],
        EditKind: s.ref ? 'Ref' : 'Text', Group: 'Semantic', ...(s.presentation ? { Presentation: s.presentation } : {}),
      };
    })],
  });
}

export function stubRecordBackend(overrides: Record<string, unknown> = {}) {
  const backend = {
    GetEditablePlugins: vi.fn(async () => '["Patch.esp"]'),
    ResolveFormKeyLabels: vi.fn(async (csv: string) => JSON.stringify(Object.fromEntries(csv.split(',').map(k => [k, `Label ${k}`])))),
    SetField: vi.fn<(...args: unknown[]) => Promise<string>>(async () => 'ok'),
    GetConflictMatrix: vi.fn(async () => 'null'),
    SearchRecords: vi.fn(async () => '[]'),
    ...overrides,
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend } } });
  return backend as typeof backend & Record<string, Mock<(...args: unknown[]) => Promise<unknown>>>;
}
