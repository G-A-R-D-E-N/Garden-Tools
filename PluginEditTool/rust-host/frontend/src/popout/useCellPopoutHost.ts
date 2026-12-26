import { useCallback, useEffect, useRef, useState } from 'react';
import type { CellLightingData, CellPlacedReference } from '../core/backend';
import type { BaseObjectDragPayload } from '../assetBrowser/placement/dragPayload';
import type { Point3 } from '../assetBrowser/placement/placement';
import { openCellPopoutLink, type CellPopoutLink } from './cellPopoutChannel';
import {
  buildCellPopoutUrl, CELL_POPOUT_WINDOW_NAME, isCellPopoutIntent, subscribePopoutWindow, type CellPopoutIntent,
} from './cellPopoutProtocol';
import { currentHostToken } from './popoutHostToken';
import { poppedAfterWindowEvent } from './popoutHostState';
import { newPopoutChannelId, openPopoutWindow } from './popoutWindow';

export type CellPopoutSource = {
  cellKey: string | null;
  loadVersion: number;
  isCurrent: () => boolean;
  references: CellPlacedReference[];
  lighting: CellLightingData | null;
  hiddenTypes: ReadonlySet<string>;
  hiddenRefs: ReadonlySet<string>;
  selectedKey: string | null;
};

export type CellPopoutActions = {
  select: (ref: CellPlacedReference | null) => void;
  hide: (ref: CellPlacedReference) => void;
  unhideAll: () => void;
  toggleMarkers: () => void;
  remove: (ref: CellPlacedReference) => void;
  duplicate: (ref: CellPlacedReference) => void;
  details: (ref: CellPlacedReference) => void;
  move: (ref: CellPlacedReference) => void;
  drop: (payload: BaseObjectDragPayload, point: Point3) => void;
  log: (line: string) => void;
};

const REFERENCE_ACTIONS = { hide: 'hide', delete: 'remove', duplicate: 'duplicate', details: 'details' } as const;

function postSnapshot(link: CellPopoutLink | null, source: CellPopoutSource) {
  link?.post({ kind: 'references', cellKey: source.cellKey, loadVersion: source.loadVersion, references: source.references, lighting: source.lighting });
  link?.post({
    kind: 'sync',
    hiddenTypes: [...source.hiddenTypes],
    hiddenRefs: [...source.hiddenRefs],
    selectedKey: source.selectedKey,
  });
}

function handleIntent(
  value: CellPopoutIntent,
  { source, actions }: { source: CellPopoutSource; actions: CellPopoutActions },
  link: CellPopoutLink | null,
  setPopped: (popped: boolean) => void,
) {
  const byKey = (formKey: string) => source.references.find(r => r.formKey === formKey) ?? null;
  switch (value.kind) {
    case 'hello':
      setPopped(true);
      postSnapshot(link, source);
      return;
    case 'bye':
      setPopped(false);
      return;
    case 'select':
      actions.select(value.formKey ? byKey(value.formKey) : null);
      return;
    case 'hide':
    case 'delete':
    case 'duplicate':
    case 'details': {
      const ref = byKey(value.formKey);
      if (ref) actions[REFERENCE_ACTIONS[value.kind]](ref);
      return;
    }
    case 'unhideAll':
      actions.unhideAll();
      return;
    case 'toggleMarkers':
      actions.toggleMarkers();
      return;
    case 'move':
      actions.move(value.reference);
      return;
    case 'drop':
      if (value.cellKey === source.cellKey && value.loadVersion === source.loadVersion && source.isCurrent())
        actions.drop(value.payload, value.point);
      return;
    case 'log':
      actions.log(value.line);
      return;
  }
}

export function useCellPopoutHost(source: CellPopoutSource, actions: CellPopoutActions) {
  const [popped, setPopped] = useState(false);
  const [channelId] = useState(newPopoutChannelId);
  const latest = useRef({ source, actions });
  const link = useRef<CellPopoutLink | null>(null);
  const { references, lighting, hiddenTypes, hiddenRefs, selectedKey, cellKey, loadVersion } = source;

  useEffect(() => {
    latest.current = { source, actions };
  });

  useEffect(() => {
    const channel = openCellPopoutLink(value => {
      if (isCellPopoutIntent(value)) handleIntent(value, latest.current, link.current, setPopped);
    }, channelId);
    link.current = channel;
    const offWindow = subscribePopoutWindow(event => setPopped(prev => poppedAfterWindowEvent(prev, event)));
    return () => {
      offWindow();
      channel.post({ kind: 'close' });
      channel.close();
      link.current = null;
    };
  }, [channelId]);

  useEffect(() => {
    if (popped) link.current?.post({ kind: 'references', cellKey, loadVersion, references, lighting });
  }, [popped, references, lighting, cellKey, loadVersion]);

  useEffect(() => {
    if (popped) {
      link.current?.post({ kind: 'sync', hiddenTypes: [...hiddenTypes], hiddenRefs: [...hiddenRefs], selectedKey });
    }
  }, [popped, hiddenTypes, hiddenRefs, selectedKey]);

  const dockBack = useCallback(() => {
    link.current?.post({ kind: 'close' });
    setPopped(false);
  }, []);

  const popOut = useCallback(() => {
    openPopoutWindow(buildCellPopoutUrl(window.location, currentHostToken(), channelId), `${CELL_POPOUT_WINDOW_NAME}-${channelId}`);
  }, [channelId]);

  return { popped, popOut, dockBack };
}
