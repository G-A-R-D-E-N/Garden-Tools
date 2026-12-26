import { afterEach, expect, it, vi } from 'vitest';

afterEach(() => {
  vi.unstubAllGlobals();
  vi.resetModules();
});

function fetchMock(rpcResponse: unknown) {
  return vi.fn((url: string) => (url === '/events' ? new Promise<never>(() => {}) : Promise.resolve(rpcResponse)));
}

it.each([true, false])('uses HTTP RPC on loopback with WebView2 present: %s', async (hasWebView) => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: hasWebView ? { webview: { hostObjects: {} } } : undefined,
  });
  const fetchRpc = fetchMock({
    ok: true,
    json: async () => ({ ok: true, value: ['Smoke.esp'] }),
  });
  vi.stubGlobal('fetch', fetchRpc);

  await import('./hostbridge');

  expect(Reflect.get(window, '__FO4IDE_HTTP_BRIDGE__')).toBe(true);
  expect(await window.chrome?.webview?.hostObjects?.appInterop?.GetPlugins()).toBe('["Smoke.esp"]');
  expect(fetchRpc).toHaveBeenCalledWith('/rpc', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: 'appInterop', method: 'GetPlugins', args: [] }),
  });
});

it('includes RPC error type in thrown host-object failures', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  vi.stubGlobal('fetch', fetchMock({
    ok: true,
    json: async () => ({
      ok: false,
      type: 'PluginHasPendingChanges',
      error: 'Pending plugin edits would be discarded',
    }),
  }));

  await import('./hostbridge');

  await expect(window.chrome?.webview?.hostObjects?.appInterop?.LoadEnvironment())
    .rejects.toThrow('appInterop.LoadEnvironment: PluginHasPendingChanges: Pending plugin edits would be discarded');
});

it.each(['UnknownMethod', 'UnknownTarget'])('reports a host %s reply as not migrated', async (type) => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  vi.stubGlobal('fetch', fetchMock({
    ok: true,
    json: async () => ({ ok: false, type, error: 'Unknown masters RPC method: Reorder' }),
  }));

  await import('./hostbridge');

  await expect(window.chrome?.webview?.hostObjects?.masters?.Reorder('Mod.esp', '[]'))
    .rejects.toThrow(/^masters\.Reorder is not migrated to the Rust host yet\.$/);
});

it('exposes the swf host object over HTTP RPC', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const fetchRpc = fetchMock({
    ok: true,
    json: async () => ({ ok: true, value: '{"revision":0,"undo":0,"redo":0,"dirty":false}' }),
  });
  vi.stubGlobal('fetch', fetchRpc);

  await import('./hostbridge');

  expect(await window.chrome?.webview?.hostObjects?.swf?.State()).toBe(
    '{"revision":0,"undo":0,"redo":0,"dirty":false}',
  );
  expect(fetchRpc).toHaveBeenCalledWith('/rpc', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: 'swf', method: 'State', args: [] }),
  });
});

it('exposes the strings host object over HTTP RPC', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const fetchRpc = fetchMock({
    ok: true,
    json: async () => ({ ok: true, value: '[]' }),
  });
  vi.stubGlobal('fetch', fetchRpc);

  await import('./hostbridge');

  expect(await window.chrome?.webview?.hostObjects?.strings?.ListStringTables('Mod.esp', 'en')).toBe('[]');
  expect(fetchRpc).toHaveBeenCalledWith('/rpc', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: 'strings', method: 'ListStringTables', args: ['Mod.esp', 'en'] }),
  });
});

it('exposes the save host object over HTTP RPC', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const fetchRpc = fetchMock({
    ok: true,
    json: async () => ({ ok: true, value: 'C:\\Saves\\Save1.fos' }),
  });
  vi.stubGlobal('fetch', fetchRpc);

  await import('./hostbridge');

  expect(await window.chrome?.webview?.hostObjects?.save?.BrowseForSave()).toBe('C:\\Saves\\Save1.fos');
  expect(fetchRpc).toHaveBeenCalledWith('/rpc', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: 'save', method: 'BrowseForSave', args: [] }),
  });
});

