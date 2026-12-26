import { useMemo, useRef } from 'react';
import type { HkxHost } from '../../../core/backend';
import { behaviorToBlueprint } from './behaviorAuthoringClient';
import { bindingOwnerOf, generatorRootOf, ownerOf, pickedGeneratorOf } from './behaviorEditorModel';
import { generatorToBlueprint } from './behaviorGeneratorCanvas';
import { BindingsSection, GeneratorSection } from './BehaviorGraphPanels';
import { SaveSection, SymbolForms } from './BehaviorSavePanels';
import { StateMachineEditor } from './BehaviorStatePanels';
import { useGeneratorCanvas, useStateCanvas } from './useBehaviorCanvases';
import { useBehaviorDrafts, useBehaviorSession, type Positions } from './useBehaviorSession';

interface Props {
  host?: HkxHost;
  path: string;
  disabled: boolean;
}

function EditorActions({ session, path, off, hasHost }: {
  session: ReturnType<typeof useBehaviorSession>; path: string; off: boolean; hasHost: boolean;
}) {
  return (
    <div className="hkx-action-row">
      <button className="sidebar-action-btn" disabled={off || !hasHost || !path.trim()}
              onClick={() => void session.open(path.trim())}>
        Open graph editor
      </button>
      <button className="sidebar-action-btn" disabled={off || !session.base}
              onClick={() => void session.validate()}>
        Validate file
      </button>
      <button className="sidebar-action-btn" disabled={off || session.edits.length === 0}
              onClick={() => void session.preview()}>
        Preview edits
      </button>
    </div>
  );
}

export default function HkxBehaviorEditor({ host, path, disabled }: Props) {
  const positionsRef = useRef<Positions>({});
  const session = useBehaviorSession(host, path, positionsRef);
  const { model, machine, queue } = session;
  const { drafts, patch } = useBehaviorDrafts();
  const blueprint = useMemo(() => (model ? behaviorToBlueprint(model, machine) : null), [model, machine]);
  const canvas = useStateCanvas(path, blueprint, positionsRef);
  const selected = canvas.graph.selection.nodes[0];
  const owner = selected ? ownerOf(selected) : null;
  const generatorRoot = Number(generatorRootOf(model, owner, machine));
  const generatorBlueprint = useMemo(
    () => (model && generatorRoot >= 0 ? generatorToBlueprint(model, generatorRoot) : null), [model, generatorRoot]);
  const generatorCanvas = useGeneratorCanvas(path, generatorBlueprint);
  const pickedGenerator = pickedGeneratorOf(generatorCanvas.generators.selection.nodes[0]);
  const bindingOwner = model ? bindingOwnerOf(model, pickedGenerator, owner) : null;
  const off = disabled || session.busy;

  return (
    <section className="hkx-tool-body" aria-label="Behavior graph editor">
      <EditorActions session={session} path={path} off={off} hasHost={!!host} />
      {model && blueprint ? (
        <>
          <StateMachineEditor model={model} blueprint={blueprint} canvas={canvas} session={session} drafts={drafts} patch={patch} />
          {generatorBlueprint && generatorBlueprint.shown > 0 ? (
            <GeneratorSection model={model} root={generatorRoot} blueprint={generatorBlueprint} canvas={generatorCanvas} queue={queue} />
          ) : null}
          {bindingOwner ? <BindingsSection model={model} owner={bindingOwner} drafts={drafts} patch={patch} queue={queue} /> : null}
          <SymbolForms model={model} drafts={drafts} patch={patch} queue={queue} />
          <SaveSection edits={session.edits} check={session.check} drafts={drafts} patch={patch} off={off}
                       onDiscard={session.discard} onSave={() => void session.save(drafts.outPath, drafts.overwrite)} />
        </>
      ) : null}
      {session.notice ? <p className="hkx-status" role="status">{session.notice}</p> : null}
      {session.error ? <p className="papyrus-warn" role="alert">{session.error}</p> : null}
    </section>
  );
}
