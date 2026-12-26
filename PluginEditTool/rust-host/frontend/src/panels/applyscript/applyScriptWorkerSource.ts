import type { WorkerLike } from './applyScriptRunner';

export const WORKER_SOURCE = String.raw`(function (scope) {
  'use strict';
  var post = scope.postMessage.bind(scope);
  var pending = new Map();
  var nextId = 1;
  var ctx = null;
  var unreported = 0;

  var BLOCKED = ['fetch', 'XMLHttpRequest', 'importScripts', 'WebSocket', 'EventSource', 'WebTransport',
    'Worker', 'SharedWorker', 'BroadcastChannel', 'indexedDB', 'caches', 'postMessage'];
  BLOCKED.forEach(function (name) {
    var blocked = function () { throw new Error(name + ' is not available in Apply Script'); };
    try {
      Object.defineProperty(scope, name, { value: blocked, writable: false, configurable: false });
    } catch (e) { try { scope[name] = blocked; } catch (e2) { void e2; } }
  });

  function parse(value) { return typeof value === 'string' ? JSON.parse(value) : value; }
  function fmt(v) {
    if (typeof v === 'string') return v;
    try { return JSON.stringify(v); } catch (e) { return String(v); }
  }
  function flushVisits() {
    if (unreported > 0) { post({ t: 'visit', n: unreported }); unreported = 0; }
  }
  function call(method, args) {
    flushVisits();
    return new Promise(function (resolve, reject) {
      var id = nextId++;
      pending.set(id, { resolve: resolve, reject: reject });
      post({ t: 'call', id: id, method: method, args: args });
    });
  }

  function tryParse(value) {
    if (typeof value !== 'string') return value;
    try { return JSON.parse(value); } catch (e) { return value; }
  }
  function text(value) {
    if (typeof value === 'number' && !isFinite(value)) throw new Error('Value must be a finite number');
    return String(value);
  }
  function toNumber(value) {
    if (typeof value !== 'string' || value.trim() === '') return undefined;
    var n = Number(value.trim());
    return isFinite(n) ? n : undefined;
  }
  function pluginOf(x) {
    var name = typeof x === 'string' ? x : x && x.plugin;
    if (typeof name !== 'string' || name === '') throw new Error('Expected a plugin name or a record');
    return name;
  }
  function recRef(x) {
    if (!x || typeof x.plugin !== 'string' || typeof x.formKey !== 'string' || !x.plugin || !x.formKey) {
      throw new Error('Expected a record with plugin and formKey');
    }
    return x;
  }
  var FLAG_KEYS = ['persistent', 'visibleWhenDistant', 'initiallyDisabled', 'deleted'];

  function makeHandle(plugin, signature, formKey, editorId) {
    var tree = null;
    var h = {
      plugin: plugin,
      signature: signature,
      formKey: formKey,
      editorId: editorId,
      read: async function () {
        if (!tree) {
          var nodes = parse(await call('GetRecordTree', [plugin, formKey]));
          var loaded = Object.create(null);
          (Array.isArray(nodes) ? nodes : []).forEach(function (node) { loaded[node.key] = node.value; });
          tree = loaded;
        }
        return tree;
      },
      getPath: async function (path) { return (await h.read())[String(path)]; },
      getNumber: async function (path) { return toNumber(await h.getPath(path)); },
      getInt: async function (path) {
        var n = toNumber(await h.getPath(path));
        return n !== undefined && Number.isInteger(n) ? n : undefined;
      },
      setPath: async function (path, value) {
        path = String(path);
        value = text(value);
        var result = await call('SetField', [plugin, formKey, path, value]);
        if (tree) tree[path] = value;
        return result;
      },
      setEditorId: async function (value) {
        value = String(value);
        var result = await call('SetField', [plugin, formKey, 'EDID', value]);
        h.editorId = value;
        if (tree) tree.EDID = value;
        return result;
      },
      setName: async function (value) {
        var result = await call('SetRecordName', [plugin, formKey, String(value)]);
        tree = null;
        return result;
      },
      setFlags: async function (flags) {
        flags = flags || {};
        Object.keys(flags).forEach(function (k) {
          if (FLAG_KEYS.indexOf(k) < 0) throw new Error('Unknown flag "' + k + '"; use ' + FLAG_KEYS.join(', '));
        });
        return call('SetRecordFlags', [plugin, formKey].concat(FLAG_KEYS.map(function (k) {
          return typeof flags[k] === 'boolean' ? flags[k] : null;
        })));
      },
      addListItem: function (field, value) { return call('AddListItem', [plugin, formKey, String(field), text(value)]); },
      removeListItem: function (field, value) { return call('RemoveListItem', [plugin, formKey, String(field), text(value)]); },
      formListEntries: async function () {
        var result = parse(await call('GetFormListEntries', [plugin, formKey]));
        return result && result.entries ? result.entries : [];
      },
      addFormListEntry: function (entry, index) {
        var args = [plugin, formKey, String(entry)];
        if (index !== undefined) args.push(Number(index));
        return call('AddFormListEntry', args);
      },
      removeFormListEntry: function (index) { return call('RemoveFormListEntry', [plugin, formKey, Number(index)]); },
      insertFormLink: function (basePath, index, target) {
        return call('InsertFormLinkListElement', [plugin, formKey, String(basePath), Number(index), String(target)]);
      },
      removeFormLink: function (basePath, index) {
        return call('RemoveFormLinkListElement', [plugin, formKey, String(basePath), Number(index)]);
      },
      versions: async function () {
        var rows = parse(await call('GetRecordPluginMatrix', [formKey]));
        return (Array.isArray(rows) ? rows : []).map(function (row) {
          var v = makeHandle(row.Plugin, signature, formKey, editorId);
          v.isOverride = !!row.IsOverride;
          v.isWinner = !!row.IsWinner;
          v.loadOrder = row.LoadOrder;
          return v;
        });
      },
      master: async function () { var all = await h.versions(); return all.length ? all[0] : null; },
      winning: async function () {
        var all = await h.versions();
        for (var i = all.length - 1; i >= 0; i--) if (all[i].isWinner) return all[i];
        return all.length ? all[all.length - 1] : null;
      },
      overrides: async function () { return (await h.versions()).filter(function (v) { return v.isOverride; }); },
      copyAsOverride: function (target, options) { return copyAsOverride(h, target, options); },
      copyAsNew: function (target, newEditorId) { return copyAsNew(h, target, newEditorId); },
      delete: function () { return call('DeleteRecord', [plugin, formKey]); }
    };
    return h;
  }

  async function copyAsOverride(rec, target, options) {
    rec = recRef(rec);
    target = pluginOf(target);
    options = options || {};
    var message = await call('CopyAsOverride', [rec.plugin, rec.formKey, target, !!options.overwrite, !!options.allowLosing]);
    var copy = makeHandle(target, rec.signature, rec.formKey, rec.editorId);
    copy.message = message;
    return copy;
  }

  async function copyAsNew(rec, target, newEditorId) {
    rec = recRef(rec);
    target = pluginOf(target);
    var message = await call('CopyAsNewRecord', [rec.plugin, rec.formKey, target, newEditorId === undefined ? '' : String(newEditorId)]);
    if (message === 'dry-run') return { dryRun: true, plugin: target, message: message };
    var match = /as NEW record (\S+:.*?\.(?:esp|esm|esl))/i.exec(String(message));
    if (!match) throw new Error('Unexpected CopyAsNewRecord reply: ' + message);
    var copy = makeHandle(target, rec.signature, match[1], newEditorId === undefined ? '' : String(newEditorId));
    copy.message = message;
    return copy;
  }

  function csvCell(value) {
    var cell = value === null || value === undefined ? '' : String(value);
    return /[",\r\n]/.test(cell) ? '"' + cell.replace(/"/g, '""') + '"' : cell;
  }
  function toCsv(rows) {
    if (!Array.isArray(rows)) throw new Error('exportCsv needs an array of rows');
    var lines = [];
    if (rows.length && !Array.isArray(rows[0])) {
      var keys = [];
      rows.forEach(function (row) {
        Object.keys(row || {}).forEach(function (k) { if (keys.indexOf(k) < 0) keys.push(k); });
      });
      lines.push(keys.map(csvCell).join(','));
      rows.forEach(function (row) { lines.push(keys.map(function (k) { return csvCell((row || {})[k]); }).join(',')); });
    } else {
      rows.forEach(function (row) { lines.push(row.map(csvCell).join(',')); });
    }
    return lines.join('\r\n') + '\r\n';
  }

  function makeRecord(plugin, signature, columns, row) {
    var h = makeHandle(plugin, signature, row.formKey, row.editorId);
    var fields = Object.create(null);
    var editable = Object.create(null);
    columns.forEach(function (column, i) {
      fields[column] = row.cells[i];
      editable[column] = !!(row.editable && row.editable[i]);
    });
    function resolve(name) {
      name = String(name);
      if (name in fields) return name;
      for (var i = 0; i < columns.length; i++) {
        if (columns[i].slice(-(name.length + 1)) === '\\' + name) return columns[i];
      }
      return null;
    }
    h.fields = fields;
    h.get = function (name) { var c = resolve(name); return c === null ? undefined : fields[c]; };
    h.canEdit = function (name) { var c = resolve(name); return c !== null && editable[c]; };
    h.set = async function (name, value) {
      var c = resolve(name);
      if (c === null) {
        if (String(name).indexOf('\\') < 0) throw new Error('No field "' + name + '" on ' + row.formKey);
        c = String(name);
      }
      await h.setPath(c, value);
      if (c in fields) fields[c] = String(value);
    };
    return h;
  }

  function makeApi() {
    var api = {
      plugins: ctx.plugins.slice(),
      signature: ctx.signature,
      dryRun: ctx.dryRun,
      log: function () { post({ t: 'log', text: Array.prototype.map.call(arguments, fmt).join(' ') }); },
      progress: function (done, total) {
        done = Number(done); total = Number(total);
        if (Number.isFinite(done) && Number.isFinite(total)) post({ t: 'progress', done: done, total: total });
      },
      referencedBy: async function (formKey) { return parse(await call('GetReferencedBy', [String(formKey)])); },
      record: async function (formKey, plugin) {
        var d = parse(await call('GetRecordDetails', [String(formKey)]));
        return makeHandle(plugin || d.Winner, d.Signature, d.FormKey, d.EditorId);
      },
      search: async function (options) {
        options = typeof options === 'string' ? { text: options } : options || {};
        var query = [String(options.text || ''), String(options.signature || ''),
          String(options.formKey || ''), String(options.editorIdContains || ''), String(options.editorId || '')];
        // Constraint: a filtered search returns at most 500 rows, so ask from the next offset until a page is short.
        var filtered = query.slice(2).some(Boolean);
        var hits = [];
        var page;
        do {
          page = parse(await call('SearchRecords', query.concat(hits.length)));
          page = Array.isArray(page) ? page : [];
          hits = hits.concat(page);
        } while (filtered && page.length === 500);
        var seen = Object.create(null);
        return hits.filter(function (hit) {
          if (seen[hit.FormKey]) return false;
          seen[hit.FormKey] = true;
          return true;
        });
      },
      find: async function (idOrKey, signature) {
        idOrKey = String(idOrKey).trim();
        var byKey = /^[0-9a-fA-F]{1,8}:.+$/.test(idOrKey);
        var hits = await api.search({ signature: signature, formKey: byKey ? idOrKey : '', editorId: byKey ? '' : idOrKey });
        var wanted = idOrKey.toLowerCase();
        var hit = byKey ? hits[0] : hits.filter(function (h) { return String(h.EditorID || '').toLowerCase() === wanted; })[0];
        return hit ? api.record(hit.FormKey) : null;
      },
      copyAsOverride: copyAsOverride,
      copyAsNew: copyAsNew,
      copyAsOverrideMany: async function (records, target, options) {
        options = options || {};
        target = pluginOf(target);
        var items = Array.prototype.map.call(records, function (r) { r = recRef(r); return { source: r.plugin, formKey: r.formKey }; });
        if (!items.length) return null;
        return tryParse(await call('CopyAsOverrideMany', [JSON.stringify(items), target, !!options.overwrite, !!options.allowLosing]));
      },
      createRecord: async function (plugin, signature, spec) {
        plugin = pluginOf(plugin);
        var payload = typeof spec === 'string' ? { schema: true, editorId: spec } : spec || { schema: true };
        var raw = await call('CreateRecord', [plugin, String(signature), payload]);
        if (raw === 'dry-run') return { dryRun: true, plugin: plugin };
        var created = parse(raw);
        return makeHandle(plugin, String(signature), created.formKey, typeof spec === 'string' ? spec : (payload.editorId || ''));
      },
      deleteRecord: function (rec) { rec = recRef(rec); return call('DeleteRecord', [rec.plugin, rec.formKey]); },
      masters: async function (plugin) {
        var listed = parse(await call('ListMasters', [pluginOf(plugin)]));
        return listed && listed.masters ? listed.masters : [];
      },
      addMasters: function (plugin, names) {
        return call('AddMasters', [pluginOf(plugin), [].concat(names).map(String).join(',')]);
      },
      cleanUnusedMasters: function (plugin, apply) { return call('CleanUnusedMasters', [pluginOf(plugin), apply !== false]); },
      eslEligibility: async function (plugin) { return tryParse(await call('CheckEslEligibility', [pluginOf(plugin)])); },
      createPlugin: async function (name) {
        name = String(name).trim();
        if (name && !/\.(esp|esm|esl)$/i.test(name)) name += '.esp';
        var message = await call('CreatePlugin', [name]);
        return { name: name, message: message };
      },
      exportText: function (name, content, mime) {
        post({ t: 'export', name: String(name), mime: String(mime || 'text/plain'), text: String(content) });
      },
      exportCsv: function (name, rows) {
        post({ t: 'export', name: String(name), mime: 'text/csv', text: toCsv(rows) });
      },
      records: async function* (options) {
        options = options || {};
        var plugins = options.plugins || ctx.plugins;
        var wanted = options.signature !== undefined ? options.signature : ctx.signature;
        for (var p = 0; p < plugins.length; p++) {
          var plugin = plugins[p];
          var signatures = wanted ? [wanted] : parse(await call('GetPluginRecordTypes', [plugin]))
            .map(function (s) { return String(s).replace(/\s*\(\d+\)\s*$/, ''); });
          for (var s = 0; s < signatures.length; s++) {
            var offset = 0;
            var total = Infinity;
            while (offset < total) {
              var grid = parse(await call('GetRecordsGrid', [plugin, signatures[s], 200, offset]));
              if (grid.error) throw new Error(grid.error);
              var rows = grid.rows || [];
              if (!rows.length) {
                if (offset === 0) post({ t: 'log', text: 'No ' + signatures[s] + ' records in ' + plugin });
                break;
              }
              total = grid.total;
              try {
                for (var r = 0; r < rows.length; r++) {
                  unreported++;
                  if (unreported >= 50) flushVisits();
                  yield makeRecord(plugin, signatures[s], grid.columns, rows[r]);
                }
              } finally { flushVisits(); }
              offset += rows.length;
            }
          }
        }
      }
    };
    return api;
  }

  function run() {
    scope.applyScript(makeApi()).then(
      function () { flushVisits(); post({ t: 'done' }); },
      function (e) { flushVisits(); post({ t: 'error', message: e && e.message ? e.message : String(e) }); }
    );
  }

  scope.onmessage = function (event) {
    var m = event.data;
    if (!m || typeof m !== 'object') return;
    if (m.t === 'run' && !ctx) {
      ctx = m.ctx;
      run();
    } else if (m.t === 'result' || m.t === 'fail') {
      var waiter = pending.get(m.id);
      if (!waiter) return;
      pending.delete(m.id);
      if (m.t === 'result') waiter.resolve(m.value); else waiter.reject(new Error(m.message));
    }
  };
})`;

// Constraint: the page CSP forbids eval, so the user script is part of the worker's own source.
export function workerScript(code: string): string {
  return `${WORKER_SOURCE}(self);\nself.applyScript = async function (api) {\n${code}\n};`;
}

export function createScriptWorker(code: string): WorkerLike {
  const url = URL.createObjectURL(new Blob([workerScript(code)], { type: 'text/javascript' }));
  let worker: Worker;
  try {
    worker = new Worker(url);
  } catch (e) {
    URL.revokeObjectURL(url);
    throw e;
  }
  const terminate = worker.terminate.bind(worker);
  worker.terminate = () => { URL.revokeObjectURL(url); terminate(); };
  return worker as unknown as WorkerLike;
}
