import { createContext, useCallback, useContext, useState, type ReactNode } from 'react';
import { Copy } from 'lucide-react';
import type { CellEditChanges, CellPairedEdit } from '../../../core/backend';
import { PatchChooserHint } from '../patch/CellPatchPicker';
import type {
  ReferenceDeclaredProperty, ReferenceDetails, ReferenceError, ReferenceLink, ReferenceScript, ReferenceScriptMember,
  ReferenceScriptProperty, ReferenceScriptSet, ReferenceFlags,
} from './referenceDetails';
import { isReferenceError, type ReferenceData } from './useReferenceData';
import { primitiveBoxSize, primitiveTypeName } from '../viewport/cellPrimitive';
import {
  flagCheckboxes, flagsChangeAllowed, formatRawFlags, parseRawFlags, withFlag, type FlagOption, LOCK_LEVELS,
  lockChange, lockDraftOf, lockLevelLabel, parseByte, type LockDraft, ownershipChange, parseFactionRank,
  type OwnershipState, parseFiniteNumber, primitiveChange,
} from '../../../util/referenceEdits';
import RecordPicker from '../../record/RecordPicker';
import {
  ReferenceActivateParentsEditor, ReferenceExtraDataEditor, ReferenceLightEditor, ReferenceMapMarkerEditor,
  ReferencePatrolEditor, ReferencePlacementEditor, ReferenceRoomEditor, ReferenceSplineEditor, ReferenceZoneEditor,
} from './ReferenceFieldEditors';
import { isScriptTree, scriptTreeLeaves } from '../../../util/referenceScriptValues';
import { AttachScriptEditor, ScriptStructureEditors, ScriptValueEditors } from './ReferenceScriptEditor';
import { ReferenceEnableParentEditor, ReferenceLinkedRefsEditor, ReferenceTeleportEditor } from './ReferenceLinkEditors';
import type { TeleportLanding } from '../../../util/referenceFieldEdits';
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

type Vec = { x: number; y: number; z: number };

function membersOf(value: unknown): ReferenceScriptMember[] | null {
  if (typeof value !== 'object' || value === null) return null;
  const members = (value as { members?: unknown }).members;
  return Array.isArray(members) ? (members as ReferenceScriptMember[]) : null;
}