it('uses HTTP RPC with the URL token even when Tauri IPC is present', async () => {
  const invoke = vi.fn();
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main?t=secret-token'),
    history: { replaceState: vi.fn() },
    chrome: undefined,
    __TAURI__: { core: { invoke } },
  });
  const fetchRpc = fetchMock({
    ok: true,
    json: async () => ({ ok: true, value: ['Smoke.esp'] }),
  });
  vi.stubGlobal('fetch', fetchRpc);

  await import('./hostbridge');
  sessionStorage.clear();

  expect(await window.chrome?.webview?.hostObjects?.appInterop?.GetPlugins()).toBe('["Smoke.esp"]');
  expect(fetchRpc).toHaveBeenCalledWith('/rpc', expect.objectContaining({
    headers: { 'Content-Type': 'application/json', 'X-FO4IDE-Token': 'secret-token' },
  }));
  expect(invoke).not.toHaveBeenCalled();
});

it('routes RPC through Tauri IPC when running in Tauri without a URL token', async () => {
  const invoke = vi.fn().mockResolvedValue({ ok: true, value: '{"ok":true}' });
  vi.stubGlobal('window', {
    location: new URL('http://tauri.localhost/#/main'),
    chrome: undefined,
    __TAURI__: { core: { invoke } },
  });
  const fetchSpy = vi.fn();
  vi.stubGlobal('fetch', fetchSpy);

  await import('./hostbridge');

  expect(await window.chrome?.webview?.hostObjects?.settings?.GetSettings()).toBe('{"ok":true}');
  expect(invoke).toHaveBeenCalledWith('rpc_invoke', {
    target: 'settings',
    method: 'GetSettings',
    args: [],
  });
  expect(fetchSpy).not.toHaveBeenCalled();
  expect(typeof window.chrome?.webview?.hostObjects?.settings?.BrowseFolder).toBe('function');
  expect(typeof window.chrome?.webview?.hostObjects?.settings?.BrowseFile).toBe('function');
  expect(typeof window.chrome?.webview?.hostObjects?.appInterop?.BrowseForMo2Folder).toBe('function');
  invoke.mockResolvedValueOnce({ ok: false, type: 'UnknownMethod' });
  await expect(window.chrome?.webview?.hostObjects?.assistant?.Ask('{}'))
    .rejects.toThrow('assistant.Ask is not migrated to the Rust host yet.');
  expect(typeof window.chrome?.webview?.hostObjects?.updater?.DownloadAndVerifyUpdate).toBe('function');
  await window.chrome?.webview?.hostObjects?.diagnostics?.AnalyzeCrashLog('crash.log', 'STACK TRACE');
  expect(invoke).toHaveBeenCalledWith('rpc_invoke', {
    target: 'diagnostics',
    method: 'AnalyzeCrashReport',
    args: ['STACK TRACE', false],
  });

  // cell.GetPlugins aliases to backend.GetActivePlugins
  invoke.mockResolvedValueOnce({ ok: true, value: '["Fallout4.esm"]' });
  expect(await window.chrome?.webview?.hostObjects?.cell?.GetPlugins()).toBe('["Fallout4.esm"]');
  expect(invoke).toHaveBeenCalledWith('rpc_invoke', {
    target: 'backend',
    method: 'GetActivePlugins',
    args: [],
  });

  // normalizeRpcResult stringifies JSON objects for classic Promise<string> methods
  invoke.mockResolvedValueOnce({ ok: true, value: { entries: [{ path: 'a.nif', size: 1 }], totalCount: 1 } });
  expect(await window.chrome?.webview?.hostObjects?.archive?.List('test.ba2', '', 100, 'simple'))
    .toBe('{"entries":[{"path":"a.nif","size":1}],"totalCount":1}');

  // normalizeRpcResult adapts records.SearchRecords `{ hits: [...] }` to classic `SearchHit[]`
  invoke.mockResolvedValueOnce({
    ok: true,
    value: { hits: [{ formKey: '024F55:Fallout4.esm', editorId: 'PipeGun', signature: 'WEAP', plugin: 'Fallout4.esm' }], truncated: false },
  });
  expect(await window.chrome?.webview?.hostObjects?.backend?.SearchRecords('PipeGun', 'WEAP'))
    .toBe('[{"FormKey":"024F55:Fallout4.esm","EditorID":"PipeGun","Type":"WEAP","Plugin":"Fallout4.esm"}]');

  // cell.ListCells adapts request object args & response shape (including worldspace cellCount)
  invoke.mockResolvedValueOnce({
    ok: true,
    value: {
      totalCount: 1,
      interiorCount: 1,
      exteriorCount: 0,
      matchedCount: 1,
      cells: [{ plugin: 'Fallout4.esm', formId: '0000DD6B', editorId: 'Vault111', name: 'Vault 111', isInterior: true }],
      worldspaces: [{ plugin: 'Fallout4.esm', formId: '0000003C', editorId: 'Commonwealth', name: 'Commonwealth' }],
    },
  });
  const cellsJson = JSON.parse(await window.chrome?.webview?.hostObjects?.cell?.ListCells?.({
    query: 'Vault', kind: 'interior', worldspace: '', plugin: '', sortBy: 'relevance', sortDir: 'asc', offset: 0, limit: 250,
  }) as string);
  expect(invoke).toHaveBeenCalledWith('rpc_invoke', {
    target: 'cell',
    method: 'ListCells',
    args: ['interior', 'Vault', 250],
  });
  expect(cellsJson.total).toBe(1);
  expect(cellsJson.items[0].formKey).toBe('0000DD6B:Fallout4.esm');
  expect(cellsJson.worldspaces[0].cellCount).toBe(0);

  // material.Inspect adds default `section: 'material'` to each field
  invoke.mockResolvedValueOnce({
    ok: true,
    value: { fileName: 'Barnacle.BGSM', format: 'BGSM', version: 2, fields: [{ name: 'bTileU', type: 'bool', value: 'true' }] },
  });
  const matJson = JSON.parse(await window.chrome?.webview?.hostObjects?.material?.Inspect('Barnacle.BGSM') as string);
  expect(matJson.fields[0]).toEqual({ name: 'bTileU', type: 'bool', value: 'true', section: 'material' });

  // cell.GetCellProperties & GetWorldProperties fill missing descriptor fields (targets, label, kind, min/max, multiple)
  invoke.mockResolvedValueOnce({
    ok: true,
    value: {
      cellFormKey: '000CA260:Fallout4.esm',
      cellEditorId: 'PrewarVault111',
      values: { Flags: 1, Water: null },
      descriptors: [{ name: 'Flags', readOnly: true }, { name: 'Water', readOnly: true }],
      gridX: null,
      gridY: null,
    },
  });
  const propsJson = JSON.parse(await window.chrome?.webview?.hostObjects?.cell?.GetCellProperties('000CA260:Fallout4.esm') as string);
  expect(propsJson.descriptors).toEqual([
    { name: 'Flags', readOnly: true, label: 'Flags', kind: 'scalar', minimum: 0, maximum: 0, multiple: false, targets: [] },
    { name: 'Water', readOnly: true, label: 'Water', kind: 'text', minimum: 0, maximum: 0, multiple: false, targets: [] },
  ]);

  invoke.mockResolvedValueOnce({
    ok: true,
    value: {
      formKey: '0000003C:Fallout4.esm',
      values: { Flags: 0 },
      descriptors: [{ name: 'Flags', readOnly: true }],
    },
  });
  const worldPropsJson = JSON.parse(await window.chrome?.webview?.hostObjects?.cell?.GetWorldProperties('0000003C:Fallout4.esm') as string);
  expect(worldPropsJson.descriptors[0]).toEqual({
    name: 'Flags', readOnly: true, label: 'Flags', kind: 'scalar', minimum: 0, maximum: 0, multiple: false, targets: [],
  });

  // dataFiles.Query maps to assets.ListAssets and returns DataFilesPage JSON
  invoke.mockResolvedValueOnce({
    ok: true,
    value: {
      roots: ['D:\\Data'],
      total: 1,
      items: [{
        relativePath: 'meshes\\armor\\helm.nif',
        extension: 'nif',
        size: 1234,
        source: 'archive',
        archivePath: 'D:\\Data\\Fallout4 - Meshes.ba2',
        winner: { label: 'Fallout4 - Meshes.ba2', archivePath: 'D:\\Data\\Fallout4 - Meshes.ba2' },
      }],
    },
  });
  const dfJson = JSON.parse(await window.chrome?.webview?.hostObjects?.dataFiles?.Query({
    extensions: ['.nif'],
    offset: 0,
    limit: 50,
  }) as string);
  expect(invoke).toHaveBeenCalledWith('rpc_invoke', {
    target: 'assets',
    method: 'ListAssets',
    args: ['nif', '', 2000, false],
  });
  expect(dfJson.noData).toBe(false);
  expect(dfJson.total).toBe(1);
  expect(dfJson.items[0]).toEqual({
    path: 'meshes/armor/helm.nif',
    provider: 'Fallout4 - Meshes.ba2',
    archive: 'Fallout4 - Meshes.ba2',
    size: 1234,
  });

  // quest.GetQuestStages falls back to papyrus.GetQuestStructure on PluginNotOpen
  invoke.mockResolvedValueOnce({
    ok: false,
    type: 'PluginNotOpen',
    error: 'Open the plugin in workspace before editing: Fallout4.esm',
  });
  invoke.mockResolvedValueOnce({
    ok: true,
    value: {
      stages: [{ index: 10, flags: 0, logs: [{ flags: 0, text: 'Exit the vault', stringId: 42, note: '' }] }],
      objectives: [],
      aliases: [],
    },
  });
  const stagesJson = JSON.parse(await window.chrome?.webview?.hostObjects?.backend?.GetQuestStages('Fallout4.esm', '01ED86:Fallout4.esm') as string);
  expect(stagesJson.stages).toEqual([
    {
      index: 10,
      flags: 0,
      logEntries: [{ flags: 0, logText: 'Exit the vault', note: '', logTextId: 42, conditionsUnreadable: true }],
    },
  ]);

  invoke.mockResolvedValueOnce({ ok: false, type: 'PluginNotOpen', error: 'Open the plugin in workspace before editing: Fallout4.esm' });
  invoke.mockResolvedValueOnce({ ok: false, type: 'PapyrusFailed', error: 'Quest structure decode failed' });
  await expect(window.chrome?.webview?.hostObjects?.backend?.GetQuestStages('Fallout4.esm', '01ED86:Fallout4.esm'))
    .rejects.toThrow('papyrus.GetQuestStructure: PapyrusFailed: Quest structure decode failed');

  // backend.GetRecordsGrid (JSON string from Rust) adapts to Spreadsheet GridData
  invoke.mockResolvedValueOnce({
    ok: true,
    value: JSON.stringify({
      total: 1,
      rows: [{ formKey: '024F55:Fallout4.esm', signature: 'WEAP', editorId: 'PipeGun', name: 'Pipe Pistol', flags: 0, deleted: false }],
    }),
  });
  const gridJson = JSON.parse(await window.chrome?.webview?.hostObjects?.backend?.GetRecordsGrid('Fallout4.esm', 'WEAP', 200, 0) as string);
  expect(gridJson.columns).toEqual(['FormKey', 'Signature', 'Name', 'Flags', 'Deleted']);
  expect(gridJson.rows[0].cells).toEqual(['024F55:Fallout4.esm', 'WEAP', 'Pipe Pistol', '0', 'No']);

  // save.AnalyzeSave derives missingPlugins & missingLightPlugins from plugins[] and copies header.level -> playerLevel
  invoke.mockResolvedValueOnce({
    ok: true,
    value: {
      path: 'C:\\Saves\\Save1.fos',
      header: { level: 12, playerName: 'Nora' },
      health: { missingPluginCount: 1, missingLightPluginCount: 1 },
      f4se: {},
      plugins: [
        { name: 'Fallout4.esm', isLight: false, missing: false },
        { name: 'Removed.esp', isLight: false, missing: true },
        { name: 'Removed.esl', isLight: true, missing: true },
      ],
    },
  });
  const saveRes = await (window.chrome?.webview?.hostObjects?.save as unknown as {
    AnalyzeSave: (p: string) => Promise<{
      fileSize: number;
      header: { playerLevel: number; saveVersion: number };
      health: { missingPlugins: string[]; missingLightPlugins: string[]; unattachedInstanceIds: number[] };
      scripts: unknown[];
      activeThreads: unknown[];
      globals: unknown[];
      changeForms: unknown[];
    }>;
  }).AnalyzeSave('C:\\Saves\\Save1.fos');
  expect(saveRes.fileSize).toBe(0);
  expect(saveRes.header.playerLevel).toBe(12);
  expect(saveRes.health.missingPlugins).toEqual(['Removed.esp']);
  expect(saveRes.health.missingLightPlugins).toEqual(['Removed.esl']);
  expect(saveRes.health.unattachedInstanceIds).toEqual([]);
  expect(saveRes.scripts).toEqual([]);
  expect(saveRes.activeThreads).toEqual([]);
  expect(saveRes.globals).toEqual([]);
  expect(saveRes.changeForms).toEqual([]);

  // quest.GetQuestStages bare array adapts to wrapped { stages: [{ logEntries }] }
  invoke.mockResolvedValueOnce({
    ok: true,
    value: [{ index: 20, flags: 0, logs: [{ flags: 0, text: 'Meet Codsworth', stringId: 7, note: '' }] }],
  });
  const directStages = JSON.parse(await window.chrome?.webview?.hostObjects?.backend?.GetQuestStages('Fallout4.esm', '01ED86:Fallout4.esm') as string);
  expect(directStages.stages[0].logEntries[0].logText).toBe('Meet Codsworth');
});

