import { useState } from 'react';
import {
  arrayAppendChange, arrayElementKind, arrayRemoveChange, blankScriptValue, isScriptArray, isScriptTree, scriptArrays,
  scriptLeafChange, scriptTreeLeaves, scriptValueChange, scriptValueKind, storedScriptValue,
  type ScriptArrayRef, type ScriptValueDraft, type ScriptValueKind,
} from '../../../util/referenceScriptValues';
import type { CellScriptStructureChange } from '../../../core/backend';
import type { ReferenceScript, ReferenceScriptProperty, ReferenceStructMember } from './referenceDetails';
import type { ReferenceEditProps } from './referenceEditTypes';
import LinkField from './LinkField';

function KindInput({ label, kind, value, disabled, onChange }: {
  label: string;
  kind: ScriptValueKind;
  value: ScriptValueDraft;
  disabled: boolean;
  onChange: (value: ScriptValueDraft) => void;
}) {
  return (
    <>
      {kind === 'object' && (
        <LinkField label={label} value={value === '' ? null : String(value)} title={label} refTypes="" disabled={disabled}
          onChange={(formKey) => onChange(formKey ?? '')} />
      )}
      {kind === 'bool' && (
        <label className="ref-flag-option">
          <input type="checkbox" checked={value === true} disabled={disabled} onChange={(e) => onChange(e.currentTarget.checked)} />
          <span>{label}</span>
        </label>
      )}
      {(kind === 'string' || kind === 'int' || kind === 'float') && (
        <div className="ref-edit-field">
          <span>{label}</span>
          <input type="text" aria-label={label} value={String(value)} disabled={disabled} spellCheck={false}
            onChange={(e) => onChange(e.currentTarget.value)} />
        </div>
      )}
    </>
  );
}

function ScriptValueRow({ label, kind, stored, change, edit }: {
  label: string;
  kind: ScriptValueKind;
  stored: ScriptValueDraft;
  change: (draft: ScriptValueDraft) => ReturnType<typeof scriptValueChange>;
  edit: ReferenceEditProps;
}) {
  const [draft, setDraft] = useState(stored);
  const [busy, setBusy] = useState(false);
  const next = change(draft);
  const apply = async () => {
    if (next === null || busy) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit({ scriptValues: [next] }))) setDraft(stored);
    } finally {
      setBusy(false);
    }
  };
  return (
    <div className="ref-edit">
      <KindInput label={label} kind={kind} value={draft} disabled={busy} onChange={setDraft} />
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={next === null || busy} onClick={() => void apply()}>{`Apply ${label}`}</button>
      </div>
    </div>
  );
}

function ScriptArrayEditor({ scriptIndex, propertyIndex, array, members, edit }: {
  scriptIndex: number;
  propertyIndex: number;
  array: ScriptArrayRef;
  members?: ReferenceStructMember[] | null;
  edit: ReferenceEditProps;
}) {
  const kind = arrayElementKind(array);
  const [draft, setDraft] = useState<ScriptValueDraft>(kind === null ? '' : blankScriptValue(kind));
  const [busy, setBusy] = useState(false);
  const run = async (change: ReturnType<typeof arrayAppendChange>) => {
    if (change === null || busy) return;
    setBusy(true);
    try {
      await edit.onEdit({ scriptArrays: [change] });
    } finally {
      setBusy(false);
    }
  };
  const append = arrayAppendChange(scriptIndex, propertyIndex, array, draft, array.path.length === 0 ? members : null);
  return (
    <div className="ref-edit">
      <div className="ref-muted">{`${array.label} (${array.count})`}</div>
      {Array.from({ length: array.count }, (_, index) => (
        <div key={index} className="ref-actions">
          <button className="papyrus-copy" disabled={busy} onClick={() => void run(arrayRemoveChange(scriptIndex, propertyIndex, array, index))}>
            {`Remove ${array.label}[${index}]`}
          </button>
        </div>
      ))}
      {kind !== null && <KindInput label={`New ${array.label} element`} kind={kind} value={draft} disabled={busy} onChange={setDraft} />}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={append === null || busy} onClick={() => void run(append)}>
          {array.type !== 17 ? `Add ${array.label} element` : array.count > 0 ? `Add ${array.label} struct (copy of last)` : `Add ${array.label} struct`}
        </button>
      </div>
    </div>
  );
}