function linkText(link: ReferenceLink | null | undefined): string {
  if (!link) return '-';
  return link.editorId ? `${link.editorId} (${link.formKey})` : link.formKey;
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

function teleportLanding(d: ReferenceDetails): TeleportLanding | undefined {
  const { position, rotation } = d.transform;
  if (!position) return undefined;
  const r = rotation ?? { x: 0, y: 0, z: 0 };
  return { position: [position.x, position.y, position.z], rotation: [r.x, r.y, r.z] };
}

function vecText(v: Vec): string { return `${v.x.toFixed(2)}, ${v.y.toFixed(2)}, ${v.z.toFixed(2)}`; }

function primitiveSizeText(bounds: Vec): string {
  const size = primitiveBoxSize(bounds);
  return size ? vecText({ x: size[0], y: size[1], z: size[2] }) : '';
}

function yesNo(value: boolean | null | undefined): string { return value ? 'Yes' : 'No'; }

function lightRows(light: NonNullable<ReferenceDetails['lightData']>): [string, number][] {
  const entries: [string, number | null][] = [
    ['FOV', light.fov], ['Fade', light.fade], ['End distance cap', light.endDistanceCap],
    ['Shadow depth bias', light.shadowDepthBias], ['Near clip', light.nearClip], ['Volumetric intensity', light.volumetricIntensity],
  ];
  return entries.filter((entry): entry is [string, number] => typeof entry[1] === 'number');
}

type SectionMemory = {
  formKey: string;
  open: Record<string, boolean>;
  setOpen: (key: string, open: boolean) => void;
};
const SectionMemoryContext = createContext<SectionMemory | null>(null);

function Section({ title, defaultOpen = true, children }: { title: string; defaultOpen?: boolean; children: ReactNode }) {
  const memory = useContext(SectionMemoryContext);
  const key = `${memory?.formKey ?? ''}|${title}`;
  return (
    <details
      className="ref-section"
      open={memory?.open[key] ?? defaultOpen}
      onToggle={e => memory?.setOpen(key, e.currentTarget.open)}
    >
      <summary>{title}</summary>
      <div className="ref-section-body">{children}</div>
    </details>
  );
}

function Row({ label, children }: { label: string; children: ReactNode }) {
  return (
    <div className="cell-selected-row ref-row">
      <span>{label}</span>
      <strong>{children}</strong>
    </div>
  );
}

function CopyButton({ label, text }: { label: string; text: string }) {
  return (
    <button className="papyrus-copy ref-copy" onClick={() => void navigator.clipboard?.writeText(text).catch(() => undefined)}>
      <Copy size={12} /> {label}
    </button>
  );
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

function ReferenceDetailSections({ details: d, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const linked = d.linkedReferences ?? [];
  const patrols = d.patrols ?? [];
  const portals = d.portals ?? [];
  const roomLinks = d.room?.linkedRooms ?? [];
  const locationTypes = d.locationReferenceTypes ?? [];
  const placement: ReactNode[] = [];
  if (d.layer) placement.push(<Row key="layer" label="Layer">{linkText(d.layer)}</Row>);
  if (d.encounterZone) placement.push(<Row key="zone" label="Encounter zone">{linkText(d.encounterZone)}</Row>);
  if (d.locationReference) placement.push(<Row key="location" label="Location">{linkText(d.locationReference)}</Row>);
  if (locationTypes.length > 0) placement.push(<Row key="location-types" label="Location types">{locationTypes.map((type) => linkText(type)).join(', ')}</Row>);
  if (d.emittance) placement.push(<Row key="emittance" label="Emittance">{linkText(d.emittance)}</Row>);
  if (d.attachRef) placement.push(<Row key="attach" label="Attach ref">{linkText(d.attachRef)}</Row>);
  if (typeof d.radius === 'number') placement.push(<Row key="radius" label="Radius">{d.radius}</Row>);
  if (typeof d.count === 'number') placement.push(<Row key="count" label="Count">{d.count}</Row>);
  if (typeof d.levelModifier === 'number') placement.push(<Row key="level-modifier" label="Level modifier">{d.levelModifier}</Row>);
  if (d.mapMarker) placement.push(<Row key="marker" label="Map marker">{d.mapMarker.name || (typeof d.mapMarker.type === 'number' ? `Type ${d.mapMarker.type}` : '(unnamed)')}</Row>);
  return (
    <>
      <Section title="Identity">
        <Row label="Form key">{d.formKey}</Row>
        {d.editorId && <Row label="Editor ID">{d.editorId}</Row>}
        {d.signature && <Row label="Signature">{d.signature}</Row>}
        {d.winningPlugin && <Row label="Winning plugin">{d.winningPlugin}</Row>}
        {d.cell && <Row label="Cell">{linkText(d.cell)}</Row>}
        {d.base && (
          <>
            <Row label="Base">{linkText(d.base)}</Row>
            {d.base.name && <Row label="Base name">{d.base.name}</Row>}
            {d.base.type && <Row label="Base type">{d.base.type}</Row>}
            {d.base.model && <Row label="Model">{d.base.model}</Row>}
            {d.base.missing && <Row label="Base status">Missing</Row>}
          </>
        )}
        <div className="ref-actions">
          <CopyButton label="Copy reference key" text={d.formKey} />
          {d.base && <CopyButton label="Copy base key" text={d.base.formKey} />}
        </div>
      </Section>

      {d.transform && (
        <Section title="Transform">
          {d.transform.position && <Row label="Position">{vecText(d.transform.position)}</Row>}
          {d.transform.rotation && <Row label="Rotation">{vecText(d.transform.rotation)}</Row>}
          {typeof d.transform.scale === 'number' && <Row label="Scale">{d.transform.scale}</Row>}
        </Section>
      )}

      {d.flags && (
        <Section title="Flags" defaultOpen={false}>
          <Row label="Raw">{d.flags.raw}</Row>
          <Row label="Respawns">{yesNo(d.flags.respawns)}</Row>
          <ReferenceFlagsEditor
            key={`${d.formKey}:${d.flags.raw}:${d.openByDefault}:${d.ignoredBySandbox}`}
            flags={d.flags}
            edit={edit}
            markers={{ openByDefault: d.openByDefault, ignoredBySandbox: d.ignoredBySandbox }}
          />
        </Section>
      )}

      {(placement.length > 0 || edit.patchChosen) && (
        <Section title="Placement">
          {placement}
          {edit.patchChosen
            ? (
              <>
                <ReferenceZoneEditor key={`zone:${d.formKey}:${d.levelModifier}:${d.encounterZone?.formKey}`} details={d} edit={edit} />
                <ReferencePlacementEditor key={`place:${d.formKey}:${d.emittance?.formKey}:${locationTypes.map((type) => type.formKey).join()}`} details={d} edit={edit} />
              </>
            )
            : null}
        </Section>
      )}

      {edit.patchChosen && (
        <Section title="Extra data" defaultOpen={false}>
          <ReferenceExtraDataEditor key={`extra:${d.formKey}:${d.count}:${d.health}:${d.headTrackingWeight}:${d.actionFlags}`} details={d} edit={edit} />
        </Section>
      )}

      {(d.enableParent || edit.patchChosen) && (
        <Section title="Enable parent" defaultOpen={false}>
          {edit.patchChosen
            ? <ReferenceEnableParentEditor key={`${d.formKey}:${JSON.stringify(d.enableParent)}`} enableParent={d.enableParent} edit={edit} />
            : (
              <>
                <Row label="Parent">{linkText(d.enableParent?.reference)}</Row>
                {typeof d.enableParent?.flags === 'number' && <Row label="Flags">{d.enableParent.flags}</Row>}
                <Row label="Opposite to parent">{yesNo(d.enableParent?.setOppositeToParent)}</Row>
                <Row label="Pop in">{yesNo(d.enableParent?.popIn)}</Row>
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {(linked.length > 0 || edit.patchChosen) && (
        <Section title="Linked references" defaultOpen={false}>
          {edit.patchChosen
            ? <ReferenceLinkedRefsEditor key={`${d.formKey}:${JSON.stringify(linked)}`} links={linked} edit={edit} />
            : (
              <>
                {linked.map((link, index) => (
                  <Row key={`linked-${index}`} label={linkText(link.keyword)}>{linkText(link.reference)}</Row>
                ))}
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {(d.ownership || typeof d.factionRank === 'number' || edit.patchChosen) && (
        <Section title="Owner and faction">
          {edit.patchChosen
            ? (
              <ReferenceOwnershipEditor
                key={`${d.formKey}:${JSON.stringify(d.ownership)}:${d.factionRank}`}
                ownership={d.ownership}
                factionRank={d.factionRank}
                edit={edit}
              />
            )
            : (
              <>
                {d.ownership && <Row label="Owner">{linkText(d.ownership.owner)}</Row>}
                {d.ownership && <Row label="No crime">{yesNo(d.ownership.noCrime)}</Row>}
                {typeof d.factionRank === 'number' && <Row label="Faction rank">{d.factionRank}</Row>}
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {(d.lock || edit.patchChosen || edit.onChoosePatch) && (
        <Section title="Lock">
          {edit.patchChosen
            ? <ReferenceLockEditor key={`${d.formKey}:${JSON.stringify(d.lock)}`} lock={d.lock} edit={edit} />
            : (
              <>
                <PatchChooserHint onChoose={edit.onChoosePatch} />
                {d.lock && (
                  <>
                    <Row label="Level">{d.lock.level}</Row>
                    {d.lock.levelName && <Row label="Level name">{d.lock.levelName}</Row>}
                    {d.lock.key && <Row label="Key">{linkText(d.lock.key)}</Row>}
                  </>
                )}
              </>
            )}
        </Section>
      )}

      {((d.activateParents?.parents ?? []).length > 0 || edit.patchChosen) && (
        <Section title="Activate parents" defaultOpen={false}>
          {edit.patchChosen
            ? <ReferenceActivateParentsEditor key={`parents:${d.formKey}:${JSON.stringify(d.activateParents)}`} details={d} edit={edit} />
            : (
              <>
                {typeof d.activateParents?.flags === 'number' && <Row label="Flags">{d.activateParents.flags}</Row>}
                {(d.activateParents?.parents ?? []).map((parent, index) => (
                  <Row key={`parent-${index}`} label={`Parent ${index + 1}`}>
                    {linkText(parent.reference)}
                    {typeof parent.delay === 'number' ? ` after ${parent.delay}` : ''}
                  </Row>
                ))}
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {(d.teleport || (edit.patchChosen && d.signature === 'REFR' && d.base?.signature === 'DOOR')) && (
        <Section title="Teleport" defaultOpen={false}>
          {edit.patchChosen
            ? <ReferenceTeleportEditor key={`${d.formKey}:${JSON.stringify(d.teleport)}`} formKey={d.formKey} teleport={d.teleport} landing={teleportLanding(d)} edit={edit} />
            : d.teleport && (
              <>
                <Row label="Door">{linkText(d.teleport.door)}</Row>
                {d.teleport.position && <Row label="Position">{vecText(d.teleport.position)}</Row>}
                {d.teleport.rotation && <Row label="Rotation">{vecText(d.teleport.rotation)}</Row>}
                {typeof d.teleport.flags === 'number' && <Row label="Flags">{d.teleport.flags}</Row>}
                {d.teleport.transitionInterior && <Row label="Interior">{linkText(d.teleport.transitionInterior)}</Row>}
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {d.primitive && (
        <Section title="Primitive" defaultOpen={false}>
          {edit.patchChosen
            ? (
              <>
                <Row label="Size">{primitiveSizeText(d.primitive.bounds)}</Row>
                <ReferencePrimitiveEditor key={`${d.formKey}:${JSON.stringify(d.primitive)}`} primitive={d.primitive} edit={edit} />
              </>
            )
            : (
              <>
                <Row label="Shape">{primitiveTypeName(d.primitive.type)}</Row>
                {d.primitive.bounds && <Row label="Size">{primitiveSizeText(d.primitive.bounds)}</Row>}
                {d.primitive.bounds && <Row label="Bounds (half-extent)">{vecText(d.primitive.bounds)}</Row>}
                {d.primitive.color && <Row label="Color">{d.primitive.color.join(', ')}</Row>}
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {d.spline && (
        <Section title="Bendable spline" defaultOpen={false}>
          {edit.patchChosen
            ? <ReferenceSplineEditor key={`spline:${d.formKey}:${JSON.stringify(d.spline)}`} details={d} edit={edit} />
            : <Row label="Slack and thickness">{`${d.spline.slack}, ${d.spline.thickness}, half extents ${vecText(d.spline.halfExtents)}`}</Row>}
        </Section>
      )}

      {(d.roomPortal || d.room || portals.length > 0 || edit.patchChosen) && (
        <Section title="Room and portal" defaultOpen={false}>
          {edit.patchChosen && (
            <ReferenceRoomEditor key={`room:${d.formKey}:${JSON.stringify([d.room, d.portals, d.multibound, d.multiboundPrimitive])}`} details={d} edit={edit} />
          )}
          {d.roomPortal && <Row label="Portal size">{`${d.roomPortal.width ?? 0} × ${d.roomPortal.height ?? 0}`}</Row>}
          {d.roomPortal?.position && <Row label="Portal position">{vecText(d.roomPortal.position)}</Row>}
          {d.room && <Row label="Linked room count">{d.room.linkedRoomCount}</Row>}
          {typeof d.room?.flags === 'number' && <Row label="Room flags">{d.room.flags}</Row>}
          {d.room && <Row label="Lighting template">{linkText(d.room.lightingTemplate)}</Row>}
          {d.room && <Row label="Image space">{linkText(d.room.imageSpace)}</Row>}
          {roomLinks.map((room, index) => (
            <Row key={`room-${index}`} label="Room">{linkText(room)}</Row>
          ))}
          {portals.map((portal, index) => (
            <Row key={`portal-${index}`} label="Portal">{`${linkText(portal.origin)} → ${linkText(portal.destination)}`}</Row>
          ))}
        </Section>
      )}

      {(d.lightData || edit.patchChosen) && (
        <Section title="Light" defaultOpen={false}>
          {d.lightData && lightRows(d.lightData).map(([label, value]) => (
            <Row key={label} label={label}>{value}</Row>
          ))}
          {edit.patchChosen && (
            <ReferenceLightEditor key={`light:${d.formKey}:${JSON.stringify([d.lightData, d.radius, d.alpha])}`} details={d} edit={edit} />
          )}
        </Section>
      )}

      {(patrols.length > 0 || edit.patchChosen) && (
        <Section title="Patrols" defaultOpen={false}>
          {edit.patchChosen && (
            <ReferencePatrolEditor key={`patrol:${d.formKey}:${JSON.stringify(d.patrols)}`} details={d} edit={edit} />
          )}
          {patrols.map((patrol, index) => (
            <Row key={`patrol-${index}`} label={`Patrol ${index + 1}`}>
              {[
                linkText(patrol.idle),
                typeof patrol.idleTime === 'number' ? `idle ${patrol.idleTime}` : '',
                linkText(patrol.topic),
                (patrol.topics ?? []).map((topic) => `${topic.type ?? ''} ${linkText(topic.topic)}`.trim()).join('; '),
              ].filter((part) => part !== '').join(' · ')}
            </Row>
          ))}
        </Section>
      )}

      {(d.mapMarker || edit.patchChosen) && (
        <Section title="Map marker" defaultOpen={false}>
          {edit.patchChosen
            ? <ReferenceMapMarkerEditor key={`marker:${d.formKey}:${JSON.stringify(d.mapMarker)}`} details={d} edit={edit} />
            : (
              <>
                <Row label="Name">{d.mapMarker?.name ?? ''}</Row>
                <Row label="Type">{d.mapMarker?.type ?? ''}</Row>
                <PatchChooserHint onChoose={edit.onChoosePatch} />
              </>
            )}
        </Section>
      )}

      {d.comments && (
        <Section title="Comments" defaultOpen={false}>
          <div className="ref-comment">{d.comments}</div>
        </Section>
      )}
    </>
  );
}

function ScriptSections({ details: d, edit }: { details: ReferenceDetails; edit?: ReferenceEditProps }) {
  const canAttach = edit?.patchChosen === true;
  if (!d.scripts && !d.baseScripts && !canAttach) return <div className="ref-muted">No scripts on this reference or its base.</div>;
  return (
    <>
      {(d.scripts || canAttach) && (
        <details className="ref-subsection" open>
          <summary>On the reference</summary>
          {edit && !edit.patchChosen && <PatchChooserHint onChoose={edit.onChoosePatch} />}
          {d.scripts ? <ScriptSetView set={d.scripts} edit={edit} /> : edit && <AttachScriptEditor edit={edit} />}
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
  return render(data.details);
}

export function ReferenceTab({ data, edit }: { data: ReferenceData; edit: ReferenceEditProps }) {
  const [open, setOpen] = useState<Record<string, boolean>>({});
  const setSectionOpen = useCallback((key: string, value: boolean) => {
    setOpen(prev => (prev[key] === value ? prev : { ...prev, [key]: value }));
  }, []);
  return (
    <SectionMemoryContext.Provider value={{ formKey: data.details?.formKey ?? '', open, setOpen: setSectionOpen }}>
      {withDetails(data, (details) => <ReferenceDetailSections details={details} edit={edit} />)}
    </SectionMemoryContext.Provider>
  );
}

export function ScriptsTab({ data, edit }: { data: ReferenceData; edit?: ReferenceEditProps }) {
  return <>{withDetails(data, (details) => <ScriptSections details={details} edit={edit} />)}</>;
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

export interface ReferenceMarkers {
  openByDefault: boolean;
  ignoredBySandbox: boolean;
}

export function ReferenceFlagsEditor({ flags, edit, markers }: {
  flags: ReferenceFlags;
  edit: ReferenceEditProps;
  markers?: ReferenceMarkers;
}) {
  const options = flags.options ?? [];
  if (!edit.patchChosen || options.length === 0) {
    return (
      <>
        {!edit.patchChosen && <PatchChooserHint onChoose={edit.onChoosePatch} />}
        <div className="ref-badges">
          {flags.names.map((flag) => (
            <span key={flag.bit} className="ref-badge">{flag.name}</span>
          ))}
        </div>
        {markers && (
          <>
            <Row label="Open by default">{markers.openByDefault ? 'Yes' : 'No'}</Row>
            <Row label="Ignored by sandbox">{markers.ignoredBySandbox ? 'Yes' : 'No'}</Row>
          </>
        )}
      </>
    );
  }
  return <FlagsForm stored={flags.raw} options={options} markers={markers} onEdit={edit.onEdit} />;
}

function FlagsForm({ stored, options, markers, onEdit }: {
  stored: number;
  options: FlagOption[];
  markers?: ReferenceMarkers;
  onEdit: (changes: CellEditChanges) => Promise<boolean>;
}) {
  const [draft, setDraft] = useState(stored);
  const [rawText, setRawText] = useState(formatRawFlags(stored));
  const [openByDefault, setOpenByDefault] = useState(markers?.openByDefault ?? false);
  const [ignoredBySandbox, setIgnoredBySandbox] = useState(markers?.ignoredBySandbox ?? false);
  const [busy, setBusy] = useState(false);

  const textValid = parseRawFlags(rawText) !== null;
  const flagsChanged = draft !== stored;
  const changes: CellEditChanges = {};
  if (flagsChanged) changes.flags = draft;
  if (markers && openByDefault !== markers.openByDefault) changes.openByDefault = openByDefault;
  if (markers && ignoredBySandbox !== markers.ignoredBySandbox) changes.ignoredBySandbox = ignoredBySandbox;
  const changed = Object.keys(changes).length > 0;
  const allowed = !flagsChanged || flagsChangeAllowed(stored, draft, options);
  const canApply = textValid && changed && allowed && !busy;

  const update = (next: number) => {
    setDraft(next);
    setRawText(formatRawFlags(next));
  };

  const reset = () => {
    update(stored);
    setOpenByDefault(markers?.openByDefault ?? false);
    setIgnoredBySandbox(markers?.ignoredBySandbox ?? false);
  };

  const apply = async () => {
    if (!canApply) return;
    setBusy(true);
    try {
      if (!(await onEdit(changes))) reset();
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      <div className="ref-flag-list">
        {flagCheckboxes(draft, options).map((item) => (
          <label key={item.bit} className={item.editable ? 'ref-flag-option' : 'ref-flag-option ref-flag-fixed'}>
            <input
              type="checkbox"
              checked={item.checked}
              disabled={!item.editable || busy}
              onChange={(e) => update(withFlag(draft, item.bit, e.currentTarget.checked))}
            />
            <span>{item.name}</span>
          </label>
        ))}
        {markers && (
          <>
            <label className="ref-flag-option">
              <input
                type="checkbox"
                checked={openByDefault}
                disabled={busy}
                onChange={(e) => setOpenByDefault(e.currentTarget.checked)}
              />
              <span>Open by default</span>
            </label>
            <label className="ref-flag-option">
              <input
                type="checkbox"
                checked={ignoredBySandbox}
                disabled={busy}
                onChange={(e) => setIgnoredBySandbox(e.currentTarget.checked)}
              />
              <span>Ignored by sandbox</span>
            </label>
          </>
        )}
      </div>
      <label className="ref-edit-field">
        <span>Raw flags</span>
        <input
          type="text"
          value={rawText}
          disabled={busy}
          spellCheck={false}
          onChange={(e) => {
            setRawText(e.currentTarget.value);
            const parsed = parseRawFlags(e.currentTarget.value);
            if (parsed !== null) setDraft(parsed);
          }}
        />
      </label>
      {!textValid && <div className="ref-error">Raw flags must be hex, up to 8 digits.</div>}
      {textValid && flagsChanged && !allowed && <div className="ref-error">Only the editable flags can change; the other bits are fixed.</div>}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={!canApply} onClick={() => void apply()}>Apply flags</button>
      </div>
    </div>
  );
}

const EMPTY_LOCK: LockDraft = { level: 0, key: null, flags: 0 };

function isEmptyLock(lock: LockDraft): boolean {
  return lock.level === 0 && lock.key === null && lock.flags === 0;
}

export function ReferenceLockEditor({ lock, edit }: { lock: ReferenceDetails['lock']; edit: ReferenceEditProps }) {
  const base = lock ? lockDraftOf(lock) : EMPTY_LOCK;
  const current = lock && !isEmptyLock(base) ? base : null;
  const [level, setLevel] = useState(base.level);
  const [keyForm, setKeyForm] = useState(base.key);
  const [flagsText, setFlagsText] = useState(String(base.flags));
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);

  const flags = parseByte(flagsText);
  const draft: LockDraft | null = flags === null ? null : { level, key: keyForm, flags };
  const next = draft !== null && !isEmptyLock(draft) ? draft : null;
  const change = draft === null ? undefined : lockChange(current, next);
  const canApply = change !== undefined && !busy;
  const levelOptions = LOCK_LEVELS.some((entry) => entry.level === level)
    ? LOCK_LEVELS
    : [...LOCK_LEVELS, { level, name: lockLevelLabel(level) }];

  const reset = () => {
    setLevel(base.level);
    setKeyForm(base.key);
    setFlagsText(String(base.flags));
  };

  const apply = async () => {
    if (change === undefined || busy) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit({ lock: change }))) reset();
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      <label className="ref-edit-field">
        <span>Level</span>
        <select value={level} disabled={busy} onChange={(e) => setLevel(Number(e.currentTarget.value))}>
          {levelOptions.map((entry) => (
            <option key={entry.level} value={entry.level}>{entry.name}</option>
          ))}
        </select>
      </label>
      <div className="ref-edit-field">
        <span>Key</span>
        <span className="ref-lock-key">{keyForm ?? 'None'}</span>
      </div>
      <label className="ref-edit-field">
        <span>Raw flags</span>
        <input
          type="text"
          value={flagsText}
          disabled={busy}
          spellCheck={false}
          onChange={(e) => setFlagsText(e.currentTarget.value)}
        />
      </label>
      {flags === null && <div className="ref-error">Lock flags must be a whole number from 0 to 255.</div>}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={busy} onClick={() => setPicking(true)}>Pick key</button>
        <button className="papyrus-copy" disabled={busy || keyForm === null} onClick={() => setKeyForm(null)}>Clear key</button>
        <button className="papyrus-copy" disabled={!canApply} onClick={() => void apply()}>Apply lock</button>
      </div>
      {picking && (
        <RecordPicker
          title="Lock key"
          refType="KEYM"
          refTypes="KEYM"
          onPick={(formKey) => { setKeyForm(formKey); setPicking(false); }}
          onClose={() => setPicking(false)}
        />
      )}
    </div>
  );
}

type OwnerSignature = 'NPC_' | 'FACT';

export function ReferenceOwnershipEditor({ ownership, factionRank, edit }: {
  ownership: ReferenceDetails['ownership'];
  factionRank: number | null;
  edit: ReferenceEditProps;
}) {
  const storedOwner = ownership?.owner?.formKey ?? null;
  const storedSignature = ownership?.owner?.signature ?? null;
  const stored: OwnershipState = { owner: storedOwner, noCrime: ownership?.noCrime ?? false, rank: factionRank };
  const storedRankText = factionRank === null ? '' : String(factionRank);

  const [owner, setOwner] = useState<string | null>(storedOwner);
  const [ownerSignature, setOwnerSignature] = useState<string | null>(storedSignature);
  const [noCrime, setNoCrime] = useState(stored.noCrime);
  const [rankText, setRankText] = useState(storedRankText);
  const [picking, setPicking] = useState<OwnerSignature | null>(null);
  const [busy, setBusy] = useState(false);

  const isFaction = owner !== null && ownerSignature === 'FACT';
  const rank = parseFactionRank(rankText);
  const rankInvalid = rank === undefined || (rank !== null && !isFaction);
  const draftRank = isFaction && typeof rank === 'number' ? rank : null;
  const change = ownershipChange(stored, { owner, noCrime, rank: draftRank });
  const canApply = change !== undefined && !rankInvalid && !busy;

  const reset = () => {
    setOwner(storedOwner);
    setOwnerSignature(storedSignature);
    setNoCrime(stored.noCrime);
    setRankText(storedRankText);
  };

  const apply = async () => {
    if (!canApply || change === undefined) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit({ ownership: change }))) reset();
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      <div className="ref-edit-field">
        <span>Owner</span>
        <span className="ref-lock-key">{owner ?? 'None'}</span>
      </div>
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={busy} onClick={() => setPicking('NPC_')}>Pick NPC</button>
        <button className="papyrus-copy" disabled={busy} onClick={() => setPicking('FACT')}>Pick faction</button>
        <button
          className="papyrus-copy"
          disabled={busy || owner === null}
          onClick={() => {
            setOwner(null);
            setOwnerSignature(null);
            setRankText('');
          }}
        >
          Clear owner
        </button>
      </div>
      <label className="ref-flag-option">
        <input type="checkbox" checked={noCrime} disabled={busy} onChange={(e) => setNoCrime(e.currentTarget.checked)} />
        <span>No crime</span>
      </label>
      <label className="ref-edit-field">
        <span>Faction rank</span>
        <input
          type="text"
          inputMode="numeric"
          value={rankText}
          disabled={busy || !isFaction}
          spellCheck={false}
          onChange={(e) => setRankText(e.currentTarget.value)}
        />
      </label>
      {rankInvalid && (
        <div className="ref-error">
          {rank === undefined ? 'Faction rank must be a whole number.' : 'Faction rank needs a faction owner.'}
        </div>
      )}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={!canApply} onClick={() => void apply()}>Apply owner</button>
      </div>
      {picking && (
        <RecordPicker
          title={picking === 'FACT' ? 'Owner faction' : 'Owner NPC'}
          refType={picking}
          refTypes={picking}
          onPick={(formKey) => {
            setOwner(formKey);
            setOwnerSignature(picking);
            if (picking === 'NPC_') setRankText('');
            setPicking(null);
          }}
          onClose={() => setPicking(null)}
        />
      )}
    </div>
  );
}

type Primitive = NonNullable<ReferenceDetails['primitive']>;

const BOUNDS_LABELS = ['X', 'Y', 'Z'];
const COLOUR_LABELS = ['R', 'G', 'B', 'A'];

const isNumber = (value: number | null): value is number => value !== null;

function numbersOf(texts: string[]): number[] | null {
  const values = texts.map(parseFiniteNumber);
  return values.every(isNumber) ? values : null;
}

export function ReferencePrimitiveEditor({ primitive, edit }: { primitive: Primitive; edit: ReferenceEditProps }) {
  const storedBounds = [primitive.bounds.x, primitive.bounds.y, primitive.bounds.z];
  const storedColor = primitive.color;
  const [boundsText, setBoundsText] = useState(storedBounds.map(String));
  const [colorText, setColorText] = useState(storedColor.map(String));
  const [busy, setBusy] = useState(false);

  const bounds = numbersOf(boundsText);
  const color = numbersOf(colorText);
  const boundsInvalid = bounds === null || bounds.some((value) => value < 0);
  const colorInvalid = color === null || color.length !== 4;
  const change = !boundsInvalid && !colorInvalid
    ? primitiveChange({ bounds: storedBounds, color: storedColor }, { bounds, color })
    : undefined;
  const canApply = change !== undefined && !busy;

  const reset = () => {
    setBoundsText(storedBounds.map(String));
    setColorText(storedColor.map(String));
  };

  const apply = async () => {
    if (change === undefined || busy) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit({ primitive: change }))) reset();
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      <div className="ref-edit-field">
        <span>Shape</span>
        <span>{primitiveTypeName(primitive.type)}</span>
      </div>
      {BOUNDS_LABELS.map((label, index) => (
        <label key={label} className="ref-edit-field">
          <span>{`Half-extent ${label}`}</span>
          <input
            type="text"
            inputMode="decimal"
            value={boundsText[index]}
            disabled={busy}
            spellCheck={false}
            onChange={(e) => setBoundsText(boundsText.map((text, i) => (i === index ? e.currentTarget.value : text)))}
          />
        </label>
      ))}
      {COLOUR_LABELS.map((label, index) => (
        <label key={label} className="ref-edit-field">
          <span>{`Colour ${label}`}</span>
          <input
            type="text"
            inputMode="decimal"
            value={colorText[index]}
            disabled={busy}
            spellCheck={false}
            onChange={(e) => setColorText(colorText.map((text, i) => (i === index ? e.currentTarget.value : text)))}
          />
        </label>
      ))}
      {boundsInvalid && <div className="ref-error">Half-extents must be non-negative numbers.</div>}
      {!boundsInvalid && colorInvalid && <div className="ref-error">Colour must be four numbers.</div>}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={!canApply} onClick={() => void apply()}>Apply primitive</button>
      </div>
    </div>
  );
}
