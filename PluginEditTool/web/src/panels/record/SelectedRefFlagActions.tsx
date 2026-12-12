import { useState } from 'react';
import { getRecords, type RecordFlagBitsResult, type SearchHit, type VwdFromMeshesResult } from '../../core/backend';
import { errorText } from '../../core/errors';

const PLACED_TYPES = new Set(['REFR', 'ACHR', 'PGRE', 'PMIS', 'PBEA', 'PFLA', 'PHZD']);
const VISIBLE_WHEN_DISTANT_BIT = 15;

type Mode = 'set' | 'clear' | 'meshes';

const placedPicks = (picked: SearchHit[]) => picked.filter(hit => PLACED_TYPES.has(hit.Type));

export default function SelectedRefFlagActions({ picked, disabled, onChanged }: {
  picked: SearchHit[];
  disabled?: boolean;
  onChanged?: (formKeys: string[]) => void | Promise<void>;
}) {
  const [busy, setBusy] = useState(false);
  const [status, setStatus] = useState('');
  const placed = placedPicks(picked);
  if (placed.length === 0) return null;

  const run = async (mode: Mode) => {
    const records = getRecords();
    if (!records) { setStatus('The editor host is not available.'); return; }
    const byPlugin = new Map<string, string[]>();
    for (const hit of placed) byPlugin.set(hit.Plugin, [...(byPlugin.get(hit.Plugin) ?? []), hit.FormKey]);
    setBusy(true);
    setStatus('');
    let changed = 0;
    const touched: string[] = [];
    const problems: string[] = [];
    const skipped = new Map<string, number>();
    const skip = (reason: string, count: number) => { if (count > 0) skipped.set(reason, (skipped.get(reason) ?? 0) + count); };
    for (const [plugin, formKeys] of byPlugin) {
      try {
        if (mode === 'meshes') {
          const reply = JSON.parse(await records.SetVwdFromMeshes(plugin, true, formKeys)) as VwdFromMeshesResult;
          changed += reply.changed;
          skip('already visible when distant', reply.alreadyVisibleWhenDistant);
          skip('base has no distant mesh', reply.baseHasNoDistantMesh);
          skip('in an interior cell', reply.inInteriorCells);
          skip('base type has no Visible when distant flag', reply.baseHasNoVisibleWhenDistantFlag);
          skip('base not resolved', reply.unresolved);
        } else {
          const reply = JSON.parse(await records.SetRecordFlagBits(plugin, formKeys, VISIBLE_WHEN_DISTANT_BIT, mode === 'set')) as RecordFlagBitsResult;
          changed += reply.changed;
          for (const entry of reply.skipped) skip(entry.reason, 1);
        }
        touched.push(...formKeys);
      } catch (e) {
        problems.push(`${plugin}: ${errorText(e)}`);
      }
    }
    setStatus([
      `Visible when distant changed on ${changed} reference(s)${changed > 0 ? '; save the plugin to keep it' : ''}.`,
      ...(skipped.size > 0 ? [`Skipped ${[...skipped.values()].reduce((a, b) => a + b, 0)}: ${[...skipped].map(([reason, count]) => `${count} ${reason}`).join(', ')}.`] : []),
      ...problems,
    ].join(' '));
    try {
      if (changed > 0) await onChanged?.(touched);
    } finally { setBusy(false); }
  };

  const off = disabled || busy;
  return (
    <>
      <button type="button" className="sidebar-action-btn" disabled={off} onClick={() => { void run('set'); }}
              title="Set Visible when distant on the selected placed references">
        Set VWD
      </button>
      <button type="button" className="sidebar-action-btn" disabled={off} onClick={() => { void run('clear'); }}
              title="Clear Visible when distant on the selected placed references">
        Clear VWD
      </button>
      <button type="button" className="sidebar-action-btn" disabled={off} onClick={() => { void run('meshes'); }}
              title="Set Visible when distant on the selected exterior references whose base object has a distant LOD mesh">
        VWD where base has LOD mesh
      </button>
      {status && <span className="conflicts-selected">{status}</span>}
    </>
  );
}
