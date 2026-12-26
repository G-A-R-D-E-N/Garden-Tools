import { unsupportedPlacedEdit } from '../../../core/unportedMethods';
import { useEffect, useRef, useState } from 'react';
import type { CellPairedEdit } from '../../../core/backend';
import {
  ENABLE_PARENT_BITS, TELEPORT_BITS, enableParentChange, linkedRefsChange, linkedRefsComplete,
  pairedDoorChange, parseVector, teleportChange, type LinkDraft, type NamedBit, type PairedTeleport, type TeleportLanding,
} from '../../../util/referenceFieldEdits';
import { flagIsSet, withFlag } from '../../../util/referenceEdits';
import { withDetailsToken, type ReferenceDetails } from './referenceDetails';
import type { ReferenceEditProps } from './referenceEditTypes';
import LinkField from './LinkField';
import { loadReferenceDetails } from './useReferenceData';

const PLACED = 'REFR,ACHR';
const VEC_LABELS = ['X', 'Y', 'Z'];

export function BitBoxes({ bits, value, disabled, onChange }: {
  bits: NamedBit[];
  value: number;
  disabled: boolean;
  onChange: (value: number) => void;
}) {
  return (
    <>
      {bits.map(({ bit, name }) => (
        <label key={bit} className="ref-flag-option">
          <input
            type="checkbox"
            checked={flagIsSet(value, bit)}
            disabled={disabled}
            onChange={(e) => onChange(withFlag(value, bit, e.currentTarget.checked))}
          />
          <span>{name}</span>
        </label>
      ))}
    </>
  );
}

function VectorFields({ label, texts, disabled, onChange }: {
  label: string;
  texts: string[];
  disabled: boolean;
  onChange: (texts: string[]) => void;
}) {
  return (
    <div className="ref-edit-field">
      <span>{label}</span>
      <span className="ref-vec">
        {texts.map((text, index) => (
          <input
            key={VEC_LABELS[index]}
            type="text"
            aria-label={`${label} ${VEC_LABELS[index]}`}
            value={text}
            disabled={disabled}
            spellCheck={false}
            onChange={(e) => onChange(texts.map((old, at) => (at === index ? e.currentTarget.value : old)))}
          />
        ))}
      </span>
    </div>
  );
}

export function ReferenceEnableParentEditor({ enableParent, edit }: {
  enableParent: ReferenceDetails['enableParent'];
  edit: ReferenceEditProps;
}) {
  const stored = { parent: enableParent?.reference?.formKey ?? null, flags: enableParent?.flags ?? 0 };
  const [parent, setParent] = useState(stored.parent);
  const [flags, setFlags] = useState(stored.flags);
  const [busy, setBusy] = useState(false);
  const change = enableParentChange(stored, { parent, flags });

  const apply = async () => {
    if (change === undefined || busy) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit({ enableParent: change }))) {
        setParent(stored.parent);
        setFlags(stored.flags);
      }
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      <LinkField label="Parent" value={parent} title="Enable parent" refTypes={PLACED} disabled={busy} onChange={setParent} />
      <BitBoxes bits={ENABLE_PARENT_BITS} value={flags} disabled={busy || parent === null} onChange={setFlags} />
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={change === undefined || busy} onClick={() => void apply()}>Apply enable parent</button>
      </div>
    </div>
  );
}

