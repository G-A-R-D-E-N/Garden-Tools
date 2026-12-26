import { useMemo, useState } from 'react';
import { Eye, Play, Plus, Save, SlidersHorizontal, Trash2, X } from 'lucide-react';
import { getBackend } from '../../core/backend';
import { errorText, saveReplyText } from '../../core/errors';
import '../papyrus/PapyrusPanel.css';
import './PatchRulesPanel.css';
import {
  ACTION_KINDS, COMPARE_OPS, FIELD_PRESETS, blankAction, blankCondition, blankRule, blankRuleSet,
  fromRuleSetJson, loadSavedSets, parsePreview, ruleProblem, storeSavedSets, toRuleSetJson,
  type ActionKind, type CompareOp, type PatchAction, type PatchCondition, type PatchPreview, type PatchRule, type PatchRuleSet,
} from './patchRulesModel';

const PREVIEW_ROWS = 500;

interface StoredPreview { key: string; preview: PatchPreview }

function ActionEditor({ action, onChange, onRemove }: {
  action: PatchAction;
  onChange: (next: PatchAction) => void;
  onRemove: () => void;
}) {
  const set = (patch: Partial<PatchAction>) => onChange({ ...action, ...patch });
  const numeric = action.kind === 'multiply' || action.kind === 'set';
  return (
    <div className="patchrules-row">
      <select className="patchrules-input" aria-label="Action" value={action.kind}
        onChange={e => set({ kind: e.target.value as ActionKind })}>
        {ACTION_KINDS.map(k => <option key={k.kind} value={k.kind}>{k.label}</option>)}
      </select>
      {numeric && (
        <>
          <input className="patchrules-input" aria-label="Field" list="patchrules-fields" placeholder="WEAP\BaseDamage"
            value={action.field} onChange={e => set({ field: e.target.value })} />
          <input className="patchrules-input patchrules-short" aria-label={action.kind === 'multiply' ? 'Factor' : 'Value'}
            placeholder={action.kind === 'multiply' ? 'x 1.5' : 'value'} value={action.value}
            onChange={e => set({ value: e.target.value })} />
        </>
      )}
      {(action.kind === 'add_keyword' || action.kind === 'remove_keyword') && (
        <input className="patchrules-input" aria-label="Keyword" placeholder="Keyword EditorID or FormKey"
          value={action.value} onChange={e => set({ value: e.target.value })} />
      )}
      {action.kind === 'add_leveled_entry' && (
        <>
          <input className="patchrules-input" aria-label="Item" placeholder="Item EditorID or FormKey"
            value={action.value} onChange={e => set({ value: e.target.value })} />
          <input className="patchrules-input patchrules-short" type="number" min={1} aria-label="Level" value={action.level}
            onChange={e => set({ level: Number(e.target.value) })} />
          <input className="patchrules-input patchrules-short" type="number" min={1} aria-label="Count" value={action.count}
            onChange={e => set({ count: Number(e.target.value) })} />
        </>
      )}
      {action.kind === 'rename' && (
        <>
          <select className="patchrules-input" aria-label="Rename target" value={action.target}
            onChange={e => set({ target: e.target.value === 'name' ? 'name' : 'editor_id' })}>
            <option value="editor_id">EditorID</option>
            <option value="name">Display name</option>
          </select>
          <input className="patchrules-input" aria-label="Pattern" placeholder="Pattern, e.g. My_{edid} or {name} (Boosted)"
            value={action.pattern} onChange={e => set({ pattern: e.target.value })} />
          <input className="patchrules-input" aria-label="Find regex" placeholder="Replace matches of (optional regex)"
            value={action.find} onChange={e => set({ find: e.target.value })} />
        </>
      )}
      <button className="papyrus-run" onClick={onRemove} title="Remove action"><X size={13} /></button>
    </div>
  );
}

function ConditionEditor({ condition, onChange, onRemove }: {
  condition: PatchCondition;
  onChange: (next: PatchCondition) => void;
  onRemove: () => void;
}) {
  return (
    <div className="patchrules-row">
      <input className="patchrules-input" aria-label="Condition field" list="patchrules-fields" placeholder="WEAP\Value"
        value={condition.field} onChange={e => onChange({ ...condition, field: e.target.value })} />
      <select className="patchrules-input patchrules-short" aria-label="Condition operator" value={condition.op}
        onChange={e => onChange({ ...condition, op: e.target.value as CompareOp })}>
        {COMPARE_OPS.map(op => <option key={op} value={op}>{op}</option>)}
      </select>
      <input className="patchrules-input patchrules-short" aria-label="Condition value" value={condition.value}
        onChange={e => onChange({ ...condition, value: e.target.value })} />
      <button className="papyrus-run" onClick={onRemove} title="Remove condition"><X size={13} /></button>
    </div>
  );
}

