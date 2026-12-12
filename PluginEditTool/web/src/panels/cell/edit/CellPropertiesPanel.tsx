import { useEffect, useRef, useState, type ReactNode } from 'react';
import { ChevronDown, Eye, EyeOff } from 'lucide-react';
import type { CellPropertiesResult, CellPropertyChanges, CellPropertyDescriptor, CellPropertyValue } from '../../../core/backend';
import RecordPicker from '../../record/RecordPicker';
import {
  EXPOSURE_MAX, EXPOSURE_MIN, LIGHT_GAIN_MAX, LIGHT_GAIN_MIN, TOGGLEABLE_LAYERS, clampExposure, clampLightGain,
  withLayerFlag, withLightingFlag, type LightingFlag, type LightingSettings, type ToggleableLayer,
} from '../viewport/cellLighting';
import {
  FLAGS_MAX, hasFlag, hexToRgb, parseTriplet, propertyText, rgbToHex, setFlag, tripletText, unknownFlagBits,
  withUnknownBits, type Rgb,
} from '../../../util/cellPropertyValues';
import { loadSectionOpen, saveSectionOpen } from '../../../util/cellSidebar';
import { FLAG_TABLES, resolveSections, type FlagTable } from './cellFormSections';

export function CellCollapsible({ storageKey, title, actions, children }: {
  storageKey: string;
  title: string;
  actions?: ReactNode;
  children: ReactNode;
}) {
  const [open, setOpen] = useState(() => loadSectionOpen(storageKey));
  const toggle = () => {
    const next = !open;
    setOpen(next);
    saveSectionOpen(storageKey, next);
  };
  return (
    <div className={`cell-section${open ? '' : ' collapsed'}`}>
      <div className="cell-layers-head cell-section-head">
        <button type="button" className="cell-section-toggle" aria-expanded={open} onClick={toggle}>
          <ChevronDown size={12} className="cell-section-chevron" aria-hidden="true" />
          <span>{title}</span>
        </button>
        {actions}
      </div>
      {open && children}
    </div>
  );
}

const LAYER_LABELS: Record<ToggleableLayer, string> = {
  room: 'Room bounds',
  trigger: 'Triggers',
  marker: 'Markers',
  effect: 'Effects',
};

const LIGHTING_ROWS: { key: LightingFlag; label: string }[] = [
  { key: 'fog', label: 'Cell fog' },
  { key: 'lights', label: 'Cell lights' },
  { key: 'ambient', label: 'Cell ambient' },
  { key: 'markers', label: 'Light markers' },
];

