import type { PaletteVariantSpec, PaletteZone } from '../../core/backend';
import { MAX_VARIANTS, newVariant } from './paletteModel';

export default function PaletteVariants({ zones, variants, onChange }: {
  zones: PaletteZone[];
  variants: PaletteVariantSpec[];
  onChange: (variants: PaletteVariantSpec[]) => void;
}) {
  const replace = (index: number, next: PaletteVariantSpec) =>
    onChange(variants.map((variant, at) => (at === index ? next : variant)));
  const tint = (index: number, zone: number, colour: string | null) => {
    const colours = [...variants[index].colours];
    colours[zone] = colour;
    replace(index, { ...variants[index], colours });
  };

  return (
    <section className="image-tools-variants">
      <div className="image-tools-section-head">
        <span>Colour variants</span>
        <button className="sidebar-action-btn" onClick={() => onChange([...variants, newVariant(variants.length + 1)])}
          disabled={variants.length >= MAX_VARIANTS}>Add variant</button>
      </div>
      {variants.map((variant, index) => (
        <div key={index} className="image-tools-variant">
          <input className="image-tools-list" value={variant.name} aria-label={`Variant ${index + 1} name`}
            onChange={e => replace(index, { ...variant, name: e.target.value })} />
          {zones.map(zone => {
            const colour = variant.colours[zone.id];
            return (
              <span key={zone.id} className="image-tools-tint">
                <label>
                  <input type="checkbox" checked={colour !== null}
                    onChange={e => tint(index, zone.id, e.target.checked ? zone.colour : null)} />
                  <span className="image-tools-swatch" style={{ background: zone.display }} /> Tint zone {zone.id}
                </label>
                {colour !== null && (
                  <input type="color" value={colour} aria-label={`Variant ${index + 1} zone ${zone.id} colour`}
                    onChange={e => tint(index, zone.id, e.target.value)} />
                )}
              </span>
            );
          })}
          <button className="sidebar-action-btn" onClick={() => onChange(variants.filter((_, at) => at !== index))}
            title={`Remove variant ${index + 1}`}>Remove</button>
        </div>
      ))}
    </section>
  );
}
