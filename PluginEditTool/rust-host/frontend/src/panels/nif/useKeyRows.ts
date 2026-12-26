import { useLayoutEffect, useRef, useState, type RefObject } from 'react';
import type { NifHost } from '../../core/backend';
import {
  blankKey, channelsFor, isBlankKeys, keyCount, keyValueLabels, prefillRows, readKeys, resizeKeys, writeKeys,
  type KeyChannelInfo, type KeyChannelRead, type KeyRow, type parseKeys,
} from './keyToolsClient';

const message = (e: unknown) => (e instanceof Error ? e.message : String(e));

type Loaded = { block: number; channels: KeyChannelRead[] } | null;

function prefillFrom(loaded: Loaded, block: number, info: KeyChannelInfo | undefined) {
  const read = loaded?.block === block ? loaded.channels.find(c => c.channel === info?.id) : undefined;
  const rows = info && read ? prefillRows(read, info) : null;
  return read && rows ? { interpolation: read.interpolation, rows } : null;
}

function withCell(rows: KeyRow[], row: number, cell: number | 'time', value: string) {
  return rows.map((entry, at) => {
    if (at !== row) return entry;
    return cell === 'time'
      ? { ...entry, time: value }
      : { ...entry, value: entry.value.map((old, i) => (i === cell ? value : old)) };
  });
}

export function useKeyRows({ nif, nifPath, blocks, appendLog, setError }: {
  nif: NifHost;
  nifPath: string;
  blocks: { id: number; type: string; name: string }[];
  appendLog: (line: string) => void;
  setError: (error: string) => void;
}) {
  const [block, setBlock] = useState(-1);
  const [channelId, setChannelId] = useState('');
  const [interpolation, setInterpolation] = useState(1);
  const [rows, setRows] = useState<KeyRow[]>([]);
  const target = useRef({ block: -1, channel: '' });
  const loaded = useRef<{ block: number; channels: KeyChannelRead[] } | null>(null);
  const shownRows = useRef<KeyRow[]>([]);

  useLayoutEffect(() => { shownRows.current = rows; }, [rows]);

  const picked = blocks.find(b => b.id === block);
  const channels = picked ? channelsFor(picked.type) : [];
  const channel = channels.find(c => c.id === channelId);
  const labels = channel ? keyValueLabels(channel, interpolation) : [];

  const reshape = (next: typeof channel, kind: number) => {
    if (!next) { setRows([]); return; }
    const count = keyCount(kind, next.components, next.quaternion);
    setRows(current => (current.length === 0 ? [blankKey(count)] : resizeKeys(current, count)));
  };

  const prefill = (info: KeyChannelInfo | undefined, replace: boolean) => {
    const filled = prefillFrom(loaded.current, target.current.block, info);
    if (!filled) return false;
    if (replace || isBlankKeys(shownRows.current)) {
      setInterpolation(filled.interpolation);
      setRows(filled.rows);
    }
    return true;
  };

  const loadKeys = (id: number, choices: KeyChannelInfo[]) => {
    readKeys(nif, nifPath, id).then(read => {
      if (target.current.block !== id) return;
      if (read.error) { appendLog(`✗ key read failed -- ${read.error}`); return; }
      loaded.current = { block: id, channels: read.channels };
      prefill(choices.find(c => c.id === target.current.channel), false);
    }).catch((e: unknown) => {
      if (target.current.block === id) appendLog(`✗ key read failed -- ${message(e)}`);
    });
  };

  const pickBlock  = (id: number) => {
    setBlock(id);
    setError('');
    const choices = channelsFor(blocks.find(b => b.id === id)?.type ?? '');
    const first = choices[0];
    setChannelId(first?.id ?? '');
    setRows([]);
    reshape(first, interpolation);
    target.current = { block: id, channel: first?.id ?? '' };
    loaded.current = null;
    if (first) loadKeys(id, choices);
  };

  const pickChannel = (id: string) => {
    setChannelId(id);
    target.current = { block, channel: id };
    const next = channels.find(c => c.id === id);
    if (prefill(next, true)) return;
    if (loaded.current?.block === block) setRows([]);
    reshape(next, interpolation);
  };

  const pickInterpolation = (kind: number) => {
    setInterpolation(kind);
    reshape(channel, kind);
  };

  const setCell = (row: number, cell: number | 'time', value: string) => setRows(current => withCell(current, row, cell, value));

  return {
    block, channelId, interpolation, rows, setRows, picked, channels, channel, labels, loaded, loadKeys,
    pickBlock, pickChannel, pickInterpolation, setCell,
  };
}

export async function applyKeys({ nif, nifPath, block, channel, channels, interpolation, keys, expectedSource, loaded, loadKeys, appendLog, onSaved, setBusy, setError }: {
  nif: NifHost;
  nifPath: string;
  block: number;
  channel: KeyChannelInfo;
  channels: KeyChannelInfo[];
  interpolation: number;
  keys: NonNullable<ReturnType<typeof parseKeys>>;
  expectedSource: string;
  loaded: RefObject<Loaded>;
  loadKeys: (id: number, choices: KeyChannelInfo[]) => void;
  appendLog: (line: string) => void;
  onSaved: (result: string) => void;
  setBusy: (busy: boolean) => void;
  setError: (error: string) => void;
}) {
  setBusy(true);
  setError('');
  try {
    const report = await writeKeys(nif, nifPath, block, channel.id, interpolation, keys, expectedSource);
    if (!report.ok) {
      setError(report.refusal);
      appendLog(`✗ set keys refused -- ${report.refusal}`);
      return;
    }
    loaded.current = { block, channels: [] };
    loadKeys(block, channels);
    appendLog(`✓ ${report.channel}: wrote ${report.keys} key${report.keys === 1 ? '' : 's'} to block ${block}`);
    onSaved(report.saved);
  } catch (e) {
    setError(message(e));
    appendLog(`✗ set keys failed -- ${message(e)}`);
  } finally {
    setBusy(false);
  }
}
