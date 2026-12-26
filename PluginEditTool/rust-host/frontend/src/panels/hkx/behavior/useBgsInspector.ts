import { useMemo, useState } from 'react';
import { BLENDER_OWNER, CLIP_OWNER, type HkxAuthoringModel, type HkxBehaviorEdit } from './behaviorAuthoringClient';
import { parseStrictNumber } from './bgsGraphLayout';

const MACHINE_OWNER = 1;
const STATE_OWNER = 2;

export function useBgsInspector(model: HkxAuthoringModel | null, activeNodeIndex: number | null,
                                onQueueEdit: (edit: HkxBehaviorEdit) => void) {
  const [fieldDrafts, setFieldDrafts] = useState<Record<string, string>>({});
  const [fieldError, setFieldError] = useState('');
  const [newBindPath, setNewBindPath] = useState('');
  const [newBindVar, setNewBindVar] = useState(0);

  const clipIndex = model && activeNodeIndex !== null ? model.clips.findIndex(c => c.node === activeNodeIndex) : -1;
  const blenderIndex = model && activeNodeIndex !== null ? model.blenders.findIndex(b => b.node === activeNodeIndex) : -1;
  const machineIndex = model && activeNodeIndex !== null ? model.state_machines.findIndex(m => m.node === activeNodeIndex) : -1;

  const bindingOwner = useMemo(() => {
    if (clipIndex >= 0) return { kind: CLIP_OWNER, index: clipIndex };
    if (blenderIndex >= 0) return { kind: BLENDER_OWNER, index: blenderIndex };
    if (machineIndex >= 0) return { kind: MACHINE_OWNER, index: machineIndex };
    if (model && activeNodeIndex !== null) {
      const stIdx = model.states.findIndex(s => s.generator_node === activeNodeIndex);
      if (stIdx >= 0) return { kind: STATE_OWNER, index: stIdx };
    }
    return null;
  }, [clipIndex, blenderIndex, machineIndex, model, activeNodeIndex]);

  const ownerBindings = useMemo(() => {
    if (!model || !bindingOwner) return [];
    return model.bindings
      .map((b, at) => ({ b, at }))
      .filter(({ b }) => b.owner_kind === bindingOwner.kind && b.owner_index === bindingOwner.index);
  }, [model, bindingOwner]);

  const commitNumericField = (flags: number, index: number, name: string, raw: string, whole = false) => {
    const parsed = parseStrictNumber(raw, whole);
    if (!parsed.ok) {
      setFieldError(`${name}: ${parsed.reason}`);
      return;
    }
    setFieldError('');
    onQueueEdit({
      kind: 'set_generator_field',
      flags,
      index,
      name,
      ...(whole ? { value: parsed.value } : { real: parsed.value }),
    });
  };

  const draftOf = (key: string, fallback: string | number | undefined) =>
    fieldDrafts[key] ?? (fallback === undefined ? '' : String(fallback));

  const reset = () => {
    setFieldDrafts({});
    setFieldError('');
  };

  return {
    reset,
    fields: {
      fieldError, setFieldError, setFieldDrafts, draftOf, commitNumericField, bindingOwner, ownerBindings,
      newBindPath, setNewBindPath, newBindVar, setNewBindVar,
    },
  };
}
