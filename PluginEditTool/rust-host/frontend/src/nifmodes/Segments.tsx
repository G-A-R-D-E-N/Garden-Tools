import { Layers, Play, Save, RotateCcw } from 'lucide-react';
import type { NifHost } from '../core/backend';
import { SegmentFieldset, SegmentHeaderFields, SegmentWarnings, UserDataRow } from './SegmentFields';
import { NOT_GAME_CHECKED, checkDraft } from './segmentsModel';
import { useSegmentDraft } from './useSegmentDraft';
import { useSegmentHost } from './useSegmentHost';
import './Segments.css';

export type { Segment, SegmentTable, SubSegment, UserData } from './segmentsModel';

export default function Segments({ nif, nifPath, appendLog, onDirtyChange }: {
  nif: NifHost | undefined;
  nifPath: string;
  appendLog: (line: string) => void;
  onDirtyChange?: (dirty: boolean) => void;
}) {
  const state = useSegmentDraft(onDirtyChange);
  const { table, draft, startsText, cutTexts, dirty, show, edit, editStarts, editCut } = state;
  const { blocks, busy, message, setMessage, loadBlocks, switchBlock, save } = useSegmentHost(nif, nifPath, appendLog, state);

  const revert = () => {
    if (!table) return;
    show(table);
    setMessage('');
  };

  const { wire, numbersOk, cutsLost, ssfLost, valid } = checkDraft(table, draft, startsText, cutTexts);
  const canSave = valid && dirty && !busy;
  const saveDraft = (saveAs: boolean) => {
    if (draft && wire && canSave) void save(saveAs, draft, wire);
  };

  return (
    <div className="seg-root">
      <div className="seg-head">
        <span className="seg-title"><Layers size={14} /> Armor segments</span>
        <button className="sidebar-action-btn" onClick={loadBlocks} disabled={busy || !nif || !nifPath.trim()}>
          <Play size={13} /> Load segments
        </button>
        {blocks.length > 0 && (
          <label className="seg-cell">
            <span>Block</span>
            <select value={table?.block ?? blocks[0].id} disabled={busy} onChange={e => switchBlock(Number(e.target.value))}>
              {blocks.map(block => <option key={block.id} value={block.id}>{block.id} {block.name}</option>)}
            </select>
          </label>
        )}
      </div>
      <p className="seg-note">{NOT_GAME_CHECKED}</p>

      {draft && (
        <>
          <SegmentHeaderFields draft={draft} busy={busy} edit={edit} />

          {draft.segments.map((segment, index) => <SegmentFieldset key={index} segment={segment} index={index} busy={busy} edit={edit} />)}

          <label className="seg-cell seg-wide">
            <span>Segment starts (comma separated)</span>
            <input type="text" value={startsText} disabled={busy} onChange={e => editStarts(e.target.value)} />
          </label>

          {draft.userData.map((user, index) => (
            <UserDataRow key={index} user={user} index={index} cutText={cutTexts[index] ?? ''} busy={busy} edit={edit} editCut={editCut} />
          ))}

          <SegmentWarnings invalid={!numbersOk || !wire} cutsLost={cutsLost} ssfLost={ssfLost} />
          <div className="seg-actions">
            <button className="sidebar-action-btn" onClick={revert} disabled={!dirty || busy}><RotateCcw size={13} /> Revert</button>
            <button className="sidebar-action-btn" onClick={() => saveDraft(true)} disabled={!canSave}>Save As…</button>
            <button className="papyrus-run segments-save" onClick={() => saveDraft(false)} disabled={!canSave}>
              <Save size={13} /> {busy ? 'Working…' : 'Save segments'}
            </button>
          </div>
        </>
      )}

      {message && <p className={message.startsWith('Saved') ? 'seg-ok' : 'seg-error'}>{message}</p>}
    </div>
  );
}
