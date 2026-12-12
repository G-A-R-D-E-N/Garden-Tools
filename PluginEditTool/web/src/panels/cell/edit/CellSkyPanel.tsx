import { CellCollapsible } from './CellPropertiesPanel';
import { clampSkyHour, type LightingSettings } from '../viewport/cellLighting';
import { formatSkyHour, selectWeather, type CellSkyData } from '../viewport/cellSky';

export default function CellSkyPanel({ data, interior, settings, onSettingsChange }: {
  data: CellSkyData | null;
  interior: boolean;
  settings: LightingSettings;
  onSettingsChange: (next: LightingSettings) => void;
}) {
  const weather = selectWeather(data, settings.skyWeather);
  let body;
  if (interior) {
    body = <div className="cell-suggest-empty">Interior cells keep their own lighting.</div>;
  } else if (!data) {
    body = <div className="cell-suggest-empty">Reading the sky…</div>;
  } else if (data.error) {
    body = <div className="cell-suggest-empty">Could not read the sky for this cell: {data.error}</div>;
  } else if (!weather) {
    body = <div className="cell-suggest-empty">No weather resolves for this cell's worldspace climate.</div>;
  } else {
    body = (
      <div className="cell-toggle-list">
        <label className="cell-toggle-row">
          <input
            type="checkbox"
            checked={settings.sky}
            onChange={e => onSettingsChange({ ...settings, sky: e.target.checked })}
          />
          Sky preview
        </label>
        <label className="cell-range-row">
          <span>Weather</span>
          <select
            aria-label="Weather"
            value={weather.formKey}
            onChange={e => onSettingsChange({ ...settings, skyWeather: e.target.value })}
          >
            {data.weathers.map(w => <option key={w.formKey} value={w.formKey}>{w.editorId || w.formKey}</option>)}
          </select>
        </label>
        <label className="cell-range-row">
          <span>Time of day</span>
          <input
            type="range"
            aria-label="Time of day"
            min={0}
            max={24}
            step={0.25}
            value={settings.skyHour}
            onChange={e => onSettingsChange({ ...settings, skyHour: clampSkyHour(Number(e.target.value)) })}
          />
          <output>{formatSkyHour(settings.skyHour)}</output>
        </label>
        <label className="cell-toggle-row">
          <input
            type="checkbox"
            checked={settings.skyFog}
            onChange={e => onSettingsChange({ ...settings, skyFog: e.target.checked })}
          />
          Weather fog
        </label>
      </div>
    );
  }
  const failed = !interior && data?.failed ? (
    <div className="cell-suggest-empty">{data.failed} weather record(s) could not be read.</div>
  ) : null;
  return <CellCollapsible storageKey="cell.section.sky" title="Sky and weather">{body}{failed}</CellCollapsible>;
}
