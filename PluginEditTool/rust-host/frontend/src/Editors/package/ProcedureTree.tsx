import { useCallback, useEffect, useState } from 'react';
import { getBackend } from '../../core/backend';
import { errorText } from '../../core/errors';
import { friendlyError } from '../friendlyErrors';
import { useReadOnly } from '../readOnlyContext';
import { BRANCH_KINDS, PROCEDURES } from './packageData';
import { nodeLabel, parseProcedure, rootsOf, type ProcedureTree as Tree } from './procedureModel';

function Branch({ tree, index, root, busy, onAdd, onRemove }: {
  tree: Tree; index: number; root: boolean; busy: boolean;
  onAdd: (parent: number, procedure: string) => void; onRemove: (node: number) => void;
}) {
  const readOnly = useReadOnly();
  const [choice, setChoice] = useState(PROCEDURES[0]);
  const node = tree.nodes[index];
  if (!node) return null;
  const label = nodeLabel(node);
  return (
    <li>
      <span className="rec-node" data-node={index}>
        <strong>{label}</strong>
        {node.conditionCount > 0 && <span className="rec-badge">{node.conditionCount} condition(s)</span>}
        {!root && (
          <button type="button" className="sidebar-action-btn" disabled={readOnly || busy}
            aria-label={`Remove ${label} ${index}`} onClick={() => onRemove(index)}>{node.container ? 'Remove branch' : 'Remove'}</button>
        )}
      </span>
      {node.container && (
        <>
          {node.children.length > 0 && (
            <ul className="rec-node-tree">
              {node.children.map(child => (
                <Branch key={child} tree={tree} index={child} root={false} busy={busy} onAdd={onAdd} onRemove={onRemove} />
              ))}
            </ul>
          )}
          <span className="rec-newbar">
            <select aria-label={`Procedure to add under ${label} ${index}`} value={choice} onChange={e => setChoice(e.target.value)}>
              <optgroup label="Steps">{PROCEDURES.map(p => <option key={p} value={p}>{p}</option>)}</optgroup>
              <optgroup label="Branches">{BRANCH_KINDS.map(p => <option key={p} value={p}>{p} branch</option>)}</optgroup>
            </select>
            <button type="button" className="sidebar-action-btn" disabled={readOnly || busy}
              aria-label={`Add procedure under ${label} ${index}`} onClick={() => onAdd(index, choice)}>Add step</button>
          </span>
        </>
      )}
    </li>
  );
}

export default function ProcedureTree({ plugin, formKey, onChanged }: { plugin: string; formKey: string; onChanged: () => void }) {
  const [tree, setTree] = useState<Tree | null>(null);
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const load = useCallback(async () => {
    const b = getBackend();
    if (!b) return;
    try { setTree(parseProcedure(await b.GetPackageProcedure(plugin, formKey))); }
    catch (e) { setTree(null); setError(friendlyError(errorText(e)).text); }
  }, [plugin, formKey]);
  useEffect(() => { void Promise.resolve().then(load); }, [load]);
  const run = async (action: () => Promise<unknown>) => {
    setBusy(true);
    setError('');
    try { await action(); onChanged(); } catch (e) { setError(friendlyError(errorText(e)).text); }
    await load();
    setBusy(false);
  };
  const b = getBackend();
  if (!tree) return <div className="rec-muted" role="status">{error || 'Loading...'}</div>;
  if (!tree.decoded || tree.nodes.length === 0) {
    return <p className="rec-muted">This package has no procedure tree to show{tree.template ? ' because it takes its steps from a template package.' : '.'}</p>;
  }
  return (
    <div className="rec-procedure">
      {tree.template && <p className="rec-muted">This package uses the template package {tree.template}. Steps that need new data inputs cannot be added here, because the template owns the input list.</p>}
      {error && <span className="rec-error" role="alert">{error}</span>}
      <ul className="rec-node-tree" aria-label="Procedure tree">
        {rootsOf(tree).map(root => (
          <Branch key={root} tree={tree} index={root} root busy={busy}
            onAdd={(parent, procedure) => void run(() => b!.AddPackageProcedure(plugin, formKey, parent, procedure))}
            onRemove={node => void run(() => b!.RemovePackageProcedure(plugin, formKey, node))} />
        ))}
      </ul>
    </div>
  );
}
