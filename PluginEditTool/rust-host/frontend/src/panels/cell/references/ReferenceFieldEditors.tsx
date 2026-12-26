import { useState, type ReactNode } from 'react';
import {
  ACTION_FLAG_BITS, MAP_MARKER_BITS, LIGHT_LABELS, activateParentsGroups, extraDataGroups, fieldsChange, lightGroups,
  mapMarkerGroups, patrolGroups, placementGroups, roomGroups, storedActivateParents, storedExtraData, storedLight,
  storedMapMarker, storedPatrols, storedPlacement, storedRoom, storedZone, zoneGroups, type ActivateParentsDraft,
  type ExtraDataDraft, type FieldGroups, type LightDraft, type MapMarkerDraft, type PatrolDraft, type PlacementDraft,
  type RoomDraft, type ZoneDraft, splineGroups, storedSpline, type SplineDraft,
} from '../../../util/referenceFieldGroups';
import { normalizeReferenceDetails, type ReferenceDetails } from './referenceDetails';
import type { ReferenceEditProps } from './referenceEditTypes';
import LinkField from './LinkField';
import { BitBoxes } from './ReferenceLinkEditors';

const PLACED = 'REFR,ACHR';
const LEVELS = ['Easy', 'Medium', 'Hard', 'Very Hard'];

function GroupEditor<T>({ stored, groupsOf, edit, label, children }: {
  stored: T;
  groupsOf: (draft: T) => FieldGroups | null;
  edit: ReferenceEditProps;
  label: string;
  children: (draft: T, set: (next: T) => void, busy: boolean) => ReactNode;
}) {
  const [draft, setDraft] = useState(stored);
  const [busy, setBusy] = useState(false);
  const next = groupsOf(draft);
  const change = next === null ? undefined : fieldsChange(groupsOf(stored) ?? {}, next);

  const apply = async () => {
    if (change === undefined || busy) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit(change))) setDraft(stored);
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      {children(draft, setDraft, busy)}
      {next === null && <div className="ref-error">Some values are not valid.</div>}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={change === undefined || busy} onClick={() => void apply()}>{`Apply ${label}`}</button>
      </div>
    </div>
  );
}

function TextField({ label, value, disabled, onChange }: {
  label: string;
  value: string;
  disabled: boolean;
  onChange: (value: string) => void;
}) {
  return (
    <div className="ref-edit-field">
      <span>{label}</span>
      <input type="text" aria-label={label} value={value} disabled={disabled} spellCheck={false} onChange={(e) => onChange(e.currentTarget.value)} />
    </div>
  );
}

function Toggle({ label, checked, disabled, onChange }: {
  label: string;
  checked: boolean;
  disabled: boolean;
  onChange: (checked: boolean) => void;
}) {
  return (
    <label className="ref-flag-option">
      <input type="checkbox" checked={checked} disabled={disabled} onChange={(e) => onChange(e.currentTarget.checked)} />
      <span>{label}</span>
    </label>
  );
}

function LinkList({ label, values, refTypes, disabled, onChange }: {
  label: string;
  values: (string | null)[];
  refTypes: string;
  disabled: boolean;
  onChange: (values: (string | null)[]) => void;
}) {
  return (
    <>
      {values.map((value, index) => (
        <div key={index} className="ref-link-row">
          <LinkField label={`${label} ${index + 1}`} value={value} title={label} refTypes={refTypes} disabled={disabled} required
            onChange={(next) => onChange(values.map((old, at) => (at === index ? next : old)))} />
          <div className="ref-actions">
            <button className="papyrus-copy" disabled={disabled} onClick={() => onChange(values.filter((_, at) => at !== index))}>
              {`Remove ${label.toLowerCase()} ${index + 1}`}
            </button>
          </div>
        </div>
      ))}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={disabled} onClick={() => onChange([...values, null])}>{`Add ${label.toLowerCase()}`}</button>
      </div>
    </>
  );
}