it('adapts classic calls and replies over HTTP RPC the same way as over Tauri IPC', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const fetchRpc = fetchMock({
    ok: true,
    json: async () => ({
      ok: true,
      value: { hits: [{ formKey: '024F55:Fallout4.esm', editorId: 'PipeGun', signature: 'WEAP', plugin: 'Fallout4.esm' }] },
    }),
  });
  vi.stubGlobal('fetch', fetchRpc);

  await import('./hostbridge');

  expect(await window.chrome?.webview?.hostObjects?.backend?.SearchRecords('PipeGun', 'WEAP'))
    .toBe('[{"FormKey":"024F55:Fallout4.esm","EditorID":"PipeGun","Type":"WEAP","Plugin":"Fallout4.esm"}]');
  expect(fetchRpc).toHaveBeenCalledWith('/rpc', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ target: 'records', method: 'SearchRecords', args: ['PipeGun', 'WEAP', 200] }),
  });
});

it('preserves native WebView2 postMessage when installing the bridge', async () => {
  const nativePostMessage = vi.fn();
  const nativeWebview = {
    hostObjects: {},
    postMessage(msg: unknown) {
      nativePostMessage(this, msg);
    },
  };
  const invoke = vi.fn().mockResolvedValue({ ok: true, value: '{}' });
  vi.stubGlobal('window', {
    location: new URL('http://tauri.localhost/#/main'),
    chrome: { webview: nativeWebview },
    __TAURI__: { core: { invoke } },
  });

  await import('./hostbridge');

  (window.chrome?.webview as unknown as { postMessage: (msg: unknown) => void }).postMessage('ping');
  expect(nativePostMessage).toHaveBeenCalledWith(nativeWebview, 'ping');
});

