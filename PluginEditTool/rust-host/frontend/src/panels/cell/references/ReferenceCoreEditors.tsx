import { useState } from 'react';
import { unsupportedPlacedEdit } from '../../../core/unportedMethods';
import type { CellEditChanges } from '../../../core/backend';
import { PatchChooserHint } from '../patch/CellPatchPicker';
import type { ReferenceDetails, ReferenceFlags } from './referenceDetails';
import { primitiveTypeName } from '../viewport/cellPrimitive';
import {
  flagCheckboxes, flagsChangeAllowed, formatRawFlags, parseRawFlags, withFlag, type FlagOption, LOCK_LEVELS,
  lockChange, lockDraftOf, lockLevelLabel, parseByte, type LockDraft, ownershipChange, parseFactionRank,
  type OwnershipState, parseFiniteNumber, primitiveChange,
} from '../../../util/referenceEdits';
import RecordPicker from '../../record/RecordPicker';
import type { ReferenceEditProps } from './referenceEditTypes';

function Row({ label, children }: { label: string; children: React.ReactNode }) {
  return (
    <div className="cell-selected-row ref-row">
      <span>{label}</span>
      <strong>{children}</strong>
    </div>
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

function markerDefaultsOf(markers?: ReferenceMarkers): { openByDefault: boolean; ignoredBySandbox: boolean } {
  return {
    openByDefault: markers?.openByDefault ?? false,
    ignoredBySandbox: markers?.ignoredBySandbox ?? false,
  };
}

function flagChangesOf(
  stored: number, draft: number, markers: ReferenceMarkers | undefined, openByDefault: boolean, ignoredBySandbox: boolean,
): CellEditChanges {
  const changes: CellEditChanges = {};
  if (draft !== stored) Object.assign(changes, { flags: draft, flagsFrom: stored });
  if (markers && openByDefault !== markers.openByDefault) changes.openByDefault = openByDefault;
  if (markers && ignoredBySandbox !== markers.ignoredBySandbox) changes.ignoredBySandbox = ignoredBySandbox;
  return changes;
}

function FlagsForm({ stored, options, markers, onEdit }: {
  stored: number;
  options: FlagOption[];
  markers?: ReferenceMarkers;
  onEdit: (changes: CellEditChanges) => Promise<boolean>;
}) {
  const markerDefaults = markerDefaultsOf(markers);
  const [draft, setDraft] = useState(stored);
  const [rawText, setRawText] = useState(formatRawFlags(stored));
  const [openByDefault, setOpenByDefault] = useState(markerDefaults.openByDefault);
  const [ignoredBySandbox, setIgnoredBySandbox] = useState(markerDefaults.ignoredBySandbox);
  const [busy, setBusy] = useState(false);

  const markersLocked = busy || !!unsupportedPlacedEdit({ openByDefault: true });
  const textValid = parseRawFlags(rawText) !== null;
  const flagsChanged = draft !== stored;
  const changes = flagChangesOf(stored, draft, markers, openByDefault, ignoredBySandbox);
  const changed = Object.keys(changes).length > 0;
  const allowed = !flagsChanged || flagsChangeAllowed(stored, draft, options);
  const canApply = textValid && changed && allowed && !busy;

  const update = (next: number) => {
    setDraft(next);
    setRawText(formatRawFlags(next));
  };

  const reset = () => {
    update(stored);
    setOpenByDefault(markerDefaults.openByDefault);
    setIgnoredBySandbox(markerDefaults.ignoredBySandbox);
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
                disabled={markersLocked}
                onChange={(e) => setOpenByDefault(e.currentTarget.checked)}
              />
              <span>Open by default</span>
            </label>
            <label className="ref-flag-option">
              <input
                type="checkbox"
                checked={ignoredBySandbox}
                disabled={markersLocked}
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

function ownershipSnapshot(ownership: ReferenceDetails['ownership'], factionRank: number | null) {
  const owner = ownership?.owner?.formKey ?? null;
  const signature = ownership?.owner?.signature ?? null;
  const noCrime = ownership?.noCrime ?? false;
  const rankText = factionRank === null ? '' : String(factionRank);
  const stored: OwnershipState = { owner, noCrime, rank: factionRank };
  return { owner, signature, noCrime, rankText, stored };
}

function ownershipEditState(
  stored: OwnershipState, owner: string | null, ownerSignature: string | null, noCrime: boolean, rankText: string,
) {
  const isFaction = owner !== null && ownerSignature === 'FACT';
  const rank = parseFactionRank(rankText);
  const rankInvalid = rank === undefined || (rank !== null && !isFaction);
  const draftRank = isFaction && typeof rank === 'number' ? rank : null;
  const change = ownershipChange(stored, { owner, noCrime, rank: draftRank });
  return { isFaction, rank, rankInvalid, change };
}

export function ReferenceOwnershipEditor({ ownership, factionRank, edit }: {
  ownership: ReferenceDetails['ownership'];
  factionRank: number | null;
  edit: ReferenceEditProps;
}) {
  const snapshot = ownershipSnapshot(ownership, factionRank);
  const [owner, setOwner] = useState<string | null>(snapshot.owner);
  const [ownerSignature, setOwnerSignature] = useState<string | null>(snapshot.signature);
  const [noCrime, setNoCrime] = useState(snapshot.noCrime);
  const [rankText, setRankText] = useState(snapshot.rankText);
  const [picking, setPicking] = useState<OwnerSignature | null>(null);
  const [busy, setBusy] = useState(false);

  const { isFaction, rank, rankInvalid, change } = ownershipEditState(
    snapshot.stored, owner, ownerSignature, noCrime, rankText,
  );
  const canApply = change !== undefined && !rankInvalid && !busy;

  const reset = () => {
    setOwner(snapshot.owner);
    setOwnerSignature(snapshot.signature);
    setNoCrime(snapshot.noCrime);
    setRankText(snapshot.rankText);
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