export function ReferenceExtraDataEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<ExtraDataDraft> stored={storedExtraData(d)} groupsOf={extraDataGroups} edit={edit} label="extra data">
      {(d, set, busy) => (
        <>
          <TextField label="Count" value={d.count} disabled={busy} onChange={(count) => set({ ...d, count })} />
          <TextField label="Health %" value={d.health} disabled={busy} onChange={(health) => set({ ...d, health })} />
          <TextField label="Head-tracking weight" value={d.headTracking} disabled={busy} onChange={(headTracking) => set({ ...d, headTracking })} />
          <Toggle label="Has action flag" checked={d.actionFlags !== null} disabled={busy} onChange={(on) => set({ ...d, actionFlags: on ? 0 : null })} />
          {d.actionFlags !== null && (
            <BitBoxes bits={ACTION_FLAG_BITS} value={d.actionFlags} disabled={busy} onChange={(actionFlags) => set({ ...d, actionFlags })} />
          )}
        </>
      )}
    </GroupEditor>
  );
}

export function ReferenceZoneEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<ZoneDraft> stored={storedZone(d)} groupsOf={zoneGroups} edit={edit} label="level and zone">
      {(d, set, busy) => (
        <>
          <div className="ref-edit-field">
            <span>Level modifier</span>
            <select aria-label="Level modifier" value={d.levelModifier} disabled={busy} onChange={(e) => set({ ...d, levelModifier: e.currentTarget.value })}>
              <option value="">None</option>
              {LEVELS.map((name, index) => <option key={name} value={String(index)}>{name}</option>)}
            </select>
          </div>
          <LinkField label="Encounter zone" value={d.encounterZone} title="Encounter zone" refTypes="ECZN" disabled={busy} onChange={(encounterZone) => set({ ...d, encounterZone })} />
        </>
      )}
    </GroupEditor>
  );
}

export function ReferencePlacementEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<PlacementDraft> stored={storedPlacement(d)} groupsOf={placementGroups} edit={edit} label="emittance and location types">
      {(d, set, busy) => (
        <>
          <LinkField label="Emittance" value={d.emittance} title="Emittance" refTypes="LIGH,REGN" disabled={busy} onChange={(emittance) => set({ ...d, emittance })} />
          <LinkList label="Location type" values={d.locationTypes} refTypes="LCRT" disabled={busy} onChange={(locationTypes) => set({ ...d, locationTypes })} />
        </>
      )}
    </GroupEditor>
  );
}

export function ReferenceRoomEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<RoomDraft> stored={storedRoom(d)} groupsOf={roomGroups} edit={edit} label="room and portal">
      {(d, set, busy) => (
        <>
          <LinkField label="Multibound reference" value={d.multibound} title="Multibound reference" refTypes={PLACED} disabled={busy} onChange={(multibound) => set({ ...d, multibound })} />
          <Toggle label="Multibound primitive" checked={d.multiboundPrimitive} disabled={busy} onChange={(multiboundPrimitive) => set({ ...d, multiboundPrimitive })} />
          <Toggle label="Has room data" checked={d.hasRoom} disabled={busy} onChange={(hasRoom) => set({ ...d, hasRoom })} />
          {d.hasRoom && (
            <>
              <LinkField label="Lighting template" value={d.lightingTemplate} title="Lighting template" refTypes="LGTM" disabled={busy} onChange={(lightingTemplate) => set({ ...d, lightingTemplate })} />
              <LinkField label="Image space" value={d.imageSpace} title="Image space" refTypes="IMGS" disabled={busy} onChange={(imageSpace) => set({ ...d, imageSpace })} />
              <LinkList label="Linked room" values={d.linkedRooms} refTypes={PLACED} disabled={busy} onChange={(linkedRooms) => set({ ...d, linkedRooms })} />
            </>
          )}
          {d.portals.map((portal, index) => (
            <div key={index} className="ref-link-row">
              <LinkField label={`Portal ${index + 1} origin`} value={portal.origin} title="Portal origin" refTypes={PLACED} disabled={busy}
                onChange={(origin) => set({ ...d, portals: d.portals.map((old, at) => (at === index ? { ...old, origin } : old)) })} />
              <LinkField label={`Portal ${index + 1} destination`} value={portal.destination} title="Portal destination" refTypes={PLACED} disabled={busy}
                onChange={(destination) => set({ ...d, portals: d.portals.map((old, at) => (at === index ? { ...old, destination } : old)) })} />
              <div className="ref-actions">
                <button className="papyrus-copy" disabled={busy} onClick={() => set({ ...d, portals: d.portals.filter((_, at) => at !== index) })}>{`Remove portal ${index + 1}`}</button>
              </div>
            </div>
          ))}
          <div className="ref-actions">
            <button className="papyrus-copy" disabled={busy} onClick={() => set({ ...d, portals: [...d.portals, { origin: null, destination: null }] })}>Add portal</button>
          </div>
        </>
      )}
    </GroupEditor>
  );
}

