import { useCallback, useEffect, useLayoutEffect, useRef, useState } from 'react';
import type * as THREE from 'three';
import type { CellHost, CellPlacedReference } from '../../../core/backend';
import type { CellSceneHost } from '../viewport/CellViewport';
import { disposeOverlay } from '../viewport/cellOverlays';
import { errorText } from '../../../core/errors';
import {
  buildRelationLines, parseRelations, relationName,
  type ReferenceRelation, type ReferenceRelations,
} from './referenceRelations';
import RelationList from './RelationList';

export type RelationsAttach = (host: CellSceneHost) => () => void;

function shownRelations(reply: ReferenceRelations | null, selectedKey: string | null): ReferenceRelation[] {
  return reply && reply.formKey === selectedKey ? reply.relations : [];
}

export default function useReferenceRelations({
  cell, selectedKey, revision, interior, references, onSelect, onLoadCell, log,
}: {
  cell: CellHost | null | undefined;
  selectedKey: string | null;
  revision: number;
  interior: boolean;
  references: readonly CellPlacedReference[];
  onSelect: (formKey: string) => void;
  onLoadCell: (cellKey: string, formKey: string) => void;
  log: (line: string) => void;
}) {
  const [reply, setReply] = useState<ReferenceRelations | null>(null);
  const hostRef = useRef<CellSceneHost | null>(null);
  const linesRef = useRef<THREE.LineSegments | null>(null);
  const pendingFocus = useRef<{ formKey: string; requestedWith: readonly CellPlacedReference[] } | null>(null);
  const referencesRef = useRef(references);
  const drawRef = useRef<() => void>(() => {});

  useEffect(() => {
    if (!cell?.GetReferenceRelations || !selectedKey) return;
    let live = true;
    cell.GetReferenceRelations(selectedKey)
      .then(raw => { if (live) setReply(parseRelations(raw)); })
      .catch(e => {
        if (!live) return;
        setReply(null);
        log('✗ reference relations: ' + errorText(e));
      });
    return () => { live = false; };
  }, [cell, selectedKey, revision]);

  useEffect(() => {
    const pending = pendingFocus.current;
    if (pending && selectedKey !== null && selectedKey !== pending.formKey) pendingFocus.current = null;
  }, [selectedKey]);

  useLayoutEffect(() => {
    referencesRef.current = references;
    drawRef.current = () => {
      disposeOverlay(linesRef.current);
      linesRef.current = null;
      const host = hostRef.current;
      if (!host || !reply || reply.formKey !== selectedKey) return;
      const inScene = new Set(referencesRef.current.map(r => r.formKey));
      linesRef.current = buildRelationLines(reply, interior, host.worldCenter, key => inScene.has(key));
      if (linesRef.current) host.scene.add(linesRef.current);
    };
  });
  useEffect(() => { drawRef.current(); }, [reply, selectedKey, interior, references]);

  const attach = useCallback<RelationsAttach>(host => {
    hostRef.current = host;
    drawRef.current();
    const pending = pendingFocus.current;
    if (pending && pending.requestedWith !== referencesRef.current) {
      pendingFocus.current = null;
      if (referencesRef.current.some(r => r.formKey === pending.formKey)) host.focus?.(pending.formKey);
    }
    return () => {
      disposeOverlay(linesRef.current);
      linesRef.current = null;
      if (hostRef.current === host) hostRef.current = null;
    };
  }, []);

  const goTo = (relation: ReferenceRelation) => {
    if (references.some(r => r.formKey === relation.formKey)) {
      pendingFocus.current = null;
      onSelect(relation.formKey);
      hostRef.current?.focus?.(relation.formKey);
      return;
    }
    if (!relation.cell) {
      log(`✗ ${relationName(relation)} is not in a cell that can be loaded.`);
      return;
    }
    pendingFocus.current = { formKey: relation.formKey, requestedWith: references };
    onLoadCell(relation.cell, relation.formKey);
  };

  const shown = shownRelations(reply, selectedKey);
  const element = shown.length > 0 ? <RelationList relations={shown} onGoTo={goTo} /> : null;

  return { attach, element, relations: shown };
}
