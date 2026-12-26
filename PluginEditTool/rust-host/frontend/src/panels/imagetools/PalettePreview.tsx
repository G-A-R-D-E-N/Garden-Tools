import type { PaletteResult } from '../../core/backend';
import PalettePaintImage from './PalettePaintImage';
import type { Point } from './paletteModel';

export default function PalettePreview({ result, radius, single, onStroke }: {
  result: PaletteResult;
  radius: number;
  single: boolean;
  onStroke: (points: Point[]) => void;
}) {
  const previews = result.previews;
  return (
    <>
      {previews && (
        <div className="image-tools-previews">
          <PalettePaintImage src={previews.source} label="Source" width={result.width} height={result.height}
            radius={radius} single={single} onStroke={onStroke} />
          <PalettePaintImage src={previews.zones} label="Zones" width={result.width} height={result.height}
            radius={radius} single={single} onStroke={onStroke} />
          {previews.variants.map((src, index) => {
            const variant = result.variants[index];
            return (
              <figure key={index} className="image-tools-figure">
                <img src={src} alt={`Preview of ${variant?.name ?? index}`} />
                <figcaption>{variant?.name}: palette scale {variant?.scale.toFixed(4)}</figcaption>
              </figure>
            );
          })}
        </div>
      )}
      <table className="archive-table">
        <thead>
          <tr><th>Zone</th><th>Source colour</th><th>Pixels</th><th>Remap values</th></tr>
        </thead>
        <tbody>
          {result.zones.map(zone => (
            <tr key={zone.id}>
              <td><span className="image-tools-swatch" style={{ background: zone.display }} /> {zone.id}</td>
              <td><span className="image-tools-swatch" style={{ background: zone.colour }} /> {zone.colour}</td>
              <td>{zone.pixels.toLocaleString()}</td>
              <td>{zone.first_index} to {zone.last_index}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </>
  );
}