export function ReferenceLightEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<LightDraft> stored={storedLight(d)} groupsOf={lightGroups} edit={edit} label="light">
      {(d, set, busy) => (
        <>
          <TextField label="Radius" value={d.radius} disabled={busy} onChange={(radius) => set({ ...d, radius })} />
          <Toggle label="Has light data" checked={d.hasLight} disabled={busy} onChange={(hasLight) => set({ ...d, hasLight })} />
          {d.hasLight && LIGHT_LABELS.map((label, index) => (
            <TextField key={label} label={label} value={d.light[index]} disabled={busy}
              onChange={(text) => set({ ...d, light: d.light.map((old, at) => (at === index ? text : old)) })} />
          ))}
          <Toggle label="Has alpha" checked={d.hasAlpha} disabled={busy} onChange={(hasAlpha) => set({ ...d, hasAlpha })} />
          {d.hasAlpha && ['Alpha cutoff', 'Alpha base'].map((label, index) => (
            <TextField key={label} label={label} value={d.alpha[index]} disabled={busy}
              onChange={(text) => set({ ...d, alpha: d.alpha.map((old, at) => (at === index ? text : old)) })} />
          ))}
        </>
      )}
    </GroupEditor>
  );
}

export function ReferencePatrolEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const normalized = normalizeReferenceDetails(details);
  const isActor = normalized.signature === 'ACHR';
  return (
    <GroupEditor<PatrolDraft[]> stored={storedPatrols(normalized)} groupsOf={(draft) => patrolGroups(draft, isActor)} edit={edit} label="patrols">
      {(patrols, set, busy) => {
        const patch = (index: number, next: Partial<PatrolDraft>) =>
          set(patrols.map((old, at) => (at === index ? { ...old, ...next } : old)));
        return (
          <>
            {patrols.map((patrol, index) => (
              <div key={index} className="ref-link-row">
                <TextField label={`Patrol ${index + 1} idle time`} value={patrol.idleTime} disabled={busy} onChange={(idleTime) => patch(index, { idleTime })} />
                <LinkField label={`Patrol ${index + 1} idle`} value={patrol.idle} title="Patrol idle" refTypes="IDLE" disabled={busy} onChange={(idle) => patch(index, { idle })} />
                {isActor && (
                  <LinkField label={`Patrol ${index + 1} topic`} value={patrol.topic} title="Patrol topic" refTypes="DIAL" disabled={busy} onChange={(topic) => patch(index, { topic })} />
                )}
                {patrol.topics.map((topic, at) => (
                  <div key={at} className="ref-edit-field">
                    <select aria-label={`Patrol ${index + 1} topic data ${at + 1} type`} value={topic.type} disabled={busy}
                      onChange={(e) => patch(index, { topics: patrol.topics.map((old, i) => (i === at ? { ...old, type: e.currentTarget.value === '1' ? 1 : 0 } : old)) })}>
                      <option value={0}>Topic</option>
                      <option value={1}>Subtype</option>
                    </select>
                    {topic.type === 0
                      ? <LinkField label={`Patrol ${index + 1} topic data ${at + 1}`} value={topic.topic} title="Topic" refTypes="DIAL" disabled={busy} required
                          onChange={(next) => patch(index, { topics: patrol.topics.map((old, i) => (i === at ? { ...old, topic: next } : old)) })} />
                      : <input type="text" aria-label={`Patrol ${index + 1} topic data ${at + 1} subtype`} value={topic.subtype} disabled={busy} maxLength={4} spellCheck={false}
                          onChange={(e) => patch(index, { topics: patrol.topics.map((old, i) => (i === at ? { ...old, subtype: e.currentTarget.value } : old)) })} />}
                    <button className="papyrus-copy" disabled={busy} onClick={() => patch(index, { topics: patrol.topics.filter((_, i) => i !== at) })}>{`Remove topic data ${at + 1}`}</button>
                  </div>
                ))}
                <div className="ref-actions">
                  <button className="papyrus-copy" disabled={busy} onClick={() => patch(index, { topics: [...patrol.topics, { type: 0, topic: null, subtype: '' }] })}>{`Add topic data to patrol ${index + 1}`}</button>
                  <button className="papyrus-copy" disabled={busy} onClick={() => set(patrols.filter((_, at) => at !== index))}>{`Remove patrol ${index + 1}`}</button>
                </div>
              </div>
            ))}
            <div className="ref-actions">
              <button className="papyrus-copy" disabled={busy} onClick={() => set([...patrols, { idleTime: '0', idle: null, topic: null, topics: [] }])}>Add patrol</button>
            </div>
          </>
        );
      }}
    </GroupEditor>
  );
}

