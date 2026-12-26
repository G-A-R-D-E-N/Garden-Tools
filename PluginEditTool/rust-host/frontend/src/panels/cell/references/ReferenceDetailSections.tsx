import { unsupportedPlacedEdit } from '../../../core/unportedMethods';
import type { CellEditChanges } from '../../../core/backend';
import type { ReactNode } from 'react';
import { PatchChooserHint } from '../patch/CellPatchPicker';
import type { ReferenceDetails } from './referenceDetails';
import type { ReferenceEditProps } from './referenceEditTypes';
import { CopyButton, Row, Section } from './ReferenceRows';
import { lightRows, linkText, markerLabel, primitiveSizeText, teleportLanding, vecText, yesNo } from './referenceText';
import { primitiveTypeName } from '../viewport/cellPrimitive';
import { ReferenceEnableParentEditor, ReferenceLinkedRefsEditor, ReferenceTeleportEditor } from './ReferenceLinkEditors';
import {
  ReferenceActivateParentsEditor, ReferenceExtraDataEditor, ReferenceLightEditor, ReferenceMapMarkerEditor,
  ReferencePatrolEditor, ReferencePlacementEditor, ReferenceRoomEditor, ReferenceSplineEditor, ReferenceZoneEditor,
} from './ReferenceFieldEditors';
import {
  ReferenceFlagsEditor,
  ReferenceLockEditor,
  ReferenceOwnershipEditor,
  ReferencePrimitiveEditor,
} from './ReferenceCoreEditors';

type SectionProps = { details: ReferenceDetails; edit: ReferenceEditProps };

function IdentitySection({ details: d }: { details: ReferenceDetails }) {
  return (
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
  );
}

function TransformSection({ details: d }: { details: ReferenceDetails }) {
  if (!d.transform) return null;
  return (
    <Section title="Transform">
      {d.transform.position && <Row label="Position">{vecText(d.transform.position)}</Row>}
      {d.transform.rotation && <Row label="Rotation">{vecText(d.transform.rotation)}</Row>}
      {typeof d.transform.scale === 'number' && <Row label="Scale">{d.transform.scale}</Row>}
    </Section>
  );
}

function EditHint({ edit }: { edit: ReferenceEditProps }) {
  if (edit.blocked) return <div className="ref-muted">Editing this is not available in this host yet.</div>;
  return <PatchChooserHint onChoose={edit.onChoosePatch} />;
}

function gated(edit: ReferenceEditProps, key: keyof CellEditChanges): ReferenceEditProps {
  if (!unsupportedPlacedEdit({ [key]: null })) return edit;
  return { ...edit, patchChosen: false, onChoosePatch: undefined, blocked: true };
}

function FlagsSection({ details: d, edit }: SectionProps) {
  if (!d.flags) return null;
  return (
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
  );
}

function PlacementSection({ details: d, edit }: SectionProps) {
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
  if (d.mapMarker) placement.push(<Row key="marker" label="Map marker">{markerLabel(d.mapMarker)}</Row>);
  if (!(placement.length > 0 || edit.patchChosen)) return null;
  return (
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
  );
}

function ExtraDataSection({ details: d, edit }: SectionProps) {
  if (!edit.patchChosen) return null;
  return (
    <Section title="Extra data" defaultOpen={false}>
      <ReferenceExtraDataEditor key={`extra:${d.formKey}:${d.count}:${d.health}:${d.headTrackingWeight}:${d.actionFlags}`} details={d} edit={edit} />
    </Section>
  );
}

