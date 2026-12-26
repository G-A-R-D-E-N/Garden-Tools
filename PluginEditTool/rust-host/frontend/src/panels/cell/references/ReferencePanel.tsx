import { unsupportedPlacedEdit } from '../../../core/unportedMethods';
import { useCallback, useState, type ReactNode } from 'react';
import type { CellEditChanges, CellPairedEdit } from '../../../core/backend';
import { PatchChooserHint } from '../patch/CellPatchPicker';
import {
  normalizeReferenceDetails, withDetailsToken,
  type ReferenceDeclaredProperty, type ReferenceDetails, type ReferenceError, type ReferenceLink,
  type ReferenceScript, type ReferenceScriptMember, type ReferenceScriptProperty, type ReferenceScriptSet,
} from './referenceDetails';
import { isReferenceError, type ReferenceData } from './useReferenceData';
import { isScriptTree, scriptTreeLeaves } from '../../../util/referenceScriptValues';
import { AttachScriptEditor, ScriptStructureEditors, ScriptValueEditors } from './ReferenceScriptEditor';
import ReferenceDetailSections from './ReferenceDetailSections';
import { Row, SectionMemoryProvider } from './ReferenceRows';
import { linkText } from './referenceText';
import './ReferencePanel.css';

interface PropertyRow {
  name: string;
  type: string;
  value: string;
  badges: string[];
  removed: boolean;
}

interface PropertyStatus {
  badges: string[];
  removed: boolean;
}

export interface ReferenceEditProps {
  patchChosen: boolean;
  onEdit: (changes: CellEditChanges, also?: CellPairedEdit[]) => Promise<boolean>;
  onChoosePatch?: () => void;
}

const scriptFlagNames: Partial<Record<number, string>> = { 0: 'Local', 1: 'Inherited', 3: 'Removed' };

function scriptFlagLabel(flags: number): string {
  return scriptFlagNames[flags] ?? String(flags);
}

function membersOf(value: unknown): ReferenceScriptMember[] | null {
  if (typeof value !== 'object' || value === null) return null;
  const members = (value as { members?: unknown }).members;
  return Array.isArray(members) ? (members as ReferenceScriptMember[]) : null;
}

function aliasSuffix(alias: unknown): string {
  return typeof alias === 'number' && alias !== -1 ? ` (alias ${alias})` : '';
}

function valueText(value: unknown): string {
  if (value === null || value === undefined) return '-';
  if (typeof value !== 'object') return String(value);
  if (Array.isArray(value)) return value.map(valueText).join(', ');
  const record = value as Record<string, unknown>;
  if ('formKey' in record) return linkText(record as unknown as ReferenceLink);
  if ('object' in record) return linkText(record.object as ReferenceLink | null) + aliasSuffix(record.alias);
  const members = membersOf(value);
  if (members) return members.map((member) => `${member.name}: ${valueText(member.value)}`).join('; ');
  return JSON.stringify(value);
}

function storedBadge(flags: number): string {
  if (flags === 0) return 'Stored';
  if (flags === 1) return 'Edited (1)';
  if (flags === 3) return 'Removed (3)';
  return `Stored (${flags})`;
}

function storedStatus(prop: ReferenceScriptProperty): PropertyStatus {
  const badges = [storedBadge(prop.flags)];
  if (prop.undecoded) badges.push('Undecoded');
  return { badges, removed: prop.flags === 3 };
}

function flattenValue(name: string, type: string, value: unknown, status: PropertyStatus): PropertyRow[] {
  const members = membersOf(value);
  if (members) {
    return members.map((member) => ({
      name: `${name}.${member.name}`,
      type: member.typeName,
      value: valueText(member.value),
      ...status,
    }));
  }
  return [{ name, type, value: valueText(value), ...status }];
}

function flattenTree(prop: ReferenceScriptProperty, status: PropertyStatus): PropertyRow[] {
  const leaves = scriptTreeLeaves(prop);
  if (leaves.length === 0) return [{ name: prop.name, type: prop.typeName, value: '(empty)', ...status }];
  return leaves.map((leaf) => ({ name: leaf.label, type: leaf.node.typeName, value: valueText(leaf.node.value), ...status }));
}