export function CellLayersPanel({ typeGroups, hiddenTypes, onToggleType, onShowAllTypes, settings, onSettingsChange }: {
  typeGroups: [string, number][];
  hiddenTypes: ReadonlySet<string>;
  onToggleType: (type: string) => void;
  onShowAllTypes: () => void;
  settings: LightingSettings;
  onSettingsChange: (next: LightingSettings) => void;
}) {
  return (
    <div className="cell-layers-pane">
      <CellCollapsible
        storageKey="cell.section.layers"
        title={`Layers (${typeGroups.length})`}
        actions={hiddenTypes.size > 0 ? <button className="papyrus-copy" onClick={onShowAllTypes}>Show all</button> : null}
      >
        {typeGroups.length === 0 ? (
          <div className="cell-suggest-empty">Load a cell to list its record types.</div>
        ) : (
          <div className="cell-layers-list">
            {typeGroups.map(([type, count]) => {
              const hidden = hiddenTypes.has(type);
              return (
                <div
                  key={type}
                  className={`cell-layer-row${hidden ? ' hidden' : ''}`}
                  onClick={() => onToggleType(type)}
                  title={hidden ? 'Show' : 'Hide'}
                >
                  {hidden ? <EyeOff size={13} /> : <Eye size={13} />}
                  <span className="cell-layer-name">{type}</span>
                  <span className="cell-layer-count">{count}</span>
                </div>
              );
            })}
          </div>
        )}
      </CellCollapsible>

      <CellCollapsible storageKey="cell.section.categories" title="Categories">
        <div className="cell-toggle-list">
          {TOGGLEABLE_LAYERS.map(key => (
            <label className="cell-toggle-row" key={key}>
              <input
                type="checkbox"
                checked={settings.layers[key]}
                onChange={e => onSettingsChange(withLayerFlag(settings, key, e.target.checked))}
              />
              {LAYER_LABELS[key]}
            </label>
          ))}
        </div>
      </CellCollapsible>

      <CellCollapsible storageKey="cell.section.lighting" title="Lighting">
        <div className="cell-toggle-list">
          {LIGHTING_ROWS.map(row => (
            <label className="cell-toggle-row" key={row.key}>
              <input
                type="checkbox"
                checked={settings[row.key]}
                onChange={e => onSettingsChange(withLightingFlag(settings, row.key, e.target.checked))}
              />
              {row.label}
            </label>
          ))}
          <label className="cell-range-row">
            <span>Light gain</span>
            <input
              type="range"
              min={LIGHT_GAIN_MIN}
              max={LIGHT_GAIN_MAX}
              step={0.05}
              value={settings.gain}
              onChange={e => onSettingsChange({ ...settings, gain: clampLightGain(Number(e.target.value)) })}
            />
            <output>{settings.gain.toFixed(2)}x</output>
          </label>
          <label className="cell-range-row">
            <span>Exposure</span>
            <input
              type="range"
              min={EXPOSURE_MIN}
              max={EXPOSURE_MAX}
              step={0.05}
              value={settings.exposure}
              onChange={e => onSettingsChange({ ...settings, exposure: clampExposure(Number(e.target.value)) })}
            />
            <output>{settings.exposure.toFixed(2)}</output>
          </label>
          <button
            type="button"
            className="papyrus-copy cell-neutral-btn"
            aria-pressed={settings.neutral}
            onClick={() => onSettingsChange(withLightingFlag(settings, 'neutral', !settings.neutral))}
          >
            Neutral lighting
          </button>
        </div>
      </CellCollapsible>
    </div>
  );
}

const INTEGER_FIELDS = new Set(['LightingDirectionalRotationXY', 'LightingDirectionalRotationZ', 'OwnerRank', 'Flags']);

const linksOf = (value: CellPropertyValue | undefined, multiple: boolean): string[] => {
  if (multiple) return Array.isArray(value) ? (value as string[]) : [];
  return typeof value === 'string' && value !== '' ? [value] : [];
};

const numberAttributes = (d: CellPropertyDescriptor) => ({
  step: INTEGER_FIELDS.has(d.name) ? 1 : 'any',
  min: d.maximum > d.minimum && Math.abs(d.minimum) < 1e30 ? d.minimum : undefined,
  max: d.maximum > d.minimum && Math.abs(d.maximum) < 1e30 ? d.maximum : undefined,
});

const noop = () => {};

function ColourInput({ label, title, stored, onCommit, onInvalid }: {
  label: string;
  title: string;
  stored: string;
  onCommit: (rgb: Rgb, revert: () => void) => void;
  onInvalid: (message: string) => void;
}) {
  const [text, setText] = useState(stored);
  const swatchRef = useRef<HTMLInputElement>(null);
  const sentRef = useRef(stored);
  const swatch = parseTriplet(text);

  const send = (rgb: Rgb) => {
    const next = tripletText(rgb);
    if (next === sentRef.current) return;
    sentRef.current = next;
    onCommit(rgb, () => { setText(stored); sentRef.current = stored; });
  };
  const sendRef = useRef(send);
  useEffect(() => { sendRef.current = send; });

  useEffect(() => {
    const el = swatchRef.current;
    if (!el) return;
    const onChange = () => {
      const rgb = hexToRgb(el.value);
      setText(tripletText(rgb));
      sendRef.current(rgb);
    };
    el.addEventListener('change', onChange);
    return () => el.removeEventListener('change', onChange);
  }, []);

  const commit = () => {
    if (text.trim() === '') { setText(stored); return; }
    const rgb = parseTriplet(text);
    if (rgb === null) {
      onInvalid(`${label}: enter three values from 0 to 255`);
      setText(stored);
      return;
    }
    send(rgb);
  };

  return (
    <div className="cell-edit-field cell-edit-colour" title={title}>
      <label>
        <span>{label}</span>
        <input
          type="text"
          value={text}
          onChange={e => setText(e.target.value)}
          onBlur={commit}
          onKeyDown={e => { if (e.key === 'Enter') commit(); }}
        />
      </label>
      <input
        ref={swatchRef}
        type="color"
        className="cell-colour-swatch"
        aria-label={`${label} swatch`}
        value={rgbToHex(swatch ?? [0, 0, 0])}
        onChange={e => setText(tripletText(hexToRgb(e.target.value)))}
        onBlur={commit}
      />
    </div>
  );
}

