import { useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import { describeMapperEdit, editMapper, type HkxMapperEditReply } from './hkxMapperClient';
import { describeMapperRow, readMappers } from './hkxMappers';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

interface Props {
  host?: HkxHost;
  path: string;
  sourceSha: string;
  mapperCount: number;
  disabled: boolean;
  onNotice: (text: string) => void;
  onError: (text: string) => void;
}

function parseEdits(text: string): { edits: unknown[] } | { problem: string } {
  let edits: unknown;
  try {
    edits = JSON.parse(text);
  } catch {
    return { problem: 'the edits are not valid JSON' };
  }
  return Array.isArray(edits) && edits.length > 0 ? { edits } : { problem: 'the edits must be a non-empty JSON list' };
}

export default function HkxMapperEditor({ host, path, sourceSha, mapperCount, disabled, onNotice, onError }: Props) {
  const [mapper, setMapper] = useState(0);
  const [text, setText] = useState('[{"kind": "build_rows"}]');
  const [out, setOut] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [result, setResult] = useState<HkxMapperEditReply | null>(null);
  const [working, setWorking] = useState(false);
  const [sha, setSha] = useState(sourceSha);

  const [seen, setSeen] = useState({ path, sourceSha });
  if (seen.path !== path || seen.sourceSha !== sourceSha) {
    setSeen({ path, sourceSha });
    setSha(sourceSha);
    setResult(null);
  }

  const run = async (save: boolean) => {
    if (!host) return;
    const parsed = parseEdits(text);
    if ('problem' in parsed) {
      onError(parsed.problem);
      return;
    }
    if (save && !out.trim()) {
      onError('choose an output path to save');
      return;
    }
    setWorking(true);
    onError('');
    try {
      const reply = await editMapper(host, path, mapper, parsed.edits, save ? out.trim() : '', overwrite, sha, 2000);
      setResult(reply);
      onNotice(describeMapperEdit(reply));
      if (save && reply.saved) {
        const fresh = await readMappers(host, path, false, 1).catch(() => null);
        if (fresh?.source_sha256) setSha(fresh.source_sha256);
      }
    } catch (e) {
      setResult(null);
      onNotice('');
      onError(messageOf(e));
    } finally {
      setWorking(false);
    }
  };

  const shown = result?.mappers[result.mapper];
  const off = disabled || working;
  return (
    <div className="hkx-tool-body">
      <div className="hkx-tool-note">
        Edit the mapper. Kinds: build_rows, set_row_bones, set_row_transform, set_row_pose, insert_row,
        insert_row_with_transform, remove_row, recompute_row, set_chain_bones, set_chain_transforms,
        set_mapping_type, set_keep_unmapped_local. Chain rows are edited in place only.
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Mapper edits JSON</span>
        <textarea rows={5} value={text} disabled={off} aria-label="Mapper edits"
                  onChange={e => setText(e.target.value)} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Mapper position</span>
        <input type="number" min={0} max={Math.max(0, mapperCount - 1)} value={mapper}
               disabled={off} aria-label="Mapper position"
               onChange={e => setMapper(Math.max(0, Math.trunc(Number(e.target.value) || 0)))} />
      </div>
      <div className="hkx-field">
        <span className="hkx-field-label">Output HKX path</span>
        <input value={out} disabled={off} aria-label="Mapper output path"
               placeholder="Output .hkx path" onChange={e => setOut(e.target.value)} />
      </div>
      <label className="hkx-check">
        <input type="checkbox" checked={overwrite} disabled={off}
               onChange={e => setOverwrite(e.target.checked)} />
        overwrite an existing file (the source included)
      </label>
      <div className="hkx-action-row">
        <button className="sidebar-action-btn" disabled={off || !host} onClick={() => void run(false)}>
          Preview edits
        </button>
        <button className="sidebar-action-btn" disabled={off || !host || !out.trim()}
                onClick={() => void run(true)}>
          Save mapper as
        </button>
      </div>
      {shown ? (
        <ul className="hkx-list" role="list" aria-label="Mapper edit result">
          {shown.rows.map((row, at) => <li key={`${at}:${row.bone_a}:${row.bone_b}`}>{describeMapperRow(row)}</li>)}
        </ul>
      ) : null}
    </div>
  );
}