function RuleEditor({ rule, index, onChange, onRemove }: {
  rule: PatchRule;
  index: number;
  onChange: (next: PatchRule) => void;
  onRemove: () => void;
}) {
  const set = (patch: Partial<PatchRule>) => onChange({ ...rule, ...patch });
  const replaceAt = <T,>(list: T[], at: number, next: T) => list.map((item, i) => (i === at ? next : item));
  return (
    <fieldset className="patchrules-rule">
      <legend>Rule {index + 1}</legend>
      <div className="patchrules-row">
        <input className="patchrules-input" aria-label="Rule name" value={rule.name} onChange={e => set({ name: e.target.value })} />
        <button className="papyrus-run" onClick={onRemove} title="Remove rule"><Trash2 size={13} /> Remove rule</button>
      </div>
      <div className="patchrules-grid">
        <label className="patchrules-field">Record types
          <input className="patchrules-input" aria-label="Record types" placeholder="WEAP, ARMO" value={rule.types}
            onChange={e => set({ types: e.target.value })} />
        </label>
        <label className="patchrules-field">Only records from plugins
          <input className="patchrules-input" aria-label="Source plugins" placeholder="blank = any" value={rule.plugins}
            onChange={e => set({ plugins: e.target.value })} />
        </label>
        <label className="patchrules-field">EditorID regex
          <input className="patchrules-input" aria-label="EditorID regex" placeholder="^Laser" value={rule.editorIdRegex}
            onChange={e => set({ editorIdRegex: e.target.value })} />
        </label>
        <label className="patchrules-field">Has keywords
          <input className="patchrules-input" aria-label="Has keywords" value={rule.hasKeywords}
            onChange={e => set({ hasKeywords: e.target.value })} />
        </label>
        <label className="patchrules-field">Lacks keywords
          <input className="patchrules-input" aria-label="Lacks keywords" value={rule.lacksKeywords}
            onChange={e => set({ lacksKeywords: e.target.value })} />
        </label>
      </div>
      <div className="patchrules-sub">Field conditions</div>
      {rule.conditions.map((c, i) => (
        <ConditionEditor key={i} condition={c}
          onChange={next => set({ conditions: replaceAt(rule.conditions, i, next) })}
          onRemove={() => set({ conditions: rule.conditions.filter((_, at) => at !== i) })} />
      ))}
      <button className="papyrus-run" onClick={() => set({ conditions: [...rule.conditions, blankCondition()] })}>
        <Plus size={13} /> Condition
      </button>
      <div className="patchrules-sub">Actions</div>
      {rule.actions.map((a, i) => (
        <ActionEditor key={i} action={a}
          onChange={next => set({ actions: replaceAt(rule.actions, i, next) })}
          onRemove={() => set({ actions: rule.actions.filter((_, at) => at !== i) })} />
      ))}
      <button className="papyrus-run" onClick={() => set({ actions: [...rule.actions, blankAction()] })}>
        <Plus size={13} /> Action
      </button>
    </fieldset>
  );
}