function LinkRow({ label, title, multiple, items, onPick, onClear, onRemove }: {
  label: string;
  title: string;
  multiple: boolean;
  items: string[];
  onPick: () => void;
  onClear: () => void;
  onRemove: (formKey: string) => void;
}) {
  return (
    <>
      <div className={`cell-edit-field cell-edit-link${multiple ? ' cell-edit-link-multi' : ''}`}>
        <label title={title}>
          <span>{label}</span>
          <input type="text" readOnly value={items.join(' ')} title={items.join(' ')} placeholder="None" />
        </label>
        <button type="button" className="cell-link-btn" aria-label={`Pick ${label}`} title={`Pick a ${label} record`} onClick={onPick}>
          Pick
        </button>
        <button type="button" className="cell-link-btn" aria-label={`Clear ${label}`} title={`Clear ${label}`} disabled={items.length === 0} onClick={onClear}>
          ×
        </button>
      </div>
      {multiple && items.length > 0 && (
        <ul className="cell-link-list">
          {items.map(formKey => (
            <li key={formKey}>
              <span title={formKey}>{formKey}</span>
              <button type="button" className="cell-link-btn" aria-label={`Remove ${formKey} from ${label}`} onClick={() => onRemove(formKey)}>
                ×
              </button>
            </li>
          ))}
        </ul>
      )}
    </>
  );
}

function FlagsField({ d, table, value, onEdit, onInvalid }: {
  d: CellPropertyDescriptor;
  table: FlagTable;
  value: number | null;
  onEdit: (next: number, revert: () => void) => void;
  onInvalid: (message: string) => void;
}) {
  const current = value ?? 0;
  const unknown = unknownFlagBits(current);
  const disabled = value === null;

  const commitOther = (input: HTMLInputElement) => {
    const text = input.value.trim();
    const parsed = Number(text);
    if (text === '' || !Number.isInteger(parsed) || parsed < 0 || parsed > FLAGS_MAX) {
      onInvalid(`${d.label}: unknown bits must be a whole number from 0 to ${FLAGS_MAX}`);
      input.value = String(unknown);
      return;
    }
    if (unknownFlagBits(parsed) !== parsed) {
      onInvalid(`${d.label}: unknown bits cannot include named flags`);
      input.value = String(unknown);
      return;
    }
    if (value === null) return;
    const next = withUnknownBits(value, parsed);
    if (next === value) return;
    onEdit(next, () => { input.value = String(unknown); });
  };

  return (
    <fieldset className="cell-flags" title={d.label}>
      <legend>{d.label}</legend>
      {table.flags.map(f => (
        <label className="cell-flag" key={f.bit} title={f.locked ? 'Cannot be changed here' : `0x${f.bit.toString(16).toUpperCase().padStart(4, '0')}`}>
          <input
            type="checkbox"
            checked={hasFlag(current, f.bit)}
            disabled={disabled || f.locked}
            onChange={() => {
              if (value === null) return;
              onEdit(setFlag(value, f.bit, !hasFlag(value, f.bit), table.max), noop);
            }}
          />
          <span>{f.label}</span>
        </label>
      ))}
      {table.unknownBits && <label className="cell-flag cell-flag-unknown">
        <span>Unknown bits</span>
        <input
          key={`${d.name}:${unknown}`}
          type="number"
          min={0}
          max={FLAGS_MAX}
          step={1}
          disabled={disabled}
          defaultValue={unknown}
          onBlur={e => commitOther(e.currentTarget)}
          onKeyDown={e => { if (e.key === 'Enter') commitOther(e.currentTarget); }}
        />
      </label>}
    </fieldset>
  );
}