function flattenProperty(prop: ReferenceScriptProperty): PropertyRow[] {
  const type = prop.typeName;
  const status = storedStatus(prop);
  if (prop.undecoded && isScriptTree(prop)) return flattenTree(prop, { ...status, badges: status.badges.filter((badge) => badge !== 'Undecoded') });
  if (Array.isArray(prop.elements)) {
    const elements = prop.elements as unknown[];
    if (elements.length === 0) return [{ name: prop.name, type, value: '[] (empty)', ...status }];
    return elements.flatMap((element, index) => flattenValue(`${prop.name}[${index}]`, type, element, status));
  }
  return flattenValue(prop.name, type, prop.value, status);
}

function declaredRow(prop: ReferenceDeclaredProperty): PropertyRow {
  const badges = ['Default'];
  if (prop.readOnly) badges.push('Read only');
  if (prop.conditional) badges.push('Conditional');
  return { name: prop.name, type: prop.type, value: valueText(prop.default), badges, removed: false };
}

function PropertyTable({ script }: { script: ReferenceScript }) {
  const stored = script.properties ?? [];
  const declared = (script.declared ?? []).filter((prop) => prop.status === 'default');
  const rows = [...stored.flatMap(flattenProperty), ...declared.map(declaredRow)];
  return (
    <>
      {stored.length === 0 && <div className="ref-muted">No properties stored in the plugin; script defaults apply.</div>}
      {script.declaredError && <div className="ref-muted">Declared defaults unavailable: {script.declaredError}</div>}
      {rows.length > 0 && (
        <table className="ref-props">
          <thead>
            <tr><th>Name</th><th>Type</th><th>Value</th><th>Status</th></tr>
          </thead>
          <tbody>
            {rows.map((row, index) => (
              <tr key={`${row.name}-${index}`} className={row.removed ? 'ref-row-removed' : undefined}>
                <td>{row.name}</td>
                <td>{row.type}</td>
                <td>{row.value}</td>
                <td>
                  {row.badges.map((badge) => <span key={badge} className="ref-badge">{badge}</span>)}
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
    </>
  );
}

function ScriptSetView({ set, edit }: { set: ReferenceScriptSet | ReferenceError; edit?: ReferenceEditProps }) {
  if (isReferenceError(set)) return <div className="ref-error">{set.error}</div>;
  const scripts = set.scripts ?? [];
  const fragmentBytes = set.fragmentBytes ?? 0;
  const editable = edit !== undefined && !set.unsupported;
  return (
    <div className="ref-scripts">
      {set.unsupported && <div className="ref-muted">Unsupported script data is not shown.</div>}
      {fragmentBytes > 0 && <div className="ref-muted">{fragmentBytes} bytes of fragment data (not decoded)</div>}
      {scripts.length === 0 && <div className="ref-muted">No scripts attached.</div>}
      {scripts.map((script, index) => (
        <details key={`${script.name}-${index}`} className="ref-script">
          <summary>
            <span className="ref-script-name">{script.name}</span>
            <span className="ref-muted"> ({scriptFlagLabel(script.flags)})</span>
          </summary>
          {script.parent && <div className="ref-muted">Extends {script.parent}</div>}
          <PropertyTable script={script} />
          {editable && edit.patchChosen && <ScriptValueEditors scriptIndex={index} script={script} edit={edit} />}
          {editable && edit.patchChosen && <ScriptStructureEditors scriptIndex={index} script={script} edit={edit} />}
        </details>
      ))}
      {editable && edit.patchChosen && <AttachScriptEditor edit={edit} />}
    </div>
  );
}

function ScriptSections({ details: d, edit }: { details: ReferenceDetails; edit?: ReferenceEditProps }) {
  const scriptEdit = unsupportedPlacedEdit({ scriptValues: [] }) ? undefined : edit;
  const canAttach = scriptEdit?.patchChosen === true;
  if (!d.scripts && !d.baseScripts && !canAttach) {
    return <div className="ref-muted">{d.scriptCount
      ? `${d.scriptCount} script(s) attached; this host does not return their details yet.`
      : 'No scripts on this reference. Scripts on its base object are not shown yet.'}</div>;
  }
  return (
    <>
      {(d.scripts || canAttach) && (
        <details className="ref-subsection" open>
          <summary>On the reference</summary>
          {scriptEdit && !scriptEdit.patchChosen && <PatchChooserHint onChoose={scriptEdit.onChoosePatch} />}
          {d.scripts ? <ScriptSetView set={d.scripts} edit={scriptEdit} /> : scriptEdit && <AttachScriptEditor edit={scriptEdit} />}
        </details>
      )}
      {d.baseScripts && (
        <details className="ref-subsection" open>
          <summary>On the base object</summary>
          <ScriptSetView set={d.baseScripts} />
        </details>
      )}
    </>
  );
}

function withDetails(data: ReferenceData, render: (details: ReferenceDetails) => ReactNode): ReactNode {
  if (data.loading) return <div className="ref-status">Loading reference details…</div>;
  if (data.error) return <div className="ref-status ref-error">{data.error}</div>;
  if (!data.details) return <div className="ref-muted">No details returned.</div>;
  return render(normalizeReferenceDetails(data.details));
}

// Constraint: the token is taken from the details the change was built from, not from a later read.
function editFrom(details: ReferenceDetails, edit: ReferenceEditProps): ReferenceEditProps {
  return { ...edit, onEdit: (changes, ...also) => edit.onEdit(withDetailsToken(changes, details.detailsToken), ...also) };
}

export function ReferenceTab({ data, edit }: { data: ReferenceData; edit: ReferenceEditProps }) {
  const [open, setOpen] = useState<Record<string, boolean>>({});
  const setSectionOpen = useCallback((key: string, value: boolean) => {
    setOpen(prev => (prev[key] === value ? prev : { ...prev, [key]: value }));
  }, []);
  return (
    <SectionMemoryProvider value={{ formKey: data.details?.formKey ?? '', open, setOpen: setSectionOpen }}>
      {withDetails(data, (details) => <ReferenceDetailSections details={details} edit={editFrom(details, edit)} />)}
    </SectionMemoryProvider>
  );
}

export function ScriptsTab({ data, edit }: { data: ReferenceData; edit?: ReferenceEditProps }) {
  return <>{withDetails(data, (details) => <ScriptSections details={details} edit={edit && editFrom(details, edit)} />)}</>;
}

export function PluginsTab({ data }: { data: ReferenceData }) {
  if (data.loading) return <div className="ref-status">Loading reference details…</div>;
  const pluginNames = data.details?.pluginsWithRecord ?? [];
  if (data.plugins.length === 0 && pluginNames.length === 0) return <div className="ref-muted">No plugin records for this reference.</div>;
  if (data.plugins.length === 0) return <Row label="Plugins">{pluginNames.join(', ')}</Row>;
  return (
    <table className="ref-props">
      <thead>
        <tr><th>Plugin</th><th>Kind</th><th>Changes</th><th>Conflicts</th><th>Status</th></tr>
      </thead>
      <tbody>
        {data.plugins.map((row, index) => (
          <tr key={`${row.Plugin}-${index}`}>
            <td>{String(row.Plugin)}</td>
            <td>{String(row.Kind ?? '')}</td>
            <td>{String(row.Changes ?? '')}</td>
            <td>{String(row.Conflicts ?? '')}</td>
            <td>
              {row.IsWinner && <span className="ref-badge ref-badge-winner">Winner</span>}
              {row.IsOverride && <span className="ref-badge">Override</span>}
            </td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

export {
  ReferenceFlagsEditor,
  ReferenceLockEditor,
  ReferenceOwnershipEditor,
  ReferencePrimitiveEditor,
  type ReferenceMarkers,
} from './ReferenceCoreEditors';