export function ReferenceLinkedRefsEditor({ links, edit }: {
  links: ReferenceDetails['linkedReferences'];
  edit: ReferenceEditProps;
}) {
  const stored: LinkDraft[] = links.map(link => ({ keyword: link.keyword?.formKey ?? null, reference: link.reference?.formKey ?? null }));
  const [draft, setDraft] = useState<LinkDraft[]>(stored);
  const [busy, setBusy] = useState(false);
  const change = linkedRefsChange(stored, draft);
  const patch = (index: number, next: Partial<LinkDraft>) =>
    setDraft(draft.map((link, at) => (at === index ? { ...link, ...next } : link)));

  const apply = async () => {
    if (change === undefined || busy) return;
    setBusy(true);
    try {
      if (!(await edit.onEdit({ linkedReferences: change }))) setDraft(stored);
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="ref-edit">
      {draft.map((link, index) => (
        <div key={index} className="ref-link-row">
          <LinkField label="Keyword" value={link.keyword} title="Link keyword" refTypes="KYWD" disabled={busy} onChange={(keyword) => patch(index, { keyword })} />
          <LinkField label="Reference" value={link.reference} title="Linked reference" refTypes={PLACED} disabled={busy} required onChange={(reference) => patch(index, { reference })} />
          <div className="ref-actions">
            <button className="papyrus-copy" disabled={busy} onClick={() => setDraft(draft.filter((_, at) => at !== index))}>
              {`Remove link ${index + 1}`}
            </button>
          </div>
        </div>
      ))}
      {!linkedRefsComplete(draft) && <div className="ref-error">Every link needs a linked reference.</div>}
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={busy} onClick={() => setDraft([...draft, { keyword: null, reference: null }])}>Add link</button>
        <button className="papyrus-copy" disabled={change === undefined || busy} onClick={() => void apply()}>Apply linked references</button>
      </div>
    </div>
  );
}

type Teleport = NonNullable<ReferenceDetails['teleport']>;
type PairState = { door: string; paired: PairedTeleport | null; failed: boolean; token?: string } | null;
type Vec = { x: number; y: number; z: number };

const ZERO: Vec = { x: 0, y: 0, z: 0 };
const vecTexts = (v: Vec) => [String(v.x), String(v.y), String(v.z)];
const vecNumbers = (v: Vec) => [v.x, v.y, v.z];

function useTeleportDraft(teleport: Teleport | null) {
  const startPosition = teleport?.position ?? ZERO;
  const startRotation = teleport?.rotation ?? ZERO;
  const stored = {
    door: teleport?.door?.formKey ?? '',
    position: vecNumbers(startPosition),
    rotation: vecNumbers(startRotation),
    flags: teleport?.flags ?? 0,
    interior: teleport?.transitionInterior?.formKey ?? null,
  };
  const [door, setDoor] = useState(stored.door);
  const [position, setPosition] = useState(vecTexts(startPosition));
  const [rotation, setRotation] = useState(vecTexts(startRotation));
  const [flags, setFlags] = useState(stored.flags);
  const [interior, setInterior] = useState(stored.interior);
  const placementTypedRef = useRef(false);

  const reset = () => {
    setDoor(stored.door);
    setPosition(vecTexts(startPosition));
    setRotation(vecTexts(startRotation));
    placementTypedRef.current = false;
    setFlags(stored.flags);
    setInterior(stored.interior);
  };

  return {
    stored, door, setDoor, position, setPosition, rotation, setRotation, flags, setFlags, interior, setInterior,
    placementTypedRef, reset,
  };
}

function usePairedDoor(formKey: string, teleport: Teleport | null, landing: TeleportLanding | undefined,
  draft: ReturnType<typeof useTeleportDraft>) {
  const { stored, door, setPosition, setRotation, placementTypedRef } = draft;
  const [pair, setPair] = useState<PairState>(null);
  const doorChanged = door !== '' && door !== stored.door;
  useEffect(() => {
    if (!doorChanged) return undefined;
    let cancelled = false;
    void loadReferenceDetails(door).then((details) => {
      if (cancelled) return;
      const tele = details?.teleport;
      const at = details?.transform;
      if (teleport === null && !placementTypedRef.current && at?.position) {
        setPosition(vecTexts(at.position));
        setRotation(vecTexts(at.rotation ?? ZERO));
      }
      setPair({
        door,
        paired: tele ? { door: tele.door?.formKey ?? null, position: vecNumbers(tele.position), rotation: vecNumbers(tele.rotation) } : null,
        failed: !details,
        token: details?.detailsToken,
      });
    }, () => { if (!cancelled) setPair({ door, paired: null, failed: true }); });
    return () => { cancelled = true; };
  }, [door, doorChanged, teleport, placementTypedRef, setPosition, setRotation]);

  const ready = doorChanged && pair?.door === door;
  const failed = ready && pair.failed;
  const paired = ready && !pair.failed ? pair.paired : undefined;
  const change = paired === undefined ? undefined : pairedDoorChange(formKey, paired, landing);
  return { doorChanged, ready, failed, paired, change, token: ready ? pair.token : undefined };
}

type PairedDoor = ReturnType<typeof usePairedDoor>;

function useTeleportActions({ formKey, teleport, edit, draft, change, pair, pairBack, pairPending }: {
  formKey: string;
  teleport: Teleport | null;
  edit: ReferenceEditProps;
  draft: ReturnType<typeof useTeleportDraft>;
  change: ReturnType<typeof teleportChange> | undefined;
  pair: PairedDoor;
  pairBack: boolean;
  pairPending: boolean;
}) {
  const { stored, door, reset } = draft;
  const [busy, setBusy] = useState(false);
  const [removeError, setRemoveError] = useState<string | null>(null);

  const apply = async () => {
    if (change === undefined || busy || pairPending) return;
    setBusy(true);
    try {
      const also: CellPairedEdit[] = pairBack && pair.change
        ? [{ formKey: door, changes: withDetailsToken({ teleport: pair.change }, pair.token) }] : [];
      if (!(await edit.onEdit({ teleport: change }, also))) reset();
    } finally {
      setBusy(false);
    }
  };

  const remove = async () => {
    if (!teleport || busy) return;
    setBusy(true);
    try {
      const also: CellPairedEdit[] = [];
      if (pairBack && stored.door !== '') {
        const other = await loadReferenceDetails(stored.door).catch(() => null);
        if (!other) {
          setRemoveError('The other door\'s teleport data could not be read, so nothing was removed. Untick the option to remove only this door\'s teleport.');
          return;
        }
        if (other.teleport?.door?.formKey === formKey) {
          also.push({ formKey: stored.door, changes: withDetailsToken({ teleport: null }, other.detailsToken) });
        }
      }
      setRemoveError(null);
      await edit.onEdit({ teleport: null }, also);
    } finally {
      setBusy(false);
    }
  };

  return { busy, removeError, setRemoveError, apply, remove };
}

function TeleportPairNotes({ pair, linked, busy, pairBack, onPairBack, removeError }: {
  pair: PairedDoor;
  linked: boolean;
  busy: boolean;
  pairBack: boolean;
  onPairBack: (checked: boolean) => void;
  removeError: string | null;
}) {
  return (
    <>
      {(pair.doorChanged || linked) && (
        <label className="ref-flag-option">
          <input type="checkbox" checked={pairBack} disabled={busy || (pair.doorChanged && pair.change === undefined && !pair.failed)} onChange={(e) => onPairBack(e.currentTarget.checked)} />
          <span>{pair.doorChanged ? 'Point the new door back at this door' : 'Remove the other door\'s link too'}</span>
        </label>
      )}
      {removeError && <div className="ref-error">{removeError}</div>}
      {pair.failed && pairBack && <div className="ref-error">The new door's teleport data could not be read, so it cannot be pointed back. Untick the option to apply without it.</div>}
      {pair.paired === null && (pair.change
        ? <div className="ref-muted">The new door has no teleport data yet, so it gets one that lands at this door.</div>
        : <div className="ref-muted">The new door has no teleport data, so it cannot be updated.</div>)}
    </>
  );
}

export function ReferenceTeleportEditor({ formKey, teleport, landing, edit }: {
  formKey: string;
  teleport: Teleport | null;
  landing?: TeleportLanding;
  edit: ReferenceEditProps;
}) {
  const draft = useTeleportDraft(teleport);
  const { stored, door, setDoor, position, setPosition, rotation, setRotation, flags, setFlags, interior, setInterior, placementTypedRef } = draft;
  const [pairBack, setPairBack] = useState(true);
  const pair = usePairedDoor(formKey, teleport, landing, draft);

  const pos = parseVector(position);
  const rot = parseVector(rotation);
  const change = pos && rot && door !== ''
    ? teleportChange(stored, { door, position: pos, rotation: rot, flags, interior })
    : undefined;
  const pairPending = pair.doorChanged && pairBack && (!pair.ready || pair.failed);
  const { busy, removeError, setRemoveError, apply, remove } =
    useTeleportActions({ formKey, teleport, edit, draft, change, pair, pairBack, pairPending });

  return (
    <div className="ref-edit">
      {!teleport && <div className="ref-muted">This door has no teleport. Pick a door to link it to.</div>}
      <LinkField label="Door" value={door === '' ? null : door} title="Teleport door" refTypes="REFR" disabled={busy} required onChange={(next) => setDoor(next ?? stored.door)} />
      <VectorFields label="Position" texts={position} disabled={busy} onChange={(next) => { placementTypedRef.current = true; setPosition(next); }} />
      <VectorFields label="Rotation" texts={rotation} disabled={busy} onChange={(next) => { placementTypedRef.current = true; setRotation(next); }} />
      {(pos === null || rot === null) && <div className="ref-error">Position and rotation must be numbers.</div>}
      <BitBoxes bits={TELEPORT_BITS} value={flags} disabled={busy} onChange={setFlags} />
      <LinkField label="Interior" value={interior} title="Transition interior" refTypes="CELL" disabled={busy} onChange={setInterior} />
      <TeleportPairNotes
        pair={pair}
        linked={teleport !== null && stored.door !== ''}
        busy={busy}
        pairBack={pairBack}
        onPairBack={(checked) => { setPairBack(checked); setRemoveError(null); }}
        removeError={removeError}
      />
      <div className="ref-actions">
        <button className="papyrus-copy" disabled={change === undefined || busy || pairPending || !!unsupportedPlacedEdit({ teleport: change })} onClick={() => void apply()}>{teleport ? 'Apply teleport' : 'Add teleport'}</button>
        {teleport && <button className="papyrus-copy" disabled={busy || !!unsupportedPlacedEdit({ teleport: null })} onClick={() => void remove()}>Remove teleport</button>}
      </div>
    </div>
  );
}