function PropertyEditors({ scriptIndex, propertyIndex, prop, members, edit }: {
  scriptIndex: number;
  propertyIndex: number;
  prop: ReferenceScriptProperty;
  members?: ReferenceStructMember[] | null;
  edit: ReferenceEditProps;
}) {
  const arrays = scriptArrays(prop).map((array) => (
    <ScriptArrayEditor key={`${propertyIndex}:${array.path.join('.')}:${array.count}`} scriptIndex={scriptIndex}
      propertyIndex={propertyIndex} array={array} members={members} edit={edit} />
  ));
  if (isScriptTree(prop)) {
    return (
      <>
        {scriptTreeLeaves(prop).map((leaf) => {
          const stored = storedScriptValue(leaf.kind, leaf.node.value);
          return (
            <ScriptValueRow key={`${propertyIndex}:${leaf.path.join('.')}:${String(stored)}`} label={leaf.label} kind={leaf.kind}
              stored={stored} edit={edit} change={(draft) => scriptLeafChange(scriptIndex, propertyIndex, leaf, draft)} />
          );
        })}
        {arrays}
      </>
    );
  }
  const kind = scriptValueKind(prop);
  if (kind === null) return null;
  const values = isScriptArray(prop) ? (prop.elements as unknown[]) : [prop.value];
  const array = isScriptArray(prop);
  return (
    <>
      {values.map((value, index) => {
        const stored = storedScriptValue(kind, value);
        const label = array ? `${prop.name}[${index}]` : prop.name;
        return (
          <ScriptValueRow key={`${propertyIndex}:${index}:${String(stored)}`} label={label} kind={kind} stored={stored} edit={edit}
            change={(draft) => scriptValueChange(scriptIndex, propertyIndex, prop, array ? index : null, draft)} />
        );
      })}
      {arrays}
    </>
  );
}

export function ScriptValueEditors({ scriptIndex, script, edit }: {
  scriptIndex: number;
  script: ReferenceScript;
  edit: ReferenceEditProps;
}) {
  const props = script.properties ?? [];
  if (!props.some((prop) => scriptValueKind(prop) !== null || isScriptTree(prop))) return null;
  return (
    <div className="ref-edit-group">
      {props.map((prop, index) => (
        <PropertyEditors key={`${index}:${prop.name}`} scriptIndex={scriptIndex} propertyIndex={index} prop={prop}
          members={declaredMembers(script, prop.name)} edit={edit} />
      ))}
    </div>
  );
}

function declaredMembers(script: ReferenceScript, name: string): ReferenceStructMember[] | null {
  const lower = name.toLowerCase();
  return (script.declared ?? []).find((declared) => declared.name.toLowerCase() === lower)?.structMembers ?? null;
}

function useStructureEdit(edit: ReferenceEditProps) {
  const [busy, setBusy] = useState(false);
  const run = async (change: CellScriptStructureChange) => {
    if (busy) return false;
    setBusy(true);
    try {
      return await edit.onEdit({ scriptStructure: [change] });
    } finally {
      setBusy(false);
    }
  };
  return { busy, run };
}

export function ScriptStructureEditors({ scriptIndex, script, edit }: {
  scriptIndex: number;
  script: ReferenceScript;
  edit: ReferenceEditProps;
}) {
  const { busy, run } = useStructureEdit(edit);
  const props = script.properties ?? [];
  const addable = (script.declared ?? []).filter((declared) => declared.status === 'default' && !/^var(\[\])?$/i.test(declared.type));
  return (
    <div className="ref-edit-group">
      {addable.map((declared) => (
        <div key={`add:${declared.name}`} className="ref-actions">
          <button className="papyrus-copy" disabled={busy} onClick={() => void run({
            op: 'addProperty', script: scriptIndex, name: declared.name, type: declared.type,
            ...(declared.structMembers ? { members: declared.structMembers.map(({ name, type }) => ({ name, type })) } : {}),
          })}>
            {`Add property ${declared.name}`}
          </button>
        </div>
      ))}
      {props.map((prop, index) => (
        <div key={`remove:${index}:${prop.name}`} className="ref-actions">
          <button className="papyrus-copy" disabled={busy} onClick={() => void run({ op: 'removeProperty', script: scriptIndex, property: index })}>
            {`Remove property ${prop.name}`}
          </button>
        </div>
      ))}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={busy} onClick={() => void run({ op: 'removeScript', script: scriptIndex })}>
          {`Remove script ${script.name}`}
        </button>
      </div>
    </div>
  );
}

export function AttachScriptEditor({ edit }: { edit: ReferenceEditProps }) {
  const { busy, run } = useStructureEdit(edit);
  const [name, setName] = useState('');
  const trimmed = name.trim();
  const valid = /^[A-Za-z_][A-Za-z0-9_:]*$/.test(trimmed);
  const attach = async () => {
    if (!valid) return;
    if (await run({ op: 'addScript', name: trimmed })) setName('');
  };
  return (
    <div className="ref-edit">
      <div className="ref-edit-field">
        <span>Script name</span>
        <input type="text" aria-label="Script name" value={name} disabled={busy} spellCheck={false}
          onChange={(e) => setName(e.currentTarget.value)} />
      </div>
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={!valid || busy} onClick={() => void attach()}>Attach script</button>
      </div>
    </div>
  );
}