function RuleSetToolbar({ ruleSet, setRuleSet, rulesJson, setError }: {
  ruleSet: PatchRuleSet;
  setRuleSet: (next: PatchRuleSet) => void;
  rulesJson: string;
  setError: (error: string) => void;
}) {
  const [saved, setSaved] = useState<PatchRuleSet[]>(() => loadSavedSets());
  const [jsonText, setJsonText] = useState('');
  const [showJson, setShowJson] = useState(false);

  const saveFile = () => {
    const url = URL.createObjectURL(new Blob([rulesJson], { type: 'application/json' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = `${ruleSet.name.trim() || 'patch-rules'}.json`;
    a.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  };

  const persist = (next: PatchRuleSet[]) => {
    setSaved(next);
    try {
      storeSavedSets(next);
      setError('');
    } catch (e) {
      setError('Could not store rule sets in this browser: ' + errorText(e));
    }
  };

  const saveSet = () => {
    const name = ruleSet.name.trim();
    if (name) persist([...saved.filter(s => s.name !== name), { ...ruleSet, name }]);
  };

  const importJson = () => {
    try {
      setRuleSet(fromRuleSetJson(jsonText));
      setError('');
    } catch (e) {
      setError('Could not read the rule set: ' + errorText(e));
    }
  };

  return (
    <>
      <div className="patchrules-row">
        <select className="patchrules-input" aria-label="Saved rule sets" value=""
          onChange={e => { const found = saved.find(s => s.name === e.target.value); if (found) setRuleSet(found); }}>
          <option value="">Saved rule sets...</option>
          {saved.map(s => <option key={s.name} value={s.name}>{s.name}</option>)}
        </select>
        <input className="patchrules-input" aria-label="Rule set name" value={ruleSet.name}
          onChange={e => setRuleSet({ ...ruleSet, name: e.target.value })} />
        <button className="papyrus-run" onClick={saveSet} disabled={!ruleSet.name.trim()}><Save size={13} /> Save set</button>
        <button className="papyrus-run" onClick={() => persist(saved.filter(s => s.name !== ruleSet.name))}
          disabled={!saved.some(s => s.name === ruleSet.name)}><Trash2 size={13} /> Delete set</button>
        <button className="papyrus-run" onClick={() => { setJsonText(rulesJson); setShowJson(v => !v); }}>
          {showJson ? 'Hide JSON' : 'Show JSON'}
        </button>
        <button className="papyrus-run" onClick={saveFile}><Save size={13} /> Save to file</button>
      </div>
      {showJson && (
        <div className="patchrules-field">
          <textarea className="patchrules-json" aria-label="Rule set JSON" spellCheck={false} value={jsonText}
            onChange={e => setJsonText(e.target.value)} />
          <div className="patchrules-row">
            <button className="papyrus-run" onClick={importJson}>Load this JSON into the editor</button>
          </div>
        </div>
      )}
    </>
  );
}

function usePatchRuns({ rulesJson, rulesPath, patchPlugin, setError }: {
  rulesJson: string;
  rulesPath: string;
  patchPlugin: string;
  setError: (error: string) => void;
}) {
  const backend = getBackend();
  const [stored, setStored] = useState<StoredPreview | null>(null);
  const [busy, setBusy] = useState(false);
  const [status, setStatus] = useState('');
  const key = `${patchPlugin.trim()}\n${rulesPath.trim()}\n${rulesPath.trim() ? '' : rulesJson}`;
  const current = stored && stored.key === key ? stored.preview : null;

  const callArgs = () => (rulesPath.trim() ? ['', rulesPath.trim()] : [rulesJson, '']);

  const preview = async () => {
    if (!backend || busy) return;
    setBusy(true);
    setError('');
    setStatus('');
    try {
      const [json, path] = callArgs();
      const answer = parsePreview(await backend.PatchRulesPreview(json, path, patchPlugin.trim(), PREVIEW_ROWS));
      setStored({ key, preview: answer });
    } catch (e) {
      setStored(null);
      setError(errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const apply = async () => {
    if (!backend || busy || !current || current.changeCount === 0 || !patchPlugin.trim()) return;
    setBusy(true);
    setError('');
    try {
      const [json, path] = callArgs();
      setStatus(await backend.PatchRulesApply(patchPlugin.trim(), json, path));
      setStored(null);
    } catch (e) {
      setError(errorText(e));
    } finally {
      setBusy(false);
    }
  };

  const savePatch = async () => {
    if (!backend || busy || !patchPlugin.trim()) return;
    setBusy(true);
    setError('');
    try {
      setStatus(saveReplyText(await backend.SavePlugin(patchPlugin.trim(), '')));
    } catch (e) {
      setError(errorText(e));
    } finally {
      setBusy(false);
    }
  };

  return { backend, busy, status, current, preview, apply, savePatch };
}

function PreviewResults({ current }: { current: PatchPreview }) {
  return (
    <div className="patchrules-preview">
      <div className="patchrules-summary" role="status">
        {current.changeCount} change(s) on {current.recordsMatched} record(s); {current.unchanged} already as requested;
        {' '}{current.skippedCount} skipped{current.truncated ? `; showing the first ${current.rows.length}` : ''}.
      </div>
      <table className="patchrules-table" aria-label="Preview">
        <thead><tr><th>Record</th><th>Plugin</th><th>Rule</th><th>Field</th><th>Old</th><th>New</th></tr></thead>
        <tbody>
          {current.rows.map((r, i) => (
            <tr key={i}>
              <td>{r.editorId || r.formKey}<div className="patchrules-note">{r.formKey}</div></td>
              <td>{r.plugin}</td><td>{r.rule}</td><td>{r.field}</td><td>{r.oldValue}</td><td>{r.newValue}</td>
            </tr>
          ))}
        </tbody>
      </table>
      {current.skipped.length > 0 && (
        <ul className="patchrules-note" aria-label="Skipped records">
          {current.skipped.map((s, i) => <li key={i}>{s.editorId || s.formKey}: {s.reason} ({s.rule})</li>)}
        </ul>
      )}
    </div>
  );
}

export default function PatchRulesPanel({ onClose }: { onClose: () => void }) {
  const [ruleSet, setRuleSet] = useState<PatchRuleSet>(() => blankRuleSet());
  const [patchPlugin, setPatchPlugin] = useState('Patch Rules.esp');
  const [rulesPath, setRulesPath] = useState('');
  const [error, setError] = useState('');

  const rulesJson = useMemo(() => toRuleSetJson(ruleSet), [ruleSet]);
  const problem = rulesPath.trim() ? null : ruleProblem(ruleSet);
  const { backend, busy, status, current, preview, apply, savePatch } = usePatchRuns({ rulesJson, rulesPath, patchPlugin, setError });

  const setRule = (at: number, next: PatchRule) =>
    setRuleSet({ ...ruleSet, rules: ruleSet.rules.map((r, i) => (i === at ? next : r)) });

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel patchrules-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><SlidersHorizontal size={16} /> Patch rules</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!backend && <div className="papyrus-warn">Backend bridge not available -- run the desktop app (not the browser dev server).</div>}
        {error && <div className="papyrus-warn">{error}</div>}
        <datalist id="patchrules-fields">{FIELD_PRESETS.map(f => <option key={f.path} value={f.path}>{f.label}</option>)}</datalist>
        <div className="patchrules-body">
          <RuleSetToolbar ruleSet={ruleSet} setRuleSet={setRuleSet} rulesJson={rulesJson} setError={setError} />
          {ruleSet.rules.map((rule, i) => (
            <RuleEditor key={i} rule={rule} index={i} onChange={next => setRule(i, next)}
              onRemove={() => setRuleSet({ ...ruleSet, rules: ruleSet.rules.filter((_, at) => at !== i) })} />
          ))}
          <div className="patchrules-row">
            <button className="papyrus-run" onClick={() => setRuleSet({ ...ruleSet, rules: [...ruleSet.rules, blankRule()] })}>
              <Plus size={13} /> Add rule
            </button>
          </div>
          <div className="patchrules-grid">
            <label className="patchrules-field">Patch plugin
              <input className="patchrules-input" aria-label="Patch plugin" value={patchPlugin}
                onChange={e => setPatchPlugin(e.target.value)} />
            </label>
            <label className="patchrules-field">Rule set file (optional, replaces the editor)
              <input className="patchrules-input" aria-label="Rule set file" value={rulesPath}
                onChange={e => setRulesPath(e.target.value)} />
            </label>
          </div>
          {problem && <div className="patchrules-note">{problem}</div>}
          <div className="patchrules-row">
            <button className="papyrus-run" onClick={() => void preview()} disabled={busy || !backend || problem !== null}>
              <Eye size={13} /> Preview
            </button>
            <button className="papyrus-run" onClick={() => void apply()}
              disabled={busy || !backend || !current || current.changeCount === 0 || !patchPlugin.trim()}>
              <Play size={13} /> Apply to patch plugin
            </button>
            <button className="papyrus-run" onClick={() => void savePatch()} disabled={busy || !backend || !patchPlugin.trim()}>
              <Save size={13} /> Save patch plugin
            </button>
          </div>
          <div className="patchrules-note">
            Rules match the winning version of each record in the load order. Apply stages overrides in the patch
            plugin in memory; save the patch plugin to write it. Preview again after any change.
          </div>
          {status && <div className="patchrules-summary" role="status">{status}</div>}
          {current && <PreviewResults current={current} />}
        </div>
      </div>
    </div>
  );
}
