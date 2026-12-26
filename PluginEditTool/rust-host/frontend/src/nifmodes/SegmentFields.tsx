import type { Segment, SegmentTable, UserData } from './segmentsModel';

function NumberCell({ label, value, disabled, onChange }: { label: string; value: number; disabled: boolean; onChange: (next: number) => void }) {
  return (
    <label className="seg-cell">
      <span>{label}</span>
      <input type="number" min={0} step={1} disabled={disabled} value={Number.isNaN(value) ? '' : value}
             onChange={e => onChange(e.target.value === '' ? NaN : Number(e.target.value))} />
    </label>
  );
}

type Edit = (change: (next: SegmentTable) => void) => void;

export function SegmentHeaderFields({ draft, busy, edit }: { draft: SegmentTable; busy: boolean; edit: Edit }) {
  return (
    <>
      <div className="seg-row">
        <NumberCell label="Primitives" value={draft.primitives} disabled={busy} onChange={n => edit(next => { next.primitives = n; })} />
        <NumberCell label="Total segments" value={draft.totalSegments} disabled={busy} onChange={n => edit(next => { next.totalSegments = n; })} />
        <label className="seg-cell seg-wide">
          <span>SSF file</span>
          <input type="text" value={draft.ssfFile} disabled={busy} onChange={e => edit(next => { next.ssfFile = e.target.value; })} />
        </label>
      </div>
      {draft.sidecar && (
        <p className="seg-note">
          Sidecar {draft.sidecar.found ? 'found' : 'missing'}{draft.sidecar.found && draft.sidecar.listed ? ', lists this shape' : ''}: {draft.sidecar.path}
        </p>
      )}
      {draft.sidecar?.error && <p className="seg-error">Sidecar could not be read: {draft.sidecar.error}</p>}
    </>
  );
}

export function SegmentFieldset({ segment, index, busy, edit }: { segment: Segment; index: number; busy: boolean; edit: Edit }) {
  return (
    <fieldset className="seg-segment">
      <legend>Segment {index}</legend>
      <div className="seg-row">
        <NumberCell label="Start index" value={segment.startIndex} disabled={busy}
                    onChange={n => edit(next => { next.segments[index].startIndex = n; })} />
        <NumberCell label="Primitives" value={segment.primitives} disabled={busy}
                    onChange={n => edit(next => { next.segments[index].primitives = n; })} />
        <NumberCell label="Parent array index" value={segment.parentArrayIndex} disabled={busy}
                    onChange={n => edit(next => { next.segments[index].parentArrayIndex = n; })} />
      </div>
      <table className="seg-sub">
        <thead><tr><th>Sub-segment</th><th>Start</th><th>Primitives</th><th>Parent array</th><th>Unused</th></tr></thead>
        <tbody>
          {segment.subSegments.map((sub, subIndex) => (
            <tr key={subIndex}>
              <td>{subIndex}</td>
              <td><NumberCell label="Start index" value={sub.startIndex} disabled={busy} onChange={n => edit(next => { next.segments[index].subSegments[subIndex].startIndex = n; })} /></td>
              <td><NumberCell label="Primitives" value={sub.primitives} disabled={busy} onChange={n => edit(next => { next.segments[index].subSegments[subIndex].primitives = n; })} /></td>
              <td><NumberCell label="Parent array index" value={sub.parentArrayIndex} disabled={busy} onChange={n => edit(next => { next.segments[index].subSegments[subIndex].parentArrayIndex = n; })} /></td>
              <td><NumberCell label="Unused" value={sub.unused} disabled={busy} onChange={n => edit(next => { next.segments[index].subSegments[subIndex].unused = n; })} /></td>
            </tr>
          ))}
        </tbody>
      </table>
    </fieldset>
  );
}

export function UserDataRow({ user, index, cutText, busy, edit, editCut }: {
  user: UserData;
  index: number;
  cutText: string;
  busy: boolean;
  edit: Edit;
  editCut: (index: number, text: string) => void;
}) {
  return (
    <div className="seg-row">
      <NumberCell label="User index" value={user.userIndex} disabled={busy} onChange={n => edit(next => { next.userData[index].userIndex = n; })} />
      <NumberCell label="Bone ID" value={user.boneId} disabled={busy} onChange={n => edit(next => { next.userData[index].boneId = n; })} />
      <label className="seg-cell seg-wide">
        <span>Cut offsets (comma separated)</span>
        <input type="text" value={cutText} disabled={busy} onChange={e => editCut(index, e.target.value)} />
      </label>
    </div>
  );
}

export function SegmentWarnings({ invalid, cutsLost, ssfLost }: { invalid: boolean; cutsLost: boolean; ssfLost: boolean }) {
  return (
    <>
      {invalid ? (
        <p className="seg-error">Every number must be a whole number from 0 to 4294967295, and every cut offset a finite number.</p>
      ) : null}
      {cutsLost ? (
        <p className="seg-error">A cut offset in this NIF is not a finite number, so saving would drop it and change the list length. Save is disabled.</p>
      ) : null}
      {ssfLost ? (
        <p className="seg-error">The SSF file path of this table was not read, so saving would clear it. Enter it in SSF file to enable Save.</p>
      ) : null}
    </>
  );
}