function GridRow({ x, y, onMove, onInvalid }: {
  x: number;
  y: number;
  onMove: (x: number, y: number) => Promise<string | null>;
  onInvalid: (message: string) => void;
}) {
  const [gx, setGx] = useState(String(x));
  const [gy, setGy] = useState(String(y));
  const [busy, setBusy] = useState(false);
  const targetX = Number(gx);
  const targetY = Number(gy);
  const valid = gx.trim() !== '' && gy.trim() !== '' && Number.isInteger(targetX) && Number.isInteger(targetY);
  const unchanged = valid && targetX === x && targetY === y;

  const move = async () => {
    if (!valid) { onInvalid('Grid: enter whole numbers for X and Y'); return; }
    if (unchanged || busy) return;
    setBusy(true);
    try {
      const failure = await onMove(targetX, targetY);
      onInvalid(failure ?? '');
    } finally { setBusy(false); }
  };

  return (
    <div className="cell-edit-field cell-edit-grid">
      <label title="Exterior cell grid X">
        <span>Grid X</span>
        <input type="number" step={1} value={gx} onChange={e => setGx(e.target.value)} onKeyDown={e => { if (e.key === 'Enter') void move(); }} />
      </label>
      <label title="Exterior cell grid Y">
        <span>Grid Y</span>
        <input type="number" step={1} value={gy} onChange={e => setGy(e.target.value)} onKeyDown={e => { if (e.key === 'Enter') void move(); }} />
      </label>
      <button type="button" className="cell-link-btn" disabled={!valid || unchanged || busy} title="Move this cell to another grid square" onClick={() => void move()}>
        Move
      </button>
    </div>
  );
}

type Queued = { changes: CellPropertyChanges; revert: () => void };