it('disables native file dialog methods when the HTTP host reports X-FO4IDE-File-Dialogs: false', async () => {
  vi.stubGlobal('window', {
    location: new URL('http://127.0.0.1:49152/#/main'),
    chrome: undefined,
  });
  const open = new ReadableStream<Uint8Array>({ start() {} });
  vi.stubGlobal('fetch', vi.fn().mockResolvedValue({
    ok: true,
    body: open,
    headers: new Headers({ 'X-FO4IDE-File-Dialogs': 'false' }),
  }));

  await import('./hostbridge');
  await Promise.resolve();

  expect(window.chrome?.webview?.hostObjects?.settings?.BrowseFolder).toBeUndefined();
  expect(window.chrome?.webview?.hostObjects?.settings?.BrowseFile).toBeUndefined();
  expect(window.chrome?.webview?.hostObjects?.appInterop?.BrowseForMo2Folder).toBeUndefined();
});

it('offers ported methods so panels can feature detect them', async () => {
  vi.stubGlobal('window', { location: new URL('http://127.0.0.1:49152/#/main'), chrome: undefined });
  vi.stubGlobal('fetch', fetchMock({ ok: true, json: async () => ({ ok: true, value: null }) }));

  await import('./hostbridge');

  expect(window.chrome?.webview?.hostObjects?.hkx?.ProjectCheck).toBeTypeOf('function');
  expect(window.chrome?.webview?.hostObjects?.cell?.GetCellLand).toBeTypeOf('function');
});

it('merges open workspace sessions into the classic active plugin list', async () => {
  vi.stubGlobal('window', { location: new URL('http://127.0.0.1:49152/#/main'), chrome: undefined });
  vi.stubGlobal('fetch', vi.fn((url: string, init?: { body: string }) => {
    if (url === '/events') return new Promise<never>(() => {});
    const value = JSON.parse(init?.body ?? '{}').target === 'workspace'
      ? { plugins: [{ name: 'Mod.esp', dirty: true }] }
      : '["Mod.esp"]';
    return Promise.resolve({ ok: true, json: async () => ({ ok: true, value }) });
  }));

  await import('./hostbridge');

  const rows = JSON.parse(String(await window.chrome?.webview?.hostObjects?.backend?.GetActivePlugins()));
  expect(rows).toMatchObject([{ Name: 'Mod.esp', Pending: true }]);
});