function EnableParentSection({ details: d, edit }: SectionProps) {
  if (!(d.enableParent || edit.patchChosen)) return null;
  return (
    <Section title="Enable parent" defaultOpen={false}>
      {edit.patchChosen
        ? <ReferenceEnableParentEditor key={`${d.formKey}:${JSON.stringify(d.enableParent)}`} enableParent={d.enableParent} edit={edit} />
        : (
          <>
            <Row label="Parent">{linkText(d.enableParent?.reference)}</Row>
            {typeof d.enableParent?.flags === 'number' && <Row label="Flags">{d.enableParent.flags}</Row>}
            <Row label="Opposite to parent">{yesNo(d.enableParent?.setOppositeToParent)}</Row>
            <Row label="Pop in">{yesNo(d.enableParent?.popIn)}</Row>
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function LinkedRefsSection({ details: d, edit }: SectionProps) {
  const linked = d.linkedReferences ?? [];
  if (!(linked.length > 0 || edit.patchChosen)) return null;
  return (
    <Section title="Linked references" defaultOpen={false}>
      {edit.patchChosen
        ? <ReferenceLinkedRefsEditor key={`${d.formKey}:${JSON.stringify(linked)}`} links={linked} edit={edit} />
        : (
          <>
            {linked.map((link, index) => (
              <Row key={`linked-${index}`} label={linkText(link.keyword)}>{linkText(link.reference)}</Row>
            ))}
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function OwnershipSection({ details: d, edit }: SectionProps) {
  if (!(d.ownership || typeof d.factionRank === 'number' || edit.patchChosen)) return null;
  return (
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
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function LockSection({ details: d, edit }: SectionProps) {
  if (!(d.lock || edit.patchChosen || edit.onChoosePatch)) return null;
  return (
    <Section title="Lock">
      {edit.patchChosen
        ? <ReferenceLockEditor key={`${d.formKey}:${JSON.stringify(d.lock)}`} lock={d.lock} edit={edit} />
        : (
          <>
            <EditHint edit={edit} />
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
  );
}

function ActivateParentsSection({ details: d, edit }: SectionProps) {
  if (!((d.activateParents?.parents ?? []).length > 0 || edit.patchChosen)) return null;
  return (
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
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function TeleportSection({ details: d, edit }: SectionProps) {
  if (!(d.teleport || (edit.patchChosen && d.signature === 'REFR' && d.base?.signature === 'DOOR'))) return null;
  return (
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
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function PrimitiveSection({ details: d, edit }: SectionProps) {
  if (!d.primitive) return null;
  return (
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
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function SplineSection({ details: d, edit }: SectionProps) {
  if (!d.spline) return null;
  return (
    <Section title="Bendable spline" defaultOpen={false}>
      {edit.patchChosen
        ? <ReferenceSplineEditor key={`spline:${d.formKey}:${JSON.stringify(d.spline)}`} details={d} edit={edit} />
        : <Row label="Slack and thickness">{`${d.spline.slack}, ${d.spline.thickness}, half extents ${vecText(d.spline.halfExtents)}`}</Row>}
    </Section>
  );
}

function RoomSection({ details: d, edit }: SectionProps) {
  const portals = d.portals ?? [];
  const roomLinks = d.room?.linkedRooms ?? [];
  if (!(d.roomPortal || d.room || portals.length > 0 || edit.patchChosen)) return null;
  return (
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
  );
}

function LightSection({ details: d, edit }: SectionProps) {
  if (!(d.lightData || edit.patchChosen)) return null;
  return (
    <Section title="Light" defaultOpen={false}>
      {d.lightData && lightRows(d.lightData).map(([label, value]) => (
        <Row key={label} label={label}>{value}</Row>
      ))}
      {edit.patchChosen && (
        <ReferenceLightEditor key={`light:${d.formKey}:${JSON.stringify([d.lightData, d.radius, d.alpha])}`} details={d} edit={edit} />
      )}
    </Section>
  );
}

function PatrolsSection({ details: d, edit }: SectionProps) {
  const patrols = d.patrols ?? [];
  if (!(patrols.length > 0 || edit.patchChosen)) return null;
  return (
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
  );
}

function MapMarkerSection({ details: d, edit }: SectionProps) {
  if (!(d.mapMarker || edit.patchChosen)) return null;
  return (
    <Section title="Map marker" defaultOpen={false}>
      {edit.patchChosen
        ? <ReferenceMapMarkerEditor key={`marker:${d.formKey}:${JSON.stringify(d.mapMarker)}`} details={d} edit={edit} />
        : (
          <>
            <Row label="Name">{d.mapMarker?.name ?? ''}</Row>
            <Row label="Type">{d.mapMarker?.type ?? ''}</Row>
            <EditHint edit={edit} />
          </>
        )}
    </Section>
  );
}

function CommentsSection({ details: d }: { details: ReferenceDetails }) {
  if (!d.comments) return null;
  return (
    <Section title="Comments" defaultOpen={false}>
      <div className="ref-comment">{d.comments}</div>
    </Section>
  );
}

export default function ReferenceDetailSections({ details: d, edit }: SectionProps) {
  const extra = gated(edit, 'fields');
  return (
    <>
      <IdentitySection details={d} />
      <TransformSection details={d} />
      <FlagsSection details={d} edit={edit} />
      <PlacementSection details={d} edit={extra} />
      <ExtraDataSection details={d} edit={extra} />
      <EnableParentSection details={d} edit={edit} />
      <LinkedRefsSection details={d} edit={edit} />
      <OwnershipSection details={d} edit={edit} />
      <LockSection details={d} edit={gated(edit, 'lock')} />
      <ActivateParentsSection details={d} edit={extra} />
      <TeleportSection details={d} edit={edit} />
      <PrimitiveSection details={d} edit={gated(edit, 'primitive')} />
      <SplineSection details={d} edit={extra} />
      <RoomSection details={d} edit={extra} />
      <LightSection details={d} edit={extra} />
      <PatrolsSection details={d} edit={extra} />
      <MapMarkerSection details={d} edit={extra} />
      <CommentsSection details={d} />
    </>
  );
}