export default function CellPropertiesPanel({ properties, onEdit, onMoveGrid }: {
  properties: CellPropertiesResult;
  onEdit: (changes: CellPropertyChanges) => Promise<string | null>;
  onMoveGrid?: (gridX: number, gridY: number) => Promise<string | null>;
}) {
  const [error, setError] = useState<string | null>(null);
  const [picking, setPicking] = useState<CellPropertyDescriptor | null>(null);
  const [optimistic, setOptimistic] = useState<ReadonlyMap<string, CellPropertyValue>>(() => new Map());
  const values = properties.values;
  const inFlight = useRef(new Set<string>());
  const queued = useRef(new Map<string, Queued>());

  const setPending = (name: string, value: CellPropertyValue | undefined) => setOptimistic(prev => {
    const next = new Map(prev);
    if (value === undefined) next.delete(name);
    else next.set(name, value);
    return next;
  });

  const baseOf = (name: string): CellPropertyValue | undefined =>
    optimistic.has(name) ? optimistic.get(name) : values[name];

  const run = async (name: string, changes: CellPropertyChanges, revert: () => void): Promise<void> => {
    inFlight.current.add(name);
    let failure: string | null;
    try {
      failure = await onEdit(changes);
    } catch (e) {
      failure = e instanceof Error ? e.message : String(e);
    } finally {
      inFlight.current.delete(name);
    }
    setError(failure);
    const next = queued.current.get(name);
    queued.current.delete(name);
    if (failure !== null) {
      revert();
      next?.revert();
      setPending(name, undefined);
      return;
    }
    if (next) { await run(name, next.changes, next.revert); return; }
    setPending(name, undefined);
  };

  const send = (name: string, changes: CellPropertyChanges, revert: () => void = noop) => {
    setPending(name, changes[name] as CellPropertyValue);
    if (inFlight.current.has(name)) { queued.current.set(name, { changes, revert }); return; }
    void run(name, changes, revert);
  };

  const commitScalar = (d: CellPropertyDescriptor, input: HTMLInputElement, stored: string) => {
    if (input.value.trim() === '' || input.value.trim() === stored) return;
    const target = Number(input.value);
    if (baseOf(d.name) === target) return;
    send(d.name, { [d.name]: target }, () => { input.value = stored; });
  };

  const linkItems = (d: CellPropertyDescriptor): string[] => linksOf(baseOf(d.name), d.multiple);

  const pickLink = (d: CellPropertyDescriptor, formKey: string) => {
    const items = linkItems(d);
    if (!d.multiple) {
      if (items[0] !== formKey) send(d.name, { [d.name]: formKey });
      return;
    }
    if (items.includes(formKey)) return;
    send(d.name, { [d.name]: [...items, formKey] });
  };

  const clearLink = (d: CellPropertyDescriptor) => {
    send(d.name, { [d.name]: d.multiple ? [] : null });
  };

  const removeLink = (d: CellPropertyDescriptor, formKey: string) => {
    send(d.name, { [d.name]: linkItems(d).filter(k => k !== formKey) });
  };

  const renderField = (d: CellPropertyDescriptor) => {
    const value = values[d.name];
    const stored = propertyText(value);
    const title = d.targets.length > 0 ? `${d.label} -- accepts ${d.targets.join(', ')}` : d.label;

    if (d.kind === 'colour') {
      return (
        <ColourInput
          key={`${d.name}:${stored}`}
          label={d.label}
          title={title}
          stored={stored}
          onCommit={(rgb, revert) => send(d.name, { [d.name]: rgb }, revert)}
          onInvalid={setError}
        />
      );
    }
    if (d.kind === 'flags') {
      const pending = baseOf(d.name);
      return (
        <FlagsField
          key={`${d.name}:${stored}`}
          d={d}
          table={FLAG_TABLES[d.name] ?? FLAG_TABLES.Flags}
          value={typeof pending === 'number' ? pending : null}
          onEdit={(next, revert) => send(d.name, { [d.name]: next }, revert)}
          onInvalid={setError}
        />
      );
    }
    if (d.kind === 'link') {
      return (
        <LinkRow
          key={d.name}
          label={d.label}
          title={title}
          multiple={d.multiple}
          items={linksOf(value, d.multiple)}
          onPick={() => setPicking(d)}
          onClear={() => clearLink(d)}
          onRemove={formKey => removeLink(d, formKey)}
        />
      );
    }
    return (
      <label className="cell-edit-field" key={d.name} title={title}>
        <span>{d.label}</span>
        <input
          key={`${d.name}:${stored}`}
          type="number"
          {...numberAttributes(d)}
          defaultValue={stored}
          onBlur={e => commitScalar(d, e.currentTarget, stored)}
          onKeyDown={e => { if (e.key === 'Enter') commitScalar(d, e.currentTarget, stored); }}
        />
      </label>
    );
  };

  const sections = resolveSections(properties);
  const gridX = properties.gridX;
  const gridY = properties.gridY;
  return (
    <div className="cell-edit">
      {sections.map((section, index) => (
        <CellCollapsible
          key={section.id}
          storageKey={`cell.section.form.${section.id}`}
          title={section.title}
          actions={index === 0 && error ? <span className="cell-props-hint" role="alert" title={error}>{error}</span> : undefined}
        >
          <div className="cell-edit-fields cell-props-fields">
            {section.id === 'exterior' && onMoveGrid && typeof gridX === 'number' && typeof gridY === 'number' && (
              <GridRow key={`${gridX}:${gridY}`} x={gridX} y={gridY} onMove={onMoveGrid} onInvalid={message => setError(message || null)} />
            )}
            {section.descriptors.map(renderField)}
          </div>
        </CellCollapsible>
      ))}
      {picking && (
        <RecordPicker
          title={picking.label}
          refType={picking.targets.join(' / ') || null}
          refTypes={picking.targets.join(',') || null}
          onPick={formKey => {
            const d = picking;
            if (!d.multiple) setPicking(null);
            pickLink(d, formKey);
          }}
          onClose={() => setPicking(null)}
          onClear={picking.multiple ? undefined : () => { const d = picking; setPicking(null); clearLink(d); }}
        />
      )}
    </div>
  );
}
