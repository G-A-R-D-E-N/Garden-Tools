import { useEffect, useRef, useState } from 'react';
import type { CellPropertyValue, WorldPropertiesResult, WorldPropertyChanges, WorldPropertyDescriptor } from '../../../core/backend';
import { parseNumberText, propertyText, tokens, type ParsedValue } from '../../../util/cellPropertyValues';

function parseText(stored: CellPropertyValue | undefined, text: string): ParsedValue | undefined {
  if (text.trim() === '') return undefined;
  return parseNumberText(text, Array.isArray(stored) || tokens(text).length > 1);
}

function WorldPropertyField({ properties, descriptor: d, onCommit }: {
  properties: WorldPropertiesResult;
  descriptor: WorldPropertyDescriptor;
  onCommit: (d: WorldPropertyDescriptor, input: HTMLInputElement, stored: string) => Promise<void>;
}) {
  const storedValue = properties.values[d.name];
  const stored = propertyText(storedValue);
  const numeric = (d.kind === 'scalar' || d.kind === 'flags') && typeof storedValue === 'number';
  return (
    <label
      className={`cell-edit-field${numeric ? '' : ' cell-prop-wide'}`}
      title={d.readOnly ? 'Read only' : d.targets?.length ? `Accepts ${d.targets.join(', ')}` : undefined}
    >
      <span>{`World ${d.label}`}</span>
      <input
        key={`${properties.formKey}:${d.name}:${stored}`}
        type={numeric ? 'number' : 'text'}
        readOnly={d.readOnly}
        step={numeric ? 'any' : undefined}
        defaultValue={stored}
        onBlur={e => void onCommit(d, e.currentTarget, stored)}
        onKeyDown={e => { if (e.key === 'Enter') void onCommit(d, e.currentTarget, stored); }}
      />
    </label>
  );
}

export default function CellWorldPanel({ properties, onEdit, heading = 'Worldspace properties' }: {
  properties: WorldPropertiesResult;
  onEdit: (changes: WorldPropertyChanges) => Promise<string | null>;
  heading?: string;
}) {
  const [prevProperties, setPrevProperties] = useState(properties);
  const [error, setError] = useState<string | null>(null);
  const pending = useRef(new Set<string>());
  const worldVersionRef = useRef(0);
  if (prevProperties !== properties) {
    setPrevProperties(properties);
    setError(null);
  }

  useEffect(() => {
    worldVersionRef.current += 1;
    pending.current.clear();
  }, [properties.formKey]);

  const commit = async (d: WorldPropertyDescriptor, input: HTMLInputElement, stored: string) => {
    const version = worldVersionRef.current;
    const slot = `${version}:${d.name}`;
    if (pending.current.has(slot)) return;
    const storedValue = properties.values[d.name];
    const next: ParsedValue | undefined = d.kind === 'link' || d.kind === 'text'
      ? { value: input.value.trim() || null }
      : parseText(storedValue, input.value);
    if (next === undefined || input.value.trim() === stored) return;
    if ('error' in next) {
      setError(next.error);
      return;
    }
    pending.current.add(slot);
    try {
      const failure = await onEdit({ [d.name]: next.value });
      if (worldVersionRef.current !== version) return;
      setError(failure);
      if (failure !== null && input.isConnected) input.value = stored;
    } catch (err) {
      if (worldVersionRef.current !== version) return;
      setError(err instanceof Error ? err.message : String(err));
      if (input.isConnected) input.value = stored;
    } finally {
      pending.current.delete(slot);
    }
  };

  return (
    <div className="cell-edit cell-edit-stacked">
      <div className="cell-layers-head"><span>{heading}</span></div>
      <div className="cell-edit-fields">
        {properties.descriptors.map(d => <WorldPropertyField key={d.name} properties={properties} descriptor={d} onCommit={commit} />)}
      </div>
      {error && <div className="papyrus-warn">{error}</div>}
    </div>
  );
}