export function ReferenceActivateParentsEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<ActivateParentsDraft> stored={storedActivateParents(d)} groupsOf={activateParentsGroups} edit={edit} label="activate parents">
      {(d, set, busy) => (
        <>
          <Toggle label="Parent activate only" checked={(d.flags ?? 0) === 1} disabled={busy} onChange={(on) => set({ ...d, flags: on ? 1 : 0 })} />
          {d.parents.map((parent, index) => (
            <div key={index} className="ref-link-row">
              <LinkField label={`Parent ${index + 1}`} value={parent.reference} title="Activate parent" refTypes={PLACED} disabled={busy} required
                onChange={(reference) => set({ ...d, parents: d.parents.map((old, at) => (at === index ? { ...old, reference } : old)) })} />
              <TextField label={`Parent ${index + 1} delay`} value={parent.delay} disabled={busy}
                onChange={(delay) => set({ ...d, parents: d.parents.map((old, at) => (at === index ? { ...old, delay } : old)) })} />
              <div className="ref-actions">
                <button className="papyrus-copy" disabled={busy} onClick={() => set({ ...d, parents: d.parents.filter((_, at) => at !== index) })}>{`Remove parent ${index + 1}`}</button>
              </div>
            </div>
          ))}
          <div className="ref-actions">
            <button className="papyrus-copy" disabled={busy} onClick={() => set({ ...d, flags: d.flags ?? 0, parents: [...d.parents, { reference: null, delay: '0' }] })}>Add parent</button>
          </div>
        </>
      )}
    </GroupEditor>
  );
}

export function ReferenceMapMarkerEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<MapMarkerDraft> stored={storedMapMarker(d)} groupsOf={mapMarkerGroups} edit={edit} label="map marker">
      {(d, set, busy) => (
        <>
          <Toggle label="Has map marker" checked={d.present} disabled={busy} onChange={(present) => set({ ...d, present })} />
          {d.present && (
            <>
              <BitBoxes bits={MAP_MARKER_BITS} value={d.flags} disabled={busy} onChange={(flags) => set({ ...d, flags })} />
              {d.nameStringId === null
                ? <TextField label="Marker name" value={d.name} disabled={busy} onChange={(name) => set({ ...d, name })} />
                : (
                  <div className="ref-edit-field">
                    <span>Marker name</span>
                    <span>{`Localized string ${d.nameStringId}, kept as it is`}</span>
                    <button className="papyrus-copy" disabled={busy} onClick={() => set({ ...d, nameStringId: null, name: '' })}>Type a new name</button>
                  </div>
                )}
              <TextField label="Marker type" value={d.type} disabled={busy} onChange={(type) => set({ ...d, type })} />
            </>
          )}
        </>
      )}
    </GroupEditor>
  );
}

export function ReferenceSplineEditor({ details, edit }: { details: ReferenceDetails; edit: ReferenceEditProps }) {
  const d = normalizeReferenceDetails(details);
  return (
    <GroupEditor<SplineDraft> stored={storedSpline(d)} groupsOf={splineGroups} edit={edit} label="spline">
      {(d, set, busy) => (
        <>
          <Toggle label="Has spline data" checked={d.present} disabled={busy} onChange={(present) => set({ ...d, present })} />
          {d.present && (
            <>
              <TextField label="Slack" value={d.slack} disabled={busy} onChange={(slack) => set({ ...d, slack })} />
              <TextField label="Thickness" value={d.thickness} disabled={busy} onChange={(thickness) => set({ ...d, thickness })} />
              {(['X', 'Y', 'Z'] as const).map((axis, index) => (
                <TextField key={axis} label={`Half extent ${axis}`} value={d.half[index]} disabled={busy}
                  onChange={(text) => set({ ...d, half: d.half.map((old, at) => (at === index ? text : old)) as SplineDraft['half'] })} />
              ))}
              <Toggle label="Wind detached end" checked={d.wind} disabled={busy} onChange={(wind) => set({ ...d, wind })} />
            </>
          )}
        </>
      )}
    </GroupEditor>
  );
}
