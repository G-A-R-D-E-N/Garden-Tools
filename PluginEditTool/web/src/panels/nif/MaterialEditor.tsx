import { toHex, fromHex } from '../../util/colorHex';
import { useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react';
import { Save, RotateCcw, ChevronDown, ChevronRight, Undo2 } from 'lucide-react';
import type { MaterialHost, MaterialField } from '../../core/backend';




const parseColor = (s: string): number[] => {
  const parts = s.split(',').map(x => Number(x.trim()));
  return parts.length === 3 && parts.every(n => !Number.isNaN(n)) ? parts : [0, 0, 0];
};
const formatColor = (arr: number[]) => arr.map(n => Number(n.toFixed(3))).join(', ');


export default function MaterialEditor(
  { fields, path, material, stagedCopy = false, onSaved, onDirtyChange, appendLog }: {
    fields: MaterialField[];
    path: string;
    stagedCopy?: boolean;
    material: MaterialHost;
    onSaved: () => void;
    onDirtyChange: (dirty: boolean) => void;
    appendLog: (line: string) => void;
  }
) {
  const [prevPath, setPrevPath] = useState(path);
  const [edits, setEdits] = useState<Record<string, string>>({});
  const [headerOpen, setHeaderOpen] = useState(false);
  const [saving, setSaving] = useState(false);
  const saveRequestRef = useRef(0);

  if (prevPath !== path) {
    setPrevPath(path);
    setEdits({});
    setHeaderOpen(false);
    setSaving(false);
  }

  useLayoutEffect(() => {
    const ref = saveRequestRef;
    return () => { ref.current++; };
  }, [path]);

  const orig = useMemo(() => {
    const m: Record<string, string> = {};
    for (const f of fields) m[f.name] = f.value;
    return m;
  }, [fields]);

  const dirtyKeys = Object.keys(edits);
  const dirtyCount = dirtyKeys.length;

  useEffect(() => {
    onDirtyChange(dirtyCount > 0);
    return () => onDirtyChange(false);
  }, [dirtyCount, onDirtyChange]);

  const cur = (f: MaterialField) => (f.name in edits ? edits[f.name] : f.value);
  const setVal = (name: string, value: string) => setEdits(prev => {
    const next = { ...prev };
    if (value === orig[name]) delete next[name];
    else next[name] = value;
    return next;
  });
  const revertField = (name: string) => setEdits(prev => {
    const next = { ...prev };
    delete next[name];
    return next;
  });
  const revertAll = () => setEdits({});
  const toggleHeader = () => setHeaderOpen(o => !o);
  const isDirty = (name: string) => name in edits;

  const doSave = async () => {
    if (!dirtyCount || saving) return;
    if (stagedCopy) {
      appendLog('✗ this is a temporary copy of a dropped material -- use Browse… to open the original file to save');
      return;
    }
    const requestId = ++saveRequestRef.current;
    const targetPath = path;
    const sent = { ...edits };
    const payload = JSON.stringify(sent);
    const name = targetPath.split(/[\\/]/).pop() || targetPath;
    setSaving(true);
    try {
      const res = await material.SetFields(targetPath, payload, '');
      const ok = /^Set \d+ field/.test(res);
      if (requestId !== saveRequestRef.current) {
        appendLog(`${ok ? '✓' : '✗'} ${ok ? `saved ${name} (${res})` : `save failed ${name} -- ${res}`}`);
        return;
      }
      appendLog(`${ok ? '✓' : '✗'} ${ok ? res : 'save failed -- ' + res}`);
      if (ok) {
        setEdits(prev => {
          const next = { ...prev };
          for (const [k, v] of Object.entries(sent)) if (next[k] === v) delete next[k];
          return next;
        });
      }
      onSaved();
    } catch (e) {
      const msg = e instanceof Error ? e.message : String(e);
      if (requestId !== saveRequestRef.current) {
        appendLog(`✗ save failed ${name} -- ${msg}`);
        return;
      }
      appendLog('✗ save failed -- ' + msg);
    } finally {
      if (requestId === saveRequestRef.current) setSaving(false);
    }
  };

  const materialFields = fields.filter(f => f.section === 'material');
  const headerFields = fields.filter(f => f.section === 'header');

  return (
    <div className="nif-editor">
      <div className="nif-editor-scroll">
        <div className="nif-egroup">
          <div className="nif-egroup-head">Material <span className="nif-egroup-count">{materialFields.length}</span></div>
          <div className="nif-efields">
            {materialFields.map(f => (
              <MaterialFieldRow key={f.name} field={f} value={cur(f)} dirty={isDirty(f.name)} disabled={saving}
                onChange={v => setVal(f.name, v)} onRevert={() => revertField(f.name)} />
            ))}
          </div>
        </div>

        {headerFields.length > 0 && (
          <div className="nif-egroup">
            <button className="nif-eblock-head" onClick={toggleHeader}>
              {headerOpen ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
              <span className="nif-eblock-name">Header (tiling, alpha blend, ...)</span>
              <span className="nif-eblock-type">{headerFields.length}</span>
            </button>
            {headerOpen && (
              <div className="nif-efields">
                {headerFields.map(f => (
                  <MaterialFieldRow key={f.name} field={f} value={cur(f)} dirty={isDirty(f.name)} disabled={saving}
                    onChange={v => setVal(f.name, v)} onRevert={() => revertField(f.name)} />
                ))}
              </div>
            )}
          </div>
        )}
      </div>

      <div className="nif-editor-footer">
        <span className={`nif-dirty-count ${dirtyCount ? 'on' : ''}`}>
          {dirtyCount ? `${dirtyCount} unsaved change${dirtyCount > 1 ? 's' : ''}` : 'No changes'}
        </span>
        <div className="nif-editor-actions">
          <span className="nif-dirty-count" title={path}>{stagedCopy ? 'Temporary copy -- Browse… to the original to save: ' : 'Save target: '}{path.split(/[\\/]/).pop()}</span>
          <button className="sidebar-action-btn" disabled={!dirtyCount || saving} onClick={revertAll} title="Discard all changes">
            <RotateCcw size={13} /> Revert
          </button>
          <button className="papyrus-run nif-save-btn" disabled={!dirtyCount || saving || stagedCopy} onClick={doSave}>
            <Save size={14} /> {saving ? 'Saving…' : 'Save'}
          </button>
        </div>
      </div>
    </div>
  );
}

function MaterialFieldRow(
  { field, value, dirty, disabled, onChange, onRevert }: {
    field: MaterialField; value: string; dirty: boolean; disabled: boolean;
    onChange: (v: string) => void; onRevert: () => void;
  }
) {
  const t = field.type;
  let control: React.ReactNode;

  if (t === 'bool') {
    control = (
      <label className="nif-switch">
        <input type="checkbox" disabled={disabled} checked={value === 'true'} onChange={e => onChange(e.target.checked ? 'true' : 'false')} />
        <span />
      </label>
    );
  } else if (t === 'float' || t === 'int') {
    control = (
      <input className="nif-in nif-num" type="number" disabled={disabled} step={t === 'int' ? 1 : 'any'}
             value={value} onChange={e => onChange(e.target.value)} />
    );
  } else if (t === 'color') {
    const arr = parseColor(value);
    control = (
      <div className="nif-color">
        <input type="color" disabled={disabled} value={toHex(arr)} onChange={e => onChange(formatColor(fromHex(e.target.value)))} />
        <span className="nif-color-hex">{value}</span>
      </div>
    );
  } else {
    control = <input className="nif-in" disabled={disabled} value={value} onChange={e => onChange(e.target.value)} />;
  }

  const stacked = t === 'string' || t === 'color';
  return (
    <div className={`nif-frow ${stacked ? 'nif-frow-stack' : ''} ${dirty ? 'dirty' : ''}`}>
      <div className="nif-frow-labelline">
        <span className="nif-flabel" title={field.name}>{field.name}</span>
      </div>
      <div className="nif-fctl">
        {control}
        {dirty && <button className="nif-revert" disabled={disabled} onClick={onRevert} title="Revert this field"><Undo2 size={12} /></button>}
      </div>
    </div>
  );
}
